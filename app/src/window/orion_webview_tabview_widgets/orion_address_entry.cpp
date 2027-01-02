#include <gtk/gtk.h>
#include "app.h"

#include <common/src/log.h>

#include "orion_address_entry.h"

#include "util/dialog_util.h"
#include "util/search_engines.h"
#include "util/search_suggestions.h"
#include "util/search_suggestions_fetch.h"
#include "util/url_or_search_detector.h"

#include "window/main_window/main_window.h"
#include "window/main_window/orion_window_iface.h"

#include "window/search_completion_popover.h"
#include "window/search_popover.h"
#include "window/set_default_search_engine_dialog.h"

struct _OrionAddressEntryClass
{
    GtkEntryClass parent_class;

    //TODO: rename this
};

struct _OrionAddressEntry
{
	GtkEntry parent;

    GtkPopover* search_completion_popover;
    GtkPopover* search_popover;

    bool focus_within;
    guint64 suggestions_generation; // drops replies for text that has since changed

    // Search-engine suggestions: shown below the history rows.
    std::vector<SearchCompletionSuggestion>* history_rows;
    std::vector<SearchCompletionSuggestion>* web_rows;
    guint web_timer;           // debounce timer source
    GCancellable* web_request; // in-flight suggestions request
};

static constexpr guint kWebSuggestionsDebounceMs = 150;

static void orion_address_entry_cancel_web_suggestions(OrionAddressEntry* self);

G_DEFINE_TYPE(OrionAddressEntry, orion_address_entry, GTK_TYPE_ENTRY)

[[maybe_unused]] static void
orion_address_entry_popover_popup(OrionAddressEntry* self, GtkPopover* popover)
{
    GtkWidget* widget = GTK_WIDGET(self);
    GtkWidget* native = GTK_WIDGET(gtk_widget_get_native(widget));
    if(native)
    {
        gtk_popover_popup(popover);
    }
}

static void
orion_address_entry_popdown(OrionAddressEntry* self)
{
    gtk_popover_popdown(self->search_completion_popover);
    gtk_popover_popdown(self->search_popover);
}

static void
select_all_when_focused(gpointer data)
{
    OrionAddressEntry* self = ORION_ADDRESS_ENTRY(data);
    if(self->focus_within)
    {
        gtk_editable_select_region(GTK_EDITABLE(self), 0, -1);
    }
    g_object_unref(self);
}

// Counts address bar interactions on the window. A delayed search reply only
// moves focus to the page if the count is unchanged since the submission.
static const char* const interaction_key = "orion-address-entry-interaction";

static guint
orion_address_entry_interaction_count(GObject* win)
{
    return GPOINTER_TO_UINT(g_object_get_data(win, interaction_key));
}

// A new interaction also cancels a page focus request still waiting for its web
// view. shortcut: only the current tab's request is cancelled; a request left on
// a background tab could still fire, upgrade if tab switching during load matters.
static void
orion_address_entry_bump_interaction(GObject* win)
{
    g_object_set_data(win, interaction_key,
        GUINT_TO_POINTER(orion_address_entry_interaction_count(win) + 1));
    if (MAIN_IS_WINDOW(win)) {
        OrionWebviewTabContent* content = main_window_get_current_tab_content(MAIN_WINDOW(win));
        if (content) orion_webview_tab_content_cancel_page_focus(content);
    }
}

static void
on_focus_enter(GtkEventControllerFocus* controller, OrionAddressEntry* self)
{
    //gtk_editable_set_alignment(GTK_EDITABLE(self), 0.0f);
    self->focus_within = true;

    if (GObject* win = G_OBJECT(gtk_widget_get_root(GTK_WIDGET(self)))) {
        orion_address_entry_bump_interaction(win);
    }

    // GtkEntry processes the click that gave it focus after this callback and
    // would otherwise replace the selection with a cursor at the click point.
    g_idle_add_once(select_all_when_focused, g_object_ref(self));

    // TODO:
    //orion_address_entry_popover_popup(self, self->search_popover);
}

static void
on_focus_leave(GtkEventControllerFocus* controller, OrionAddressEntry* self)
{
    //gtk_editable_set_alignment(GTK_EDITABLE(self), 0.5f);
    self->focus_within = false;
    orion_address_entry_cancel_web_suggestions(self);

    OrionWindow* win = ORION_WINDOW(gtk_widget_get_root(GTK_WIDGET(self)));
    if(!win) return;

    std::string uri = orion_window_get_uri(win);

    gtk_editable_set_text(GTK_EDITABLE(self), uri.c_str());
    
    orion_address_entry_popdown(self);
}

// Stops the pending and in-flight search-engine suggestion requests and drops their rows.
static void
orion_address_entry_cancel_web_suggestions(OrionAddressEntry* self)
{
    g_clear_handle_id(&self->web_timer, g_source_remove);
    if (self->web_request) {
        g_cancellable_cancel(self->web_request);
        g_clear_object(&self->web_request);
    }
    if (self->web_rows) self->web_rows->clear();
}

// Shows the history rows with the search-engine suggestion rows below them.
static void
orion_address_entry_render_suggestions(OrionAddressEntry* self)
{
    std::vector<SearchCompletionSuggestion> rows = *self->history_rows;
    rows.insert(rows.end(), self->web_rows->begin(), self->web_rows->end());

    SearchCompletionPopover* popover = SEARCH_COMPLETION_POPOVER(self->search_completion_popover);
    search_completion_popover_set_suggestions(popover, rows);

    if (rows.empty()) {
        gtk_popover_popdown(self->search_completion_popover);
        return;
    }
    // gtk_widget_get_width() leaves out the CSS padding that header_bar.cpp adds for the overlay
    // buttons, so it is smaller than the bar and changes with the visible buttons. Use the
    // border box instead, so the popover is as wide as the bar and keeps one width while open.
    graphene_rect_t bounds;
    int width = gtk_widget_get_width(GTK_WIDGET(self));
    if (gtk_widget_compute_bounds(GTK_WIDGET(self), GTK_WIDGET(self), &bounds)) {
        width = static_cast<int>(bounds.size.width);
    }
    gtk_widget_set_size_request(GTK_WIDGET(popover), width, -1);
    const bool was_visible = gtk_widget_get_visible(GTK_WIDGET(popover));
    orion_address_entry_popover_popup(self, self->search_completion_popover);
    // When rows are replaced in a popover that is already open (history rows first, then the
    // search-engine rows), its window keeps the old height and the new rows stay out of view.
    // Ask the popover to size and place itself again.
    if (was_visible) gtk_popover_present(self->search_completion_popover);
}

// Asks the default search engine for suggestions for `text` and appends them as rows. Runs after
// the debounce delay. Nothing is sent when suggestions are off, in a private window unless the
// setting allows it, or when `text` is empty or looks like an address.
static void
orion_address_entry_fetch_web_suggestions(OrionAddressEntry* self, const std::string& text)
{
    if (!orion::should_fetch_search_suggestions(text)) return;

    OrionWindow* win = ORION_WINDOW(gtk_widget_get_root(GTK_WIDGET(self)));
    if (!win) return;

    const orion::ProfileId profile_id = orion_window_get_profile_id(win);
    const bool is_private = orion_window_get_private_mode(win) == orion::PrivateMode::yes;
    const guint64 generation = self->suggestions_generation;
    orion::gtk::WeakRefWrapper self_weak(self);

    global_core_api->get_setting(profile_id, orion::settings::search::autocomplete_search_engines,
        [self_weak, text, profile_id, is_private, generation](orion::GetSettingReply<bool> enabled_reply) {
            VERIFY_LOG(enabled_reply.err);
            if (enabled_reply.err || !enabled_reply.value) return;

            global_core_api->get_setting(profile_id, orion::settings::search::also_use_search_engine_in_private_browsing,
                [self_weak, text, profile_id, is_private, generation](orion::GetSettingReply<bool> private_reply) {
                    VERIFY_LOG(private_reply.err);
                    if (private_reply.err) return;
                    if (is_private && !private_reply.value) return;

                    global_core_api->get_setting(profile_id, orion::settings::search::search_engine,
                        [self_weak, text, generation](orion::GetSettingReply<orion::settings::SearchEngine> engine_reply) {
                            VERIFY_LOG(engine_reply.err);
                            if (engine_reply.err) return;

                            orion::SearchEngineInfo info{};
                            if (orion::get_search_engine_info(engine_reply.value, &info)
                                || info.suggestion_uri_template.empty()) {
                                return;
                            }

                            auto self_strong = self_weak.lock();
                            if (!self_strong) return;
                            OrionAddressEntry* self = ORION_ADDRESS_ENTRY(self_strong.get());
                            if (generation != self->suggestions_generation || !self->focus_within) return;

                            GCancellable* request = orion::fetch_search_suggestions(
                                info.suggestion_uri_template, text,
                                [self_weak, text, generation, search_template = info.search_uri_template](
                                    std::vector<std::string> suggestions) {
                                    auto self_strong = self_weak.lock();
                                    if (!self_strong) return;
                                    OrionAddressEntry* self = ORION_ADDRESS_ENTRY(self_strong.get());
                                    if (generation != self->suggestions_generation || !self->focus_within) return;

                                    self->web_rows->clear();
                                    for (const std::string& suggestion : suggestions) {
                                        self->web_rows->push_back({
                                            .title = suggestion,
                                            .uri = orion::get_search_uri(search_template, suggestion).uri(),
                                            .is_search = true,
                                        });
                                    }
                                    orion_address_entry_render_suggestions(self);
                                });
                            g_clear_object(&self->web_request);
                            self->web_request = request;
                        });
                });
        });
}

struct WebSuggestionsTimerData {
    OrionAddressEntry* entry; // timer is removed in dispose, so entry outlives it
    std::string text;
};

// Waits for typing to pause, then fetches. Each edit restarts the wait.
static void
orion_address_entry_schedule_web_suggestions(OrionAddressEntry* self, const std::string& text)
{
    if (!orion::should_fetch_search_suggestions(text)) return;
    self->web_timer = g_timeout_add_full(G_PRIORITY_DEFAULT, kWebSuggestionsDebounceMs,
        [](gpointer data) -> gboolean {
            auto* d = static_cast<WebSuggestionsTimerData*>(data);
            d->entry->web_timer = 0;
            orion_address_entry_fetch_web_suggestions(d->entry, d->text);
            return G_SOURCE_REMOVE;
        },
        new WebSuggestionsTimerData{self, text},
        [](gpointer data) { delete static_cast<WebSuggestionsTimerData*>(data); });
}

// Queries history for addresses matching `text` and shows them under the
// address bar, then schedules the search-engine suggestions. Replies for older text are dropped.
static void
orion_address_entry_update_suggestions(OrionAddressEntry* self, const std::string& text)
{
    OrionWindow* win = ORION_WINDOW(gtk_widget_get_root(GTK_WIDGET(self)));
    if(!win) return;

    orion::SearchHistoryForCompletionQuery query{
        .profile_id = orion_window_get_profile_id(win),
        .text = text,
        .limit = 8,
    };

    guint64 generation = self->suggestions_generation;
    orion::gtk::WeakRefWrapper self_weak(self);

    global_core_api->search_history_for_completion(query,
        [self_weak, generation](orion::GetHistoryEntriesReply reply) {
            VERIFY_LOG(reply.err);
            auto self_strong = self_weak.lock();
            if (!self_strong) return;
            OrionAddressEntry* self = ORION_ADDRESS_ENTRY(self_strong.get());
            if (generation != self->suggestions_generation || !self->focus_within) return;

            self->history_rows->clear();
            for (const auto& entry : reply.entries) {
                self->history_rows->push_back({ .title = entry.website, .uri = entry.address });
            }
            orion_address_entry_render_suggestions(self);
        });

    orion_address_entry_schedule_web_suggestions(self, text);
}

static void
on_changed(OrionAddressEntry* self, gpointer user_data)
{
    const gchar* text = gtk_editable_get_text(GTK_EDITABLE(self));
    orion::log_verbose("orion_address_entry: on_changed: text=%s", text);

    self->suggestions_generation++;
    orion_address_entry_cancel_web_suggestions(self);
    // A user edit (text differs from the page address) ends any pending page focus.
    if(self->focus_within)
    {
        if (GObject* win = G_OBJECT(gtk_widget_get_root(GTK_WIDGET(self)))) {
            if (ORION_IS_WINDOW(win) && orion_window_get_uri(ORION_WINDOW(win)) != text) {
                orion_address_entry_bump_interaction(win);
            }
        }
    }

    if(gtk_entry_get_text_length(GTK_ENTRY(self)) && self->focus_within)
    {
        gtk_popover_popdown(self->search_popover);
        orion_address_entry_update_suggestions(self, text ? text : "");
    }
    else
    {
        gtk_popover_popdown(self->search_completion_popover);
    }
}

// After the user submits the address bar, give keyboard focus to the page so
// Page Down, Space and the zoom keys work without a click. The Start Page and
// blank targets keep the address bar focus so the user can type right away.
static void
orion_address_entry_focus_page_after_navigation(GtkWindow* win, const std::string& uri)
{
    if (!win) return;
    if (uri.empty() || uri == "about:blank" || uri.rfind("orion://newtab", 0) == 0
        || !MAIN_IS_WINDOW(win)) {
        return;
    }
    OrionWebviewTabContent* content = main_window_get_current_tab_content(MAIN_WINDOW(win));
    if (content) orion_webview_tab_content_request_page_focus(content);
}

static void
orion_address_entry_load_uri(OrionAddressEntry* self, const std::string& uri)
{
    OrionWindow* win = ORION_WINDOW(gtk_widget_get_root(GTK_WIDGET(self)));
    if(!win) return;

    orion_address_entry_popdown(self);
    g_object_set(win, "uri", uri.c_str(), NULL);
    orion_address_entry_focus_page_after_navigation(GTK_WINDOW(win), uri);
}

static void
on_suggestion_activated(SearchCompletionPopover* popover, const char* uri, OrionAddressEntry* self)
{
    if (!uri || !*uri) return;
    orion_address_entry_load_uri(self, uri);
}

static gboolean
on_key_pressed(GtkEventControllerKey* controller, guint keyval, guint keycode, GdkModifierType state, OrionAddressEntry* self)
{
    SearchCompletionPopover* popover = SEARCH_COMPLETION_POPOVER(self->search_completion_popover);
    if (!gtk_widget_get_visible(GTK_WIDGET(popover))) return FALSE;

    switch (keyval) {
        case GDK_KEY_Down:
        case GDK_KEY_KP_Down:
            search_completion_popover_move_selection(popover, 1);
            return TRUE;
        case GDK_KEY_Up:
        case GDK_KEY_KP_Up:
            search_completion_popover_move_selection(popover, -1);
            return TRUE;
        case GDK_KEY_Escape:
            gtk_popover_popdown(self->search_completion_popover);
            return TRUE;
        default:
            return FALSE;
    }
}

static void
on_activate(OrionAddressEntry* self, gpointer user_data)
{
    OrionWindow* win = ORION_WINDOW(gtk_widget_get_root(GTK_WIDGET(self)));
    if(!win) return;

    // A suggestion picked with the arrow keys wins over the typed text.
    if (gtk_widget_get_visible(GTK_WIDGET(self->search_completion_popover))) {
        std::string selected = search_completion_popover_get_selected_uri(
            SEARCH_COMPLETION_POPOVER(self->search_completion_popover));
        if (!selected.empty()) {
            orion_address_entry_load_uri(self, selected);
            return;
        }
    }

    orion_address_entry_popdown(self);

    
    std::string user_input = gtk_editable_get_text(GTK_EDITABLE(self));
    orion_address_entry_bump_interaction(G_OBJECT(win));
    const guint submission = orion_address_entry_interaction_count(G_OBJECT(win));
    // Judge blank targets from what the user typed: the search URI never is blank.
    const bool keep_address_focus = user_input.empty() || user_input == "about:blank";

    orion::log_debug("orion_webview_tab_content_load_uri: is_probably_url=%d user_input=%s",
        orion::is_probably_url(user_input), user_input.c_str());

        
    orion::Uri uri{};
    if (orion::is_probably_url(user_input)) {
        uri = orion::Uri::parse_user_input(user_input.c_str());
        g_object_set(win, "uri", uri.uri().c_str(), NULL);
        orion_address_entry_focus_page_after_navigation(GTK_WINDOW(win), uri.uri());
        return;
    }

    // This is probably not a URL, treat it as a search query
    orion::ProfileId profile_id = orion_window_get_profile_id(win);
    orion::gtk::WeakRefWrapper win_weak(win);

    orion::get_search_engine_for_window(profile_id, orion_window_get_private_mode(win),
        [user_input,win_weak,profile_id,submission,keep_address_focus](orion::GetSettingReply<orion::settings::SearchEngine> reply){
            VERIFY_LOG(reply.err);

            orion::settings::SearchEngine default_engine = reply.value;

            orion::MatchSearchEnginesQuery query{
                .query_string = user_input,
                .profile_id = profile_id,
            };

            global_core_api->match_search_engines(query,
                [default_engine,win_weak,user_input,submission,keep_address_focus](orion::MatchSearchEnginesReply reply){
                    VERIFY_LOG(reply.err);

                    auto win_strong = win_weak.lock();
                    if (!win_strong) return;
                    OrionWindow* win = ORION_WINDOW(win_strong.get());

                    if (reply.matches.empty()) {
                        // Try to search using default search engine (if it is set)
                        if (default_engine == orion::settings::SearchEngine::none) {
                            //TODO: callback to then actually start the search
                            AdwDialog* dialog = set_default_search_engine_dialog_new(win);
                            adw_dialog_present(dialog, GTK_WIDGET(win));
                            return;
                        }

                        orion::SearchEngineInfo info{};
                        VERIFY_LOG(orion::get_search_engine_info(default_engine, &info));
                        
                        orion::Uri uri = orion::get_search_uri(info.search_uri_template, user_input);
                        
                        g_object_set(win, "uri", uri.uri().c_str(), NULL);
                        if (!keep_address_focus
                            && orion_address_entry_interaction_count(G_OBJECT(win)) == submission) {
                            orion_address_entry_focus_page_after_navigation(GTK_WINDOW(win), uri.uri());
                        }
                    } else {
                        // Use the first matched search engine
                        const orion::SearchEngineMatch& match = reply.matches[0];
                        
                        orion::Uri uri = orion::get_search_uri(match.search_url_template, match.search_query);
                        g_object_set(win, "uri", uri.uri().c_str(), NULL);
                        if (!keep_address_focus
                            && orion_address_entry_interaction_count(G_OBJECT(win)) == submission) {
                            orion_address_entry_focus_page_after_navigation(GTK_WINDOW(win), uri.uri());
                        }
                    }
                });
        });
    
    // Empty and about:blank keep the address bar focused so the user can type.
    if (!keep_address_focus) gtk_window_set_focus(GTK_WINDOW(win), NULL);
}



OrionAddressEntry*
orion_address_entry_new()
{
    OrionAddressEntry* entry = ORION_ADDRESS_ENTRY(g_object_new(ORION_ADDRESS_ENTRY_TYPE, NULL));
	return entry;
}

static void
widget_unparent_wrapper(gpointer ptr)
{
    gtk_widget_unparent(GTK_WIDGET(ptr));
}

static void
orion_address_entry_dispose(GObject* object)
{
    OrionAddressEntry* self = ORION_ADDRESS_ENTRY(object);

    orion_address_entry_cancel_web_suggestions(self);
    delete self->history_rows;
    self->history_rows = nullptr;
    delete self->web_rows;
    self->web_rows = nullptr;

    g_clear_pointer(&self->search_completion_popover, orion::gtk::widget_unparent_wrapper);
    g_clear_pointer(&self->search_popover, orion::gtk::widget_unparent_wrapper);

    G_OBJECT_CLASS(orion_address_entry_parent_class)->dispose(object);
}

static void
on_main_window_primary_pressed(MainWindow* win, gdouble x, gdouble y, OrionAddressEntry* entry)
{
    graphene_point_t win_point = {.x = (float)x, .y = (float)y}, entry_point{};
    if(gtk_widget_compute_point(GTK_WIDGET(win), GTK_WIDGET(entry), &win_point, &entry_point))
    {
        if(!gtk_widget_contains(GTK_WIDGET(entry), entry_point.x, entry_point.y))
        {
            orion_address_entry_popdown(entry);
        }
        else
        {
            // TODO:
            //orion_address_entry_popover_popup(entry, entry->search_popover);
        }
    }
}

static void
on_main_window_notify_active(MainWindow* win, GParamSpec* pspec, OrionAddressEntry* entry)
{
    if(!gtk_window_is_active(GTK_WINDOW(win)))
    {
        orion_address_entry_popdown(entry);
    }
}

static void
orion_address_entry_root(GtkWidget* widget)
{
    GTK_WIDGET_CLASS(orion_address_entry_parent_class)->root(widget);

    OrionAddressEntry* self = ORION_ADDRESS_ENTRY(widget);

    MainWindow* win = MAIN_WINDOW(gtk_widget_get_root(widget));

    g_signal_connect_object(win, "primary-pressed", G_CALLBACK(on_main_window_primary_pressed), self, G_CONNECT_DEFAULT);
    g_signal_connect_object(win, "notify::is-active", G_CALLBACK(on_main_window_notify_active), self, G_CONNECT_DEFAULT);
}

static void
on_root_uri_notify(gpointer data)
{
    OrionAddressEntry* self = ORION_ADDRESS_ENTRY(data);
    
    if(!self->focus_within)
    {
        OrionWindow* win = ORION_WINDOW(gtk_widget_get_root(GTK_WIDGET(self)));
        if(!win) return;

        std::string uri = orion_window_get_uri(win);

        gtk_editable_set_text(GTK_EDITABLE(self), uri.c_str());
    }
}

static void
orion_address_entry_init(OrionAddressEntry* self)
{
    gtk_widget_set_name(GTK_WIDGET(self),"address-entry");

    self->history_rows = new std::vector<SearchCompletionSuggestion>();
    self->web_rows = new std::vector<SearchCompletionSuggestion>();

    self->search_completion_popover = search_completion_popover_new();
    self->search_popover = search_popover_new();

    gtk_widget_set_parent(GTK_WIDGET(self->search_completion_popover), GTK_WIDGET(self));
    gtk_widget_set_parent(GTK_WIDGET(self->search_popover), GTK_WIDGET(self));
    gtk_widget_set_focusable(GTK_WIDGET(self->search_completion_popover), false);
    gtk_widget_set_focusable(GTK_WIDGET(self->search_popover), false);
    gtk_popover_set_autohide(self->search_completion_popover, false);
    gtk_popover_set_autohide(self->search_popover, false);

    GtkEventController* focus_controller = gtk_event_controller_focus_new();
    g_signal_connect(focus_controller, "enter", G_CALLBACK(on_focus_enter), self);
    g_signal_connect(focus_controller, "leave", G_CALLBACK(on_focus_leave), self);
    gtk_widget_add_controller(GTK_WIDGET(self), focus_controller);

    g_signal_connect(self, "changed", G_CALLBACK(on_changed), NULL);
    g_signal_connect(self, "activate", G_CALLBACK(on_activate), NULL);
    g_signal_connect(self->search_completion_popover, "suggestion-activated", G_CALLBACK(on_suggestion_activated), self);

    // Capture phase: arrow keys must reach us before GtkText moves the cursor.
    GtkEventController* key_controller = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(key_controller, GTK_PHASE_CAPTURE);
    g_signal_connect(key_controller, "key-pressed", G_CALLBACK(on_key_pressed), self);
    gtk_widget_add_controller(GTK_WIDGET(self), key_controller);

    GtkExpression* root_expression = gtk_property_expression_new(GTK_TYPE_WIDGET, NULL, "root");
    GtkExpression* uri_expression = gtk_property_expression_new(ORION_TYPE_WINDOW, root_expression, "uri");
    gtk_expression_watch(uri_expression, self, on_root_uri_notify, self, NULL);
    gtk_expression_unref(uri_expression);
}

static void
orion_address_entry_class_init(OrionAddressEntryClass* klass)
{
    GObjectClass* object_class = G_OBJECT_CLASS(klass);
    object_class->dispose = orion_address_entry_dispose;

    GtkWidgetClass* widget_class = GTK_WIDGET_CLASS(klass);
    widget_class->root = orion_address_entry_root;
}
