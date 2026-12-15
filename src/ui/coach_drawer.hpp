#pragma once

#include "app/app_controller.hpp"

namespace mt::ui {

// Returns the body's current vertical scroll so it can be restored across presentations.
float render_coach_drawer(AppController& app, float drawer_width, float drawer_height, bool new_round,
                          TileId stage_ukeire_tile = kInvalidTile, bool desktop_split_hover = false);

} // namespace mt::ui
