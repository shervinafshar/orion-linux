#if defined(ENABLE_WEBKIT) && ENABLE_WEBKIT
#include <gdk/gdk.h>
#include <common/src/log.h>
#include <webkit/webkit.h>
#include "../app.h"
#include "permissions_request_dialog.h"
#include "../util/text_util.h"
#include <common/src/log.h>
#include "orion_webview_tabview_widgets/permission_handler.h"

namespace //force internal linkage to avoid potential ODR violations
{
    struct PermissionReqestDialogCppWrapper
    {
        std::string website;
        orion::ProfileId profile_id{};
        std::shared_ptr<orion::gtk::GObjectPtr> request_ultra_ptr;
    };
}

struct _PermissionsRequestDialog
{
	AdwDialog parent;
    GtkLabel* perm_label;
    GtkLabel* change_label;
    gboolean request_handeled = FALSE;
    PermissionHandler* handler;
    PermissionReqestDialogCppWrapper cpp_wrapper;
};

G_DEFINE_TYPE(PermissionsRequestDialog, permissions_request_dialog, ADW_TYPE_DIALOG)

AdwDialog*
permissions_request_dialog_new(
    PermissionHandler* handler, const std::string& website, orion::ProfileId profile_id, std::shared_ptr<orion::gtk::GObjectPtr> request_ultra_ptr)
{
    orion::log_debug("permissions_request_dialog_new");
    PermissionsRequestDialog* dialog = PERMISSIONS_REQUEST_DIALOG(g_object_new(PERMISSIONS_REQUEST_DIALOG_TYPE, NULL));
    
    dialog->cpp_wrapper.request_ultra_ptr = request_ultra_ptr;

    dialog->handler = handler;
    dialog->cpp_wrapper.website = website;
    dialog->cpp_wrapper.profile_id = profile_id;

    gtk_label_set_text(dialog->perm_label, handler->primary_description(website).c_str());
    gtk_label_set_text(dialog->change_label, handler->secondary_description().c_str());
    
	return ADW_DIALOG(dialog);
}

static void 
resolve_request(gpointer user_data, gboolean allow, gboolean remember_choice)
{
    PermissionsRequestDialog* dialog = PERMISSIONS_REQUEST_DIALOG(user_data);
    WebKitPermissionRequest* request = WEBKIT_PERMISSION_REQUEST(dialog->cpp_wrapper.request_ultra_ptr.get()->get());

    if (allow) {
        webkit_permission_request_allow(request);
    } else {
        webkit_permission_request_deny(request);
    }

    if (remember_choice)
    {
        if (allow) {
            dialog->handler->allow_persistently(dialog->cpp_wrapper.website, dialog->cpp_wrapper.profile_id);
        } else {
            dialog->handler->deny_persistently(dialog->cpp_wrapper.website, dialog->cpp_wrapper.profile_id);
        }
    }

    orion::log_debug(
        "user chose: permission is granted: %s, choice is remembered: %s",
        allow ? "TRUE" : "FALSE",
        remember_choice ?  "TRUE" : "FALSE"
    );

    dialog->request_handeled = TRUE;
    
    adw_dialog_close(ADW_DIALOG(user_data));
}

static void
permissions_request_dialog_init(PermissionsRequestDialog* win)
{
	gtk_widget_init_template(GTK_WIDGET(win));
    std::construct_at(&win->cpp_wrapper);
}

static void
on_allow_once_button_clicked(GtkButton* button, gpointer user_data)
{
    resolve_request(user_data, TRUE, FALSE);
}

static void
on_allow_always_button_clicked(GtkButton* button, gpointer user_data)
{
    resolve_request(user_data, TRUE, TRUE);
}

static void
on_never_allow_button_clicked(GtkButton* button, gpointer user_data)
{
    resolve_request(user_data, FALSE, TRUE);
}

static void
on_dont_allow_button_clicked(GtkButton* button, gpointer user_data)
{
    resolve_request(user_data, FALSE, FALSE);
}

static void
permissions_request_dialog_finalize(GObject* object)
{
    orion::log_debug("permissions_request_dialog_finalize()");
    PermissionsRequestDialog* dialog = PERMISSIONS_REQUEST_DIALOG(object);
    
    if(!dialog->request_handeled){
        orion::log_debug("permissions_request_dialog: dialog closed -> cancelling request");
        WebKitPermissionRequest* request = WEBKIT_PERMISSION_REQUEST(dialog->cpp_wrapper.request_ultra_ptr.get()->get());
        webkit_permission_request_deny(request);
    }

    std::destroy_at(&dialog->cpp_wrapper);
    G_OBJECT_CLASS(permissions_request_dialog_parent_class)->finalize(object);
}

static void 
permissions_request_dialog_class_init(PermissionsRequestDialogClass* klass)
{
    GObjectClass* object_class = G_OBJECT_CLASS(klass);
    object_class->finalize = permissions_request_dialog_finalize;
    
	gtk_widget_class_set_template_from_resource(GTK_WIDGET_CLASS(klass), GRESOURCE_PREFIX "/src/window/permissions_request_dialog.ui");
    gtk_widget_class_bind_template_callback(GTK_WIDGET_CLASS(klass), on_allow_once_button_clicked);
    gtk_widget_class_bind_template_callback(GTK_WIDGET_CLASS(klass), on_allow_always_button_clicked);
    gtk_widget_class_bind_template_callback(GTK_WIDGET_CLASS(klass), on_never_allow_button_clicked);
    gtk_widget_class_bind_template_callback(GTK_WIDGET_CLASS(klass), on_dont_allow_button_clicked);

    gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(klass), PermissionsRequestDialog, perm_label);
    gtk_widget_class_bind_template_child(GTK_WIDGET_CLASS(klass), PermissionsRequestDialog, change_label);
}

#endif
