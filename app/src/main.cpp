#define ENABLE_VERBOSE_LOGS 0

#include <iostream>
#include <stdlib.h>
#include <string.h>
#include <gtk/gtk.h>
#include <signal.h>
#include <atomic>
#include <string_view>

#include "app.h"
#include "build_id.h"
#include "app_downloader.h"
#include "app_password_storage.h"
#include "app_notification_provider.h"
#include "app_native_messaging.h"
#include "app_permission_prompt.h"
#include "webextensions/webview_factory_host.h"
#include "util/webkit_util.h"

#include <core/core_api.h>

#include <common/src/log.h>
#include <common/src/run_loop.h>
#include <common/src/error.h>
#include <common/src/file_system.h>
#include <common/src/defer.h>
#include <common/src/uri.h>

struct IterationData {
    GMainContext* context;
    GApplication* app;
};

static bool
iteration_cb(void* user_data)
{
    //log_verbatim("iteration_cb()");
    auto data = static_cast<IterationData*>(user_data);

    int n = 0;

    // The iteration step must not block, this would break core run loop functionality
    // eg., timer watchers would not work correctly
    while (g_main_context_pending(data->context)) {
        g_main_context_iteration(data->context, false);
        n++;
        if (n > 20) {
            // Safety measure to avoid some latency issues where this loop could steal execution time
            break;
        }
    }

    if (n > 0) {
        orion::ui_iteration_report_activity();
    }

    return orion_app_is_running(ORION_APP(data->app));
}

// GSource that lets the GTK main context drive the core run loop (libuv) instead of a libuv
// timer polling GLib. The libuv backend fd and its next timer deadline are handed to GLib, so
// the main thread blocks in poll() until a GTK event, a libuv timer, or a job posted from
// another thread (uv_async_send writes to the backend fd's eventfd) needs attention.
struct UvSource {
    GSource base;
    orion::RunLoop* loop;
    gpointer fd_tag;
    bool stopped;
};

static gboolean
uv_source_prepare(GSource* source, gint* timeout)
{
    auto self = static_cast<UvSource*>(static_cast<void*>(source));
    if (self->stopped) { *timeout = -1; return FALSE; }
    *timeout = self->loop->backend_timeout_ms();
    return *timeout == 0;
}

static gboolean
uv_source_check(GSource* source)
{
    auto self = static_cast<UvSource*>(static_cast<void*>(source));
    if (self->stopped) return FALSE;
    return g_source_query_unix_fd(source, self->fd_tag) != 0 || self->loop->backend_timeout_ms() == 0;
}

static gboolean
uv_source_dispatch(GSource* source, GSourceFunc, gpointer)
{
    auto self = static_cast<UvSource*>(static_cast<void*>(source));
    if (!self->loop->pump()) {
        // The run loop is stopped and destroyed, its on-stop callback has already run (it quits
        // the GApplication). The loop's fd is closed, so the source must not poll it again.
        self->stopped = true;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

static GSourceFuncs uv_source_funcs = { uv_source_prepare, uv_source_check, uv_source_dispatch, nullptr, nullptr, nullptr };

// Attaches the source to the context. The caller owns the returned reference.
static GSource*
attach_uv_source(GMainContext* context)
{
    auto source = static_cast<GSource*>(g_source_new(&uv_source_funcs, sizeof(UvSource)));
    auto self = static_cast<UvSource*>(static_cast<void*>(source));
    self->loop = orion::tls_run_loop();
    self->stopped = false;
    self->fd_tag = g_source_add_unix_fd(source, self->loop->backend_fd(), G_IO_IN);
    g_source_attach(source, context);
    return source;
}

static orion::Error
init(int argc, char** argv, int* exit_status)
{
    bool debug_mode = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string_view(argv[i]) == "--debug") {
            debug_mode = true;
            break;
        }
    }

#ifndef NDEBUG
    // Avoids stderr libGL messages
    // NOTE: this is only here because we have a bad permission setup on our testing machine,
    // which causes access to gpu to fail
    setenv("GSK_RENDERER", "opengl", 0); // also maybe try "cairo" instead
    // setenv("WEBKIT_DISABLE_DMABUF_RENDERER", "1", 0);
    // setenv("WEBKIT_DISABLE_COMPOSITING_MODE", "1", 0);
    //setenv("GDK_BACKEND", "x11", 0);
    setenv("LIBGL_ALWAYS_SOFTWARE", "1", 0);
    setenv("GALLIUM_DRIVER", "llvmpipe", 0);
    setenv("LIBGL_DEBUG", "quiet", 0);
    setenv("MESA_DEBUG", "0", 0);
#endif

	orion::log_info("orion-linux is starting");
    orion::log_info("App version: %s (WebKit %s)", APPLICATION_BUILD_ID, orion::webkit::get_webkit_version().c_str());
    orion::log_info("App is beta: %s", APPLICATION_IS_BETA ? "true" : "false");
    // WebKitGTK 6.0 has no API to turn its web process sandbox on or off; this environment
    // variable is the only switch. Warn loudly instead of refusing to start, so that
    // developers and test runs can still use it on purpose.
    if (getenv("WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS") != nullptr) {
        orion::log_warning("WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS is set: the WebKit sandbox is DISABLED. "
                           "Do not browse untrusted sites in this mode.");
    } else {
        orion::log_info("WebKit sandbox: not disabled by environment");
    }
    if (debug_mode) {
        orion::log_info("Debug mode: %s", debug_mode ? "true" : "false");
    }
    
	// log_debug() is compiled out when NDEBUG is defined (release builds). Arguments can hold
	// URLs (browsing data), so only the program name and option names are logged; positional
	// arguments and option values are redacted. The environment is never logged: it can hold secrets.
	orion::log_debug("CommandLine:");
	for (int i = 0; i < argc; ++i) {
		if (i == 0) {
			orion::log_debug("\t%s", argv[i]);
		} else if (argv[i][0] == '-') {
			const char* eq = strchr(argv[i], '=');
			orion::log_debug("\t%.*s%s", eq ? static_cast<int>(eq - argv[i]) : static_cast<int>(strlen(argv[i])), argv[i], eq ? "=<redacted>" : "");
		} else {
			orion::log_debug("\t<redacted>");
		}
	}

#ifndef NDEBUG
    // visually separate environment variables from the rest of the output
    printf("------------------------------------------------------------------------------------------------------------------------\n");
#endif

    // do not abort the program if SIGPIPE (broken pipe) signal is received
    signal(SIGPIPE, SIG_IGN);

    //flatpak specific migration to move existing dbs in wrong location
#if defined(FLATPAK_BUILD) && FLATPAK_BUILD
    std::filesystem::path datadir = orion::get_data_directory_path(APPLICATION_COMMAND, {});
    std::filesystem::path old_datadir = std::filesystem::path(g_get_home_dir()) / ".var" / "app" / "com.kagi.Orion" / "data";

    //checks whether new db exists, if not, checks for old db,
    //if old db exists first moves the wal and shm, then moves old db
    //renames are atomic and our condition is a new db existing and 
    if(datadir != old_datadir)
    {
        std::filesystem::path old_db_path = old_datadir / "profiles.db";
        std::filesystem::path new_db_path = datadir / "profiles.db";

        std::error_code ec;

        if(!std::filesystem::is_regular_file(new_db_path, ec) && std::filesystem::is_regular_file(old_db_path, ec))
        {
            VERIFY(orion::ensure_parent_directories(new_db_path));
            orion::log_info("found profiles database in old path but not new, moving to new path...");

            std::filesystem::path old_shm_path = old_datadir / "profiles.db-shm";
            std::filesystem::path new_shm_path = datadir / "profiles.db-shm";
            if(std::filesystem::is_regular_file(old_shm_path, ec))
            {
                std::filesystem::rename(old_shm_path, new_shm_path, ec);
                if(ec)
                {
                    orion::log_error("failed to move %s to %s: %s", old_shm_path.c_str(), new_shm_path.c_str(), ec.message().c_str());
                    RAISE(orion::ErrorCode::io, "failed to move %s to %s: %s", old_shm_path.c_str(), new_shm_path.c_str(), ec.message().c_str());
                }
                else
                {
                    orion::log_info("moved %s to %s", old_shm_path.c_str(), (new_shm_path).c_str());
                }
            }
            std::filesystem::path old_wal_path = old_datadir / "profiles.db-wal";
            std::filesystem::path new_wal_path = datadir / "profiles.db-wal";
            if(std::filesystem::is_regular_file(old_wal_path, ec))
            {
                std::filesystem::rename(old_wal_path, new_wal_path, ec);
                if(ec)
                {
                    orion::log_error("failed to move %s to %s: %s", old_wal_path.c_str(), new_wal_path.c_str(), ec.message().c_str());
                    RAISE(orion::ErrorCode::io, "failed to move %s to %s: %s", old_wal_path.c_str(), new_wal_path.c_str(), ec.message().c_str());
                }
                else
                {
                    orion::log_info("moved %s to %s", old_wal_path.c_str(), new_wal_path.c_str());
                }
            }

            std::filesystem::rename(old_db_path, new_db_path, ec);

            if(ec)
            {
                orion::log_error("failed to move %s to %s: %s", old_db_path.c_str(), new_db_path.c_str(), ec.message().c_str());
                RAISE(orion::ErrorCode::io, "failed to move %s to %s: %s", old_db_path.c_str(), new_db_path.c_str(), ec.message().c_str());
            }
            else
            {
                orion::log_info("moved %s to %s", old_db_path.c_str(), new_db_path.c_str());
            }
        }
    }
#endif

    // Sets the ref count to 1
    GApplication* app = G_APPLICATION(orion_app_new());
    orion::log_verbose("main: app_ref_count=%u", G_OBJECT(app)->ref_count);

    // g_application_register() decides whether this is the primary instance. It is called here
    // (not only inside g_application_run) because a remote instance must forward its resolved
    // arguments through the "remote-activate" action instead of running a main loop. The
    // later g_application_run() call finds the app already registered and unregisters it
    // when the loop ends.
    GError* err = NULL;
    gboolean success = g_application_register(app, NULL /* cancellable */, &err);
    if (!success) {
        orion::log_error("%s", err->message);
        g_clear_pointer(&err, g_error_free);
        RAISE(orion::ErrorCode::io, "failed to register application to d-bus");
    }

    // Resolve URIs here: relative file paths depend on this process's
    // current directory, which the primary instance does not share.
    std::vector<std::string> uris = orion_app_uris_from_args(argc, argv);
    // "--web-app=<url>" (from a web-app launcher) opens that site as an app.
    std::string web_app = orion_app_web_app_from_args(argc, argv);
    std::string web_app_arg = "--web-app=" + web_app;

    if(g_application_get_is_remote(app))
    {
        std::vector<const char*> remote_argv;
        remote_argv.push_back(argc > 0 ? argv[0] : APPLICATION_COMMAND);
        for (const auto& uri : uris) remote_argv.push_back(uri.c_str());
        if (!web_app.empty()) remote_argv.push_back(web_app_arg.c_str());
        GVariant* args = g_variant_ref_sink(g_variant_new_strv(remote_argv.data(), (gssize)remote_argv.size()));
        defer([args]{ g_variant_unref(args); });
        // A remote instance never runs the loop, so nothing else drops the reference from orion_app_new().
        defer([app]{ g_object_unref(app); });

#if NDEBUG
        g_action_group_activate_action(G_ACTION_GROUP(app), "remote-activate", args);
#else
        RAISE(orion::ErrorCode::assert, "attempted debug launch but another instance of the app was already running,\n"
            "close that to ensure you're interacting with a new instance");
#endif
    }
    else
    {
        // Drops the last reference once g_application_run() has unregistered the app
        // (which releases the reference taken by the registration) and finalizes it.
        defer([app]{
            orion::log_verbose("main: app_ref_count=%u", G_OBJECT(app)->ref_count);
            g_object_unref(app);
        });

        global_core_api = orion::CoreApi::create(APPLICATION_COMMAND); //intentionally passing APPLICATION_COMMAND for a more natural data path inside webkit
        auto core_api = global_core_api;
        core_api->set_debug_mode(debug_mode);
        core_api->set_password_storage(orion::app_password_storage());
        core_api->set_notification_provider(orion::app_notification_provider(app, core_api.get()));
        core_api->set_native_messaging_provider(orion::app_native_messaging_provider());
        core_api->set_permission_prompt_provider(orion::app_permission_prompt_provider());
        core_api->set_downloader_factory(orion::app_downloader_factory());

        VERIFY(core_api->init());

        orion_app_startup(ORION_APP(app));
        orion_app_open_uris(ORION_APP(app), uris);
        orion_app_open_web_app(ORION_APP(app), web_app);

        GMainContext* context = g_main_context_default();

        IterationData data{};
        data.context = context;
        data.app = app;

        core_api->set_iteration(iteration_cb, &data, std::chrono::milliseconds{1});
        // The iteration callback is only called once more by orion_app_quit(); the loop is
        // driven by GLib (see UvSource), not polled by a libuv timer.
        core_api->prepare_run_loop();
        GSource* uv_source = attach_uv_source(context);

        // GApplication quits when its use count drops to zero, and no window exists yet (the
        // first one is created asynchronously). The hold keeps it running until
        // orion_app_quit() calls g_application_quit().
        g_application_hold(app);

        // argv is not passed on: GApplication would reject file arguments, and they were
        // already handled above. This emits "activate", runs the main loop until
        // g_application_quit(), then emits "shutdown" and unregisters the app.
        char* run_argv[] = { argc > 0 ? argv[0] : const_cast<char*>(APPLICATION_COMMAND), nullptr };
        int run_status = g_application_run(app, 1, run_argv);

        g_source_destroy(uv_source);
        g_source_unref(uv_source);

        orion_app_cleanup(ORION_APP(app));

        if (exit_status) {
            *exit_status = run_status;
        }
    }

    SUCCEED();
}

static void
check_dispatch_arg_leaks()
{
    int count = orion::global_dispatch_arg_count.load(std::memory_order_relaxed);
    if (count != 0) {
        // This means that DispatchArg objects in orion RunLoop were not destroyed properly.
        orion::log_error("reamining DispatchArg objects count: %d (but 0 expected)", count);
    } else {
        orion::log_verbose("remaining DispatchArg objects count: %d", count);
    }
}

static void
check_core_api_leaks()
{
    int count = orion::global_core_api_count.load(std::memory_order_relaxed);
    if (count != 0) {
        // This means that CoreApi objects were not destroyed properly.
        orion::log_error("remaining CoreApi objects count: %d (but 0 expected)", count);
    } else {
        orion::log_verbose("remaining CoreApi objects count: %d", count);
    }
}

static void
check_run_loop_leaks()
{
    int count = orion::global_run_loop_count.load(std::memory_order_relaxed);
    if (count != 0) {
        // This means that RunLoop objects were not destroyed properly.
        orion::log_error("remaining RunLoop objects count: %d (but 0 expected)", count);
    } else {
        orion::log_verbose("remaining RunLoop objects count: %d", count);
    }
}

static void
check_webview_factory_leaks()
{
    int count = WebExtensions::global_webview_factory_count.load(std::memory_order_relaxed);
    if (count != 0) {
        // This means that WebExtensionWebViewFactoryImpl objects were not destroyed properly.
        orion::log_error("remaining WebExtensionWebViewFactoryImpl objects count: %d (but 0 expected)", count);
    } else {
        orion::log_verbose("remaining WebExtensionWebViewFactoryImpl objects count: %d", count);
    }
}

static void
check_object_leaks()
{
    check_dispatch_arg_leaks();
    check_core_api_leaks();
    check_run_loop_leaks();
    check_webview_factory_leaks();
}

int
main(int argc, char** argv)
{
    int exit_status = 0;
    orion::Error err = init(argc, argv, &exit_status);
    if (err) {
        orion::log_error("unhandled error (%s): %s", err.code_name().c_str(), err.to_string().c_str());
        return EXIT_FAILURE;
    }
    orion::log_verbose("orion exiting gracefully with exist status %d", exit_status);

    // This reset may still be needed to ensure that the global CoreApi is properly destroyed.
    // But it is probably unnecessary.
    global_core_api = nullptr;

    check_object_leaks();

	return exit_status;
}
