#define ENABLE_VERBOSE_LOGS 0

#include "action_internal.h"
#include "util/action_util.h"
#include "util/compatibility_mode.h"
#include "util/container_util.h"
#include "util/data_util.h"
#include "util/dialog_util.h"
#include "util/favorites_util.h"
#include "util/file_util.h"
#include "util/html_description_util.h"
#include "util/menu_util.h"
#include "util/profile_manager.h"
#include "util/ref_util.h"
#include "util/text_util.h"
#include "window/downloads_dialog.h"
#include "window/main_window/main_window.h"
#include "window/orion_webview_tabview_widgets/scripts/orion_internals_scripts.h"
#include <adwaita.h>
#include <common/src/log.h>
#include <common/src/ptr_util.h>
#include <common/src/string_util.h>
#include <common/src/time_util.h>
#include <common/src/uuid.h>
#include <core/downloader.h>
#include <core/settings.h>
#include <filesystem>

namespace orion::gtk::main_window {

void
show_downloads(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    adw_dialog_present(downloads_dialog_new(), GTK_WIDGET(user_data));
}

void
open_file_by_path(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    size_t length = 0;
    const char* path = g_variant_get_string(parameter, &length);
    GFile* file = g_file_new_for_path(path);
    defer([file]{ g_object_unref(file); });
    GtkFileLauncher* launcher = gtk_file_launcher_new(file);
    defer([launcher]{ g_object_unref(launcher); });
    gtk_file_launcher_launch(launcher, NULL, NULL, NULL, NULL);
}

void
open_download(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::DownloadId download_id(g_variant_get_int64(parameter));
    global_core_api->get_downloads({download_id}, [](orion::GetDownloadsReply reply){
        VERIFY_LOG(reply.err);
        if(!reply.downloads.size())
        {
            orion::log_error("open_download(): failed to find download");
        }
        else
        {
            auto& download = reply.downloads.at(0);
            if(download.operation_state == orion::DownloadOperationState::finished)
            {
                std::filesystem::path path = std::filesystem::path(download.path)/download.name;
                GFile* file = g_file_new_for_path(path.c_str());
                defer([file]{ g_object_unref(file); });
                GtkFileLauncher* launcher = gtk_file_launcher_new(file);
                defer([launcher]{ g_object_unref(launcher); });
                gtk_file_launcher_launch(launcher, NULL, NULL, NULL, NULL);
            }
            else if(download.operation_state == orion::DownloadOperationState::downloading)
            {
                OrionApp* app = ORION_APP(g_application_get_default());
                orion_app_schedule_download_for_opening(app, download.id);
            }
        }
    });
}

void
show_file_in_file_manager(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    size_t length = 0;
    const char* full_path = g_variant_get_string(parameter, &length);
    if(!full_path)
    {
        orion::log_error("show_file_in_file_manager: triggered with a NULL string");
    }

    std::filesystem::path path = full_path;
    orion::log_verbose("show_in_file_manager: attempting to show for path %s", path.c_str());
    std::error_code ec{};
    //TODO: redo this using async operations to avoid blocking ui thread
    bool file_exists = std::filesystem::exists(path, ec);
    if(ec)
    {
        orion::log_error("show_in_file_manager(): failed to check if file exists, message: %s", ec.message().c_str());
        return;
    }
    if(file_exists)
    {
        GFile* file = g_file_new_for_path(path.c_str());
        defer([file]{ g_object_unref(file); });
        GtkFileLauncher* launcher = gtk_file_launcher_new(file);
        defer([launcher]{ g_object_unref(launcher); });
        gtk_file_launcher_open_containing_folder(launcher, NULL, NULL, NULL, NULL);
    }
    else
    {
        bool is_directory = std::filesystem::is_directory(path.parent_path(), ec);
        if(!is_directory || ec)
        {
            orion::log_debug("show_in_file_manager(): failed parent path is directory check");
            if(ec) orion::log_debug("std::filesystem::is_directory error message: %s", ec.message().c_str());
            return;
        }
        GFile* file = g_file_new_for_path(path.parent_path().c_str());
        defer([file]{ g_object_unref(file); });
        GtkFileLauncher* launcher = gtk_file_launcher_new(file);
        defer([launcher]{ g_object_unref(launcher); });
        gtk_file_launcher_launch(launcher, NULL, NULL, NULL, NULL);
    }
}

void
remove_download_item(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::DownloadId id(g_variant_get_int64(parameter));
    orion::DeleteDownloadsQuery query{
        .ids = {id},
    };
    global_core_api->delete_downloads(query, [](orion::DeleteDownloadsReply reply){ VERIFY_LOG(reply.err); });
}

void
stop_download(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    orion::DownloadId id(g_variant_get_int64(parameter));
    OrionApp* app = ORION_APP(g_application_get_default());
    auto download = orion_app_get_downloader_for_id(app, id);
    if(const std::shared_ptr<orion::Downloader>* downloader = std::get_if<std::shared_ptr<orion::Downloader>>(&download))
    {
        (*downloader)->cancel();
    }
    else if(const orion::gtk::WeakRefWrapper* download_weak = std::get_if<orion::gtk::WeakRefWrapper>(&download))
    {
        auto download_strong = download_weak->lock();
        if(download_strong)
        {
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
            orion::UpdateDownloadQuery query{};
            query.id = id;
            query.update_operation_state = true;
            query.operation_state = orion::DownloadOperationState::cancelling;
            global_core_api->update_downloads({query}, [](orion::Error err){ VERIFY_LOG(err); });
            webkit_download_cancel(WEBKIT_DOWNLOAD(download_strong.get()));
#endif
        }
    }
}

void
resume_download(GSimpleAction* self, GVariant* parameter, gpointer user_data)
{
    //TODO: resume instead of redoing download - complex, somewhat low priority
    orion::DownloadId id(g_variant_get_int64(parameter));

    global_core_api->get_downloads({id}, [](orion::GetDownloadsReply reply){
        VERIFY_LOG(reply.err);

        if(!reply.downloads.size())
        {
            return;
        }
        orion::DownloadDto& download = reply.downloads.at(0);

        std::shared_ptr<orion::Downloader> downloader = global_core_api->create_downloader();
        downloader->set_uri(download.origin_uri);
        auto progress_cb = [id = download.id](const orion::Downloader::Progress& progress){
            orion::UpdateDownloadQuery query{};
            query.id = id;
            query.update_total_size = true;
            query.total_size = std::max(progress.content_length, progress.total_received);
            query.update_current_size = true;
            query.current_size = progress.total_received;
            query.update_operation_state = true;
            query.operation_state = orion::DownloadOperationState::downloading;
            orion::log_verbose("downloader progress cb: cr %zu, cl %zu, ep %lf, tr %zu", progress.chunk_received, progress.content_length, progress.estimated_progress, progress.total_received);
            global_core_api->update_downloads({query}, [](orion::Error err){ VERIFY_LOG(err); });
        };
        downloader->set_progress_cb(progress_cb);
        auto finished_cb = [id = download.id](orion::Error err){

            auto* id_ptr = new orion::DownloadId(id);
            //deferring destruction of downloader so that it does not happen while inside its callback
            g_idle_add_full(G_PRIORITY_DEFAULT, [](gpointer user_data){
                
                auto* id_ptr = static_cast<orion::DownloadId*>(user_data);
                OrionApp* app = ORION_APP(g_application_get_default());
                orion_app_remove_download_for_id(app, *id_ptr);
                return G_SOURCE_REMOVE;

            }, id_ptr, [](gpointer data){

                delete static_cast<orion::DownloadId*>(data);
            });

            orion::UpdateDownloadQuery query{};
            query.id = id;
            if(err)
            {
                query.operation_state = orion::DownloadOperationState::failed;
                query.update_operation_state = true;
            }
            else
            {
                query.operation_state = orion::DownloadOperationState::finished;
                query.update_operation_state = true;
            }
            global_core_api->update_downloads({query}, [](orion::Error err){ VERIFY_LOG(err); });
            VERIFY_LOG(err);
        };
        downloader->set_finished_cb(finished_cb);


        downloader->set_target_path(std::filesystem::path(download.path) / download.name); //redo this
        downloader->set_overwrite_existing(true);
        downloader->start_download();
        OrionApp* app = ORION_APP(g_application_get_default());
        orion_app_add_download_with_id(app, downloader, download.id);
    });
}


} // namespace orion::gtk::main_window
