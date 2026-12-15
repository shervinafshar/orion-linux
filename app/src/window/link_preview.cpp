#include "link_preview.h"

#include <gtk/gtk.h>

namespace orion::link_preview {

bool
shift_held()
{
    GdkDisplay* display = gdk_display_get_default();
    GdkSeat* seat = display ? gdk_display_get_default_seat(display) : nullptr;
    GdkDevice* keyboard = seat ? gdk_seat_get_keyboard(seat) : nullptr;
    return keyboard && (gdk_device_get_modifier_state(keyboard) & GDK_SHIFT_MASK);
}

void
show(MainWindow* win, const std::string& uri)
{
    // The same Preview Window as "Open Link in Preview Window"; it can move
    // the page into a tab of win. Its position is not tied to a link here.
    gtk_window_present(GTK_WINDOW(win));
    gtk_widget_activate_action(GTK_WIDGET(win), "win.open-uri-in-preview-window", "(sdd)", uri.c_str(), 0.0, 0.0);
}

} // namespace orion::link_preview
