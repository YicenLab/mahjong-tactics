#pragma once

namespace mt::ui {

// Call after NewFrame and before drawing any scene. Mouse wheels and scrollbar drags stay native.
void update_touch_scroll();

} // namespace mt::ui
