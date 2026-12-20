#pragma once

#include <algorithm>

namespace orion {

// Space the address entry's text must leave free on each side for the buttons drawn over it.
struct AddressBarInsets {
    int start;
    int end;
};

// `start_width` and `end_width` are the widths of the visible button groups beside the text
// (0 when the group has no visible child), `gap` is the spacing left between buttons and text,
// `entry_width` is the entry's allocated width. The insets are capped so the text area keeps at
// least `min_text_width` pixels, shrinking the end side first.
inline AddressBarInsets
address_bar_insets(int start_width, int end_width, int gap, int entry_width, int min_text_width)
{
    int start = start_width > 0 ? start_width + gap : 0;
    int end = end_width > 0 ? end_width + gap : 0;
    int room = std::max(0, entry_width - min_text_width);
    if (start > room) start = room;
    if (start + end > room) end = room - start;
    return {start, end};
}

} // namespace orion
