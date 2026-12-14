#include "manage_containers_dialog.h"

#include <glib/gi18n.h>
#include <string>
#include <vector>

#include <common/src/defer.h>
#include <common/src/log.h>
#include <core/core_api.h>

#include "global_core_api.h"
#include "util/container_util.h"
#include "util/ref_util.h"
#include <common/src/uri.h>
#include "window/main_window/main_window.h"
#include "webextensions/webview_factory_host.h"
#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
#include <webkit/webkit.h>
#endif

struct _ManageContainersDialog
{
    AdwDialog parent;
    AdwPreferencesGroup* group;
    std::vector<GtkWidget*>* rows; // rows currently in the group
    AdwPreferencesGroup* rules_group;
    std::vector<GtkWidget*>* rule_rows; // rows currently in rules_group
    std::vector<orion::ContainerDto>* containers; // last loaded list
    int64_t profile_id;
};

G_DEFINE_TYPE(ManageContainersDialog, manage_containers_dialog, ADW_TYPE_DIALOG)

static void manage_containers_dialog_reload(ManageContainersDialog* self);

static GtkStringList*
color_model()
{
    GtkStringList* list = gtk_string_list_new(NULL);
    for (const char* const* c = orion::containers::color_names(); *c; ++c) {
        gtk_string_list_append(list, *c);
    }
    return list;
}

static guint
color_index(const std::string& color)
{
    guint i = 0;
    for (const char* const* c = orion::containers::color_names(); *c; ++c, ++i) {
        if (color == *c) return i;
    }
    return 0;
}

// Read a row's name and color and save them.
static void
save_row(GtkWidget* row)
{
    int64_t id = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(row), "container-id"));
    GtkDropDown* dropdown = GTK_DROP_DOWN(g_object_get_data(G_OBJECT(row), "color-dropdown"));
    const char* name = gtk_editable_get_text(GTK_EDITABLE(row));
    if (!name || !*name) return;

    orion::ContainerDto query{};
    query.id = id;
    query.name = name;
    GtkStringObject* color = GTK_STRING_OBJECT(gtk_drop_down_get_selected_item(dropdown));
    query.color = color ? gtk_string_object_get_string(color) : "gray";
    query.icon_name = (const char*)g_object_get_data(G_OBJECT(row), "icon-name");
    global_core_api->update_container(query, [](orion::Error err){ VERIFY_LOG(err); });
}

static void
on_row_apply(AdwEntryRow* row, gpointer)
{
    save_row(GTK_WIDGET(row));
}

static void
on_color_selected(GtkDropDown* dropdown, GParamSpec*, gpointer row)
{
    save_row(GTK_WIDGET(row));
}

static void
on_delete_response(AdwAlertDialog* alert, const char* response, gpointer user_data)
{
    orion::gtk::WeakRefWrapper* self_weak = static_cast<orion::gtk::WeakRefWrapper*>(user_data);
    defer([self_weak]{ delete self_weak; });
    if (g_strcmp0(response, "delete") != 0) return;
    int64_t id = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(alert), "container-id"));
    orion::gtk::WeakRefWrapper weak = *self_weak;

#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
    // Remove the container's cookies and website data with it.
    if (auto strong = weak.lock()) {
        GtkRoot* root = gtk_widget_get_root(GTK_WIDGET(strong.get()));
        if (root && MAIN_IS_WINDOW(root)) {
            auto& factory = main_window_get_current_webview_factory(MAIN_WINDOW(root));
            if (auto* session = (WebKitNetworkSession*)factory.network_session(id)) {
                webkit_website_data_manager_clear(webkit_network_session_get_website_data_manager(session),
                    WEBKIT_WEBSITE_DATA_ALL, 0, nullptr, nullptr, nullptr);
            }
        }
    }
#endif
    global_core_api->delete_container(id, [weak](orion::Error err){
        VERIFY_LOG(err);
        auto strong = weak.lock();
        if (!strong) return;
        manage_containers_dialog_reload(MANAGE_CONTAINERS_DIALOG(strong.get()));
    });
}

static void
on_delete_clicked(GtkButton* button, gpointer user_data)
{
    ManageContainersDialog* self = MANAGE_CONTAINERS_DIALOG(user_data);
    GtkWidget* row = GTK_WIDGET(g_object_get_data(G_OBJECT(button), "row"));
    int64_t id = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(row), "container-id"));
    const char* name = gtk_editable_get_text(GTK_EDITABLE(row));

    gchar* heading = g_strdup_printf(_("Delete \u201c%s\u201d?"), name);
    defer([heading]{ g_free(heading); });
    AdwDialog* alert = adw_alert_dialog_new(heading,
        _("Its cookies and website data are removed. Open tabs in it keep working until "
          "closed; after a restart they open in the default container."));
    adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(alert), "cancel", _("Cancel"), "delete", _("Delete"), NULL);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(alert), "delete", ADW_RESPONSE_DESTRUCTIVE);
    adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(alert), "cancel");
    g_object_set_data(G_OBJECT(alert), "container-id", GSIZE_TO_POINTER((gsize)id));
    g_signal_connect(alert, "response", G_CALLBACK(on_delete_response), new orion::gtk::WeakRefWrapper(self));
    adw_dialog_present(alert, GTK_WIDGET(self));
}

static void
on_add_clicked(GtkButton* button, gpointer user_data)
{
    ManageContainersDialog* self = MANAGE_CONTAINERS_DIALOG(user_data);
    orion::ContainerDto query{};
    query.profile_id = orion::ProfileId(self->profile_id);
    query.name = _("New Container");
    query.color = "blue";
    query.icon_name = "folder-symbolic";
    orion::gtk::WeakRefWrapper weak(self);
    global_core_api->create_container(query, [weak](orion::CreateContainerReply reply){
        VERIFY_LOG(reply.err);
        auto strong = weak.lock();
        if (!strong) return;
        manage_containers_dialog_reload(MANAGE_CONTAINERS_DIALOG(strong.get()));
    });
}

static GtkWidget*
make_row(ManageContainersDialog* self, const orion::ContainerDto& c)
{
    GtkWidget* row = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), _("Name"));
    gtk_editable_set_text(GTK_EDITABLE(row), c.name.c_str());
    adw_entry_row_set_show_apply_button(ADW_ENTRY_ROW(row), TRUE);
    g_object_set_data(G_OBJECT(row), "container-id", GSIZE_TO_POINTER((gsize)c.id));
    g_object_set_data_full(G_OBJECT(row), "icon-name", g_strdup(c.icon_name.c_str()), g_free);

    // Color mark, same as on the tab
    GtkWidget* stripe = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(stripe, "container-stripe");
    gtk_widget_set_name(stripe, orion::containers::css_class_for_color(c.color).c_str());
    gtk_widget_set_valign(stripe, GTK_ALIGN_CENTER);
    adw_entry_row_add_prefix(ADW_ENTRY_ROW(row), stripe);

    GtkStringList* colors = color_model();
    GtkWidget* dropdown = gtk_drop_down_new(G_LIST_MODEL(colors), NULL);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(dropdown), color_index(c.color));
    gtk_widget_set_valign(dropdown, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(dropdown, _("Color"));
    g_object_set_data(G_OBJECT(row), "color-dropdown", dropdown);
    g_object_set_data(G_OBJECT(row), "stripe", stripe);
    adw_entry_row_add_suffix(ADW_ENTRY_ROW(row), dropdown);

    GtkWidget* del = gtk_button_new_from_icon_name("user-trash-symbolic");
    gtk_widget_add_css_class(del, "flat");
    gtk_widget_set_valign(del, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(del, _("Delete Container"));
    g_object_set_data(G_OBJECT(del), "row", row);
    g_signal_connect(del, "clicked", G_CALLBACK(on_delete_clicked), self);
    adw_entry_row_add_suffix(ADW_ENTRY_ROW(row), del);

    g_signal_connect(row, "apply", G_CALLBACK(on_row_apply), NULL);
    g_signal_connect(dropdown, "notify::selected", G_CALLBACK(+[](GtkDropDown* dd, GParamSpec* p, gpointer row){
        GtkWidget* stripe = GTK_WIDGET(g_object_get_data(G_OBJECT(row), "stripe"));
        GtkStringObject* color = GTK_STRING_OBJECT(gtk_drop_down_get_selected_item(dd));
        if (stripe && color) {
            gtk_widget_set_name(stripe, orion::containers::css_class_for_color(gtk_string_object_get_string(color)).c_str());
        }
        on_color_selected(dd, p, row);
    }), row);
    return row;
}

static void
on_rule_delete_clicked(GtkButton* button, gpointer user_data)
{
    ManageContainersDialog* self = MANAGE_CONTAINERS_DIALOG(user_data);
    const char* site = (const char*)g_object_get_data(G_OBJECT(button), "site");
    orion::containers::set_rule(orion::ProfileId(self->profile_id), site, -1);
    manage_containers_dialog_reload(self);
}

static void
on_rule_add_apply(AdwEntryRow* row, gpointer user_data)
{
    ManageContainersDialog* self = MANAGE_CONTAINERS_DIALOG(user_data);
    std::string site = gtk_editable_get_text(GTK_EDITABLE(row));
    // Accept a pasted address: keep only the host[:port].
    if (site.find("://") != std::string::npos) {
        site = orion::Uri::parse_strict(site.c_str()).authority();
    }
    while (!site.empty() && (site.back() == '/' || site.back() == ' ')) site.pop_back();
    while (!site.empty() && site.front() == ' ') site.erase(0, 1);
    if (site.rfind("www.", 0) == 0) site.erase(0, 4);
    if (site.empty()) return;
    GtkDropDown* dropdown = GTK_DROP_DOWN(g_object_get_data(G_OBJECT(row), "container-dropdown"));
    guint index = gtk_drop_down_get_selected(dropdown);
    if (index >= self->containers->size()) return;
    orion::containers::set_rule(orion::ProfileId(self->profile_id), site, (*self->containers)[index].id);
    manage_containers_dialog_reload(self);
}

static void
rebuild_rules(ManageContainersDialog* self)
{
    for (GtkWidget* row : *self->rule_rows) {
        adw_preferences_group_remove(self->rules_group, row);
    }
    self->rule_rows->clear();

    auto name_of = [self](int64_t id) -> std::string {
        for (const auto& c : *self->containers) if (c.id == id) return c.name;
        return _("Deleted container");
    };
    for (const auto& [site, container_id] : orion::containers::rules(orion::ProfileId(self->profile_id))) {
        GtkWidget* row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), site.c_str());
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), name_of(container_id).c_str());
        GtkWidget* del = gtk_button_new_from_icon_name("user-trash-symbolic");
        gtk_widget_add_css_class(del, "flat");
        gtk_widget_set_valign(del, GTK_ALIGN_CENTER);
        gtk_widget_set_tooltip_text(del, _("Remove Rule"));
        g_object_set_data_full(G_OBJECT(del), "site", g_strdup(site.c_str()), g_free);
        g_signal_connect(del, "clicked", G_CALLBACK(on_rule_delete_clicked), self);
        adw_action_row_add_suffix(ADW_ACTION_ROW(row), del);
        adw_preferences_group_add(self->rules_group, row);
        self->rule_rows->push_back(row);
    }

    if (self->containers->empty()) return;
    GtkWidget* add = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(add), _("Add a site, for example example.com"));
    adw_entry_row_set_show_apply_button(ADW_ENTRY_ROW(add), TRUE);
    GtkStringList* names = gtk_string_list_new(NULL);
    for (const auto& c : *self->containers) gtk_string_list_append(names, c.name.c_str());
    GtkWidget* dropdown = gtk_drop_down_new(G_LIST_MODEL(names), NULL);
    gtk_widget_set_valign(dropdown, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(dropdown, _("Container"));
    g_object_set_data(G_OBJECT(add), "container-dropdown", dropdown);
    adw_entry_row_add_suffix(ADW_ENTRY_ROW(add), dropdown);
    g_signal_connect(add, "apply", G_CALLBACK(on_rule_add_apply), self);
    g_signal_connect(add, "entry-activated", G_CALLBACK(on_rule_add_apply), self);
    adw_preferences_group_add(self->rules_group, add);
    self->rule_rows->push_back(add);
}

static void
manage_containers_dialog_reload(ManageContainersDialog* self)
{
    if (!self->profile_id) return;
    orion::gtk::WeakRefWrapper weak(self);
    global_core_api->get_containers(orion::ProfileId(self->profile_id), [weak](orion::GetContainersReply reply){
        VERIFY_LOG(reply.err);
        auto strong = weak.lock();
        if (!strong) return;
        ManageContainersDialog* self = MANAGE_CONTAINERS_DIALOG(strong.get());
        for (GtkWidget* row : *self->rows) {
            adw_preferences_group_remove(self->group, row);
        }
        self->rows->clear();
        for (const auto& c : reply.containers) {
            GtkWidget* row = make_row(self, c);
            adw_preferences_group_add(self->group, row);
            self->rows->push_back(row);
        }
        *self->containers = reply.containers;
        orion::containers::with_rules(orion::ProfileId(self->profile_id), [weak](){
            auto strong = weak.lock();
            if (!strong) return;
            rebuild_rules(MANAGE_CONTAINERS_DIALOG(strong.get()));
        });
    });
}

static void
on_map(GtkWidget* widget, gpointer)
{
    ManageContainersDialog* self = MANAGE_CONTAINERS_DIALOG(widget);
    GtkRoot* root = gtk_widget_get_root(widget);
    if (!root || !MAIN_IS_WINDOW(root)) {
        orion::log_warning("manage_containers_dialog: not shown in a main window");
        return;
    }
    self->profile_id = main_window_get_current_profile_id(MAIN_WINDOW(root)).value;
    manage_containers_dialog_reload(self);
}

static void
manage_containers_dialog_finalize(GObject* object)
{
    ManageContainersDialog* self = MANAGE_CONTAINERS_DIALOG(object);
    delete self->rows;
    delete self->rule_rows;
    delete self->containers;
    G_OBJECT_CLASS(manage_containers_dialog_parent_class)->finalize(object);
}

static void
manage_containers_dialog_init(ManageContainersDialog* self)
{
    self->rows = new std::vector<GtkWidget*>();
    self->rule_rows = new std::vector<GtkWidget*>();
    self->containers = new std::vector<orion::ContainerDto>();

    adw_dialog_set_title(ADW_DIALOG(self), _("Containers"));
    adw_dialog_set_content_width(ADW_DIALOG(self), 520);
    adw_dialog_set_content_height(ADW_DIALOG(self), 480);

    GtkWidget* toolbar_view = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(toolbar_view), adw_header_bar_new());

    GtkWidget* page = adw_preferences_page_new();
    self->group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_description(self->group,
        _("Each container keeps its own cookies and website data, so you can be signed in to "
          "the same site with different accounts. Open a tab in a container from the New Tab menu."));

    GtkWidget* add = gtk_button_new_with_label(_("Add Container"));
    gtk_widget_add_css_class(add, "flat");
    g_signal_connect(add, "clicked", G_CALLBACK(on_add_clicked), self);
    adw_preferences_group_set_header_suffix(self->group, add);

    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), self->group);

    self->rules_group = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(self->rules_group, _("Site Rules"));
    adw_preferences_group_set_description(self->rules_group,
        _("These sites always open in their container. A rule for a site also covers its subdomains."));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), self->rules_group);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(toolbar_view), page);
    adw_dialog_set_child(ADW_DIALOG(self), toolbar_view);

    g_signal_connect(self, "map", G_CALLBACK(on_map), NULL);
}

static void
manage_containers_dialog_class_init(ManageContainersDialogClass* klass)
{
    G_OBJECT_CLASS(klass)->finalize = manage_containers_dialog_finalize;
}

AdwDialog*
manage_containers_dialog_new()
{
    return ADW_DIALOG(g_object_new(MANAGE_CONTAINERS_DIALOG_TYPE, NULL));
}
