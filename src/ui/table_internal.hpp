#pragma once

#include "app/app_controller.hpp"
#include "ui/layout_context.hpp"
#include "ui/tile_renderer.hpp"
#include "ui/ui_state.hpp"
#include "ui/ui_widgets.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace mt::ui::table_detail {

constexpr int kSelfRiver = 3;
enum class AfterFrame { None, Previous, Next };

struct HandRows {
    float w, h, gap, drawn_gap, row_gap;
    int cols;
    float height(size_t count) const {
        const int rows = std::max(1, (static_cast<int>(count) + cols - 1) / cols);
        return rows * h + (rows - 1) * row_gap;
    }
};

struct UkeireTrayMetrics {
    float tray_w, pad_x, pad_y, tw, gap, sub_h, est_h;
    int show;
};

void mark_stage_content(TableUiState& state, float top_outset = 0.0f);
void center_line(TableUiState& state, const std::string& text, float width, const ImVec4& color);
std::string meld_summary(const std::vector<Meld>& melds);

HandRows hand_rows(float room, bool drawn, bool annotated, bool compact_readonly = false);
UkeireTrayMetrics measure_ukeire_tray(float width, float pad, bool text_only, bool compact_tray, int tile_count);
void ukeire_preview(TableUiState& state, const DiscardCandidate& candidate, float width, float pad, bool text_only, bool compact_tray);
float landscape_review_width(ImVec2 total, float density);

template<class Fn>
void paint_hand(TableUiState& state, const std::vector<TileId>& tiles, const HandRows& rows, float width, float y, TileId drawn, Fn draw) {
    const bool has_drawn = is_valid_tile(drawn);
    const int n = static_cast<int>(tiles.size()) + (has_drawn ? 1 : 0);
    for (int first = 0; first < n; first += rows.cols) {
        const int end = std::min(first + rows.cols, n);
        const float extra = has_drawn && end == n && end - first > 1 ? rows.drawn_gap - rows.gap : 0.0f;
        const float span = (end - first) * rows.w + (end - first - 1) * rows.gap + extra;
        ImGui::SetCursorPos({(width - span) * 0.5f, y});
        for (int i = first; i < end; ++i) {
            const bool is_drawn = has_drawn && i == n - 1;
            if (i != first) ImGui::SameLine(0.0f, is_drawn ? rows.drawn_gap : rows.gap);
            TileVisualOptions tile;
            tile.width = rows.w;
            tile.height = rows.h;
            draw(is_drawn ? drawn : tiles[i], i, is_drawn, tile);
            mark_stage_content(state, rows.row_gap); // Include the badge and the lifted tile face.
        }
        y += rows.h + rows.row_gap;
    }
}

void river_dialog(const TableScenario& sc, const TableUiState& state, bool requested);
float situation(TableUiState& state, const TableScenario& sc, float width, float y, float pad, bool classic, bool reduced, int& river);
float puzzle_prompt(AppController& app, TableUiState& state, float w, float y, float pad, bool reduced);

void table_review_actions(AppController& app, float width, float pad, float y, AfterFrame& action);
void discard_hand(AppController& app, TableUiState& state, std::vector<TileId> tiles, float width, float height, float y, float pad,
                  bool reduced, bool desktop_buttons, AfterFrame& action);
void group_hand(AppController& app, TableUiState& state, const std::vector<TileId>& hand, float width, float y, float pad, bool swapping);
void dingque_actions(AppController& app, float width, float pad);
void swap_actions(AppController& app, TableUiState& state, const std::vector<TileId>& hand, float width, float pad);
void tenpai_picker(AppController& app, float width, float pad);
void meld_prompt(const TableScenario& sc, float width, float y, float pad);
void meld_actions(AppController& app, float width, float pad);

} // namespace mt::ui::table_detail
