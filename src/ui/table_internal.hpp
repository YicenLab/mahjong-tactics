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
    float row_span(size_t count, bool has_drawn) const {
        const int n = std::max(1, static_cast<int>(count));
        const int first_row = std::min(cols, n);
        const float extra = has_drawn && n <= cols && first_row > 1 ? (drawn_gap - gap) : 0.0f;
        return first_row * w + (first_row - 1) * gap + extra;
    }
};

enum class UkeireTrayMode : uint8_t { Stacked, Inline, TextOnly };

struct UkeireTrayMetrics {
    float tray_w = 0.0f, pad_x = 0.0f, pad_y = 0.0f, tw = 0.0f, gap = 0.0f, sub_h = 0.0f, est_h = 0.0f;
    float label_w = 0.0f;
    int show = 0;
    bool inline_mode = false;
    float overflow_w = 0.0f;
};

struct CompactReviewPlan {
    HandRows rows{};
    UkeireTrayMode tray_mode = UkeireTrayMode::TextOnly;
    UkeireTrayMetrics tray{};
    float badge_gap = 20.0f;
};

struct PureHandSpacing {
    float top_offset = 0.0f;
    float card_to_tray = 0.0f;
    float tray_to_hand = 0.0f;
    float hand_to_actions = 0.0f;
};

void mark_stage_content(TableUiState& state, float top_outset = 0.0f);
void center_line(TableUiState& state, const std::string& text, float width, const ImVec4& color);
std::string meld_summary(const std::vector<Meld>& melds);
std::string ukeire_tray_label(const DiscardCandidate& candidate, bool inline_mode);

HandRows hand_rows(float room, bool drawn, bool annotated, bool compact_readonly = false);
void fit_compact_rows(HandRows& rows, size_t count, float avail_h, float min_w, float density);
UkeireTrayMetrics measure_ukeire_tray(float width, float pad, UkeireTrayMode mode, bool compact_tray, int tile_count,
                                      float align_w = 0.0f, const char* label = nullptr);
UkeireTrayMode pick_ukeire_tray_mode(float width, float pad, float avail_h, bool compact_tray,
                                     const DiscardCandidate& candidate, float align_w = 0.0f);
void ukeire_preview(TableUiState& state, const DiscardCandidate& candidate, float width, float pad,
                    UkeireTrayMode mode, bool compact_tray, float align_w = 0.0f);
CompactReviewPlan solve_compact_review_layout(float width, float pad, float avail_h, size_t tile_count, bool drawn,
                                              const DiscardCandidate* preview_cand, float density);
PureHandSpacing compute_pure_hand_spacing(float avail_h, float prompt_h, float tray_h, float hand_h, float actions_h, bool revealed, float density);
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
float puzzle_prompt(AppController& app, TableUiState& state, float w, float y, float pad, bool reduced, float align_w = 0.0f);

void table_review_actions(AppController& app, float width, float pad, float y, AfterFrame& action);
void discard_hand(AppController& app, TableUiState& state, std::vector<TileId> tiles, float width, float height, float y, float pad,
                  bool reduced, bool desktop_buttons, AfterFrame& action,
                  PureHandSpacing pure_spacing = {}, float align_w = 0.0f);
void group_hand(AppController& app, TableUiState& state, const std::vector<TileId>& hand, float width, float y, float pad, bool swapping,
                bool compact_readonly = false, float avail_h = 0.0f);
void dingque_actions(AppController& app, float width, float pad);
void swap_actions(AppController& app, TableUiState& state, const std::vector<TileId>& hand, float width, float pad);
void tenpai_picker(AppController& app, float width, float pad);
void meld_prompt(const TableScenario& sc, float width, float y, float pad, bool compact = false);
void meld_actions(AppController& app, float width, float pad);

} // namespace mt::ui::table_detail
