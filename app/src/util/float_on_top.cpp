#include "float_on_top.h"

#include <glib/gi18n.h>

namespace orion {

NetWmStateData
net_wm_state_message(unsigned long state_atom, bool enable)
{
    return NetWmStateData{{
        enable ? NET_WM_STATE_ADD : NET_WM_STATE_REMOVE,
        static_cast<long>(state_atom),
        0,
        1,
        0,
    }};
}

const char*
float_on_top_unsupported_heading()
{
    return _("Float on Top Is Not Available");
}

const char*
float_on_top_unsupported_body()
{
    return _("This desktop does not let applications keep their own windows on top. "
             "Use the window manager's own “Always on Top” option instead: right-click the window "
             "title bar or press Alt+Space and choose “Always on Top”.");
}

} // namespace orion
