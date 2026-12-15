#pragma once

#include "app/app_controller.hpp"
#include "coach/beginner_course.hpp"

#include <imgui.h>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mt::ui {

enum class ReviewLayout : uint8_t {
    Split,
    BottomSheet,
    SideOverlay,
    FullPage
};

struct LobbyUiState {
    bool drill_drawer_open = false;
    int selected_phase = 0;
    bool force_threat = false;
};

struct CoachUiState {
    char followup_buf[256] = "";
    bool show_all_candidates = false;
};

struct ToolsUiState {
    char custom_hand_buf[128] = "123m 456m 789p 45p 78m 1p";
    char custom_river_buf[128] = "";
    int custom_void_suit = 2;
    int custom_turn = 8;
    bool custom_opp_early_void = false;
    bool custom_remove = false;
    std::string custom_error;
    int audit_filter = 0;
};

struct PuzzleBankUiState {
    PuzzleFilter selected_filter = PuzzleFilter::All;
};

struct DojoUiState {
    bool bound = false;
    std::string selected_deck_id;
    uint8_t mode = 0;
    bool card_flipped = false;
};

struct SettingsUiState {
    char live_kb_buf[512] = "";
    char custom_puzzles_buf[512] = "";
    char ai_url_buf[256] = "";
    char ai_key_buf[256] = "";
    char ai_model_buf[128] = "";
    char sync_url_buf[256] = "";
    char sync_token_buf[256] = "";
    char backup_path_buf[512] = "userdata/memory_backup.json";
    char stealth_title_buf[128] = "mahjong-tactics";
    std::string ai_test_status;
    bool ai_test_ok = false;
    std::string ruleset_picker_notice;
};

struct TableUiState {
    bool active = false;
    uint64_t round = 0;
    float desktop_fraction = 0.0f;
    bool review_closed = false;
    bool sheet_expanded = false;
    bool sheet_grabbed = false;
    bool backdrop_pressed = false;
    bool over_stage_content = false;
    bool return_to_top = false;
    bool drawer_present = false;
    bool restore_scroll = false;
    ReviewLayout last_drawer_layout = ReviewLayout::Split;
    float review_scroll = 0.0f;
    float reader_width = 0.0f;
    TileId stage_ukeire_tiles_shown_for = kInvalidTile;
    int river = -1;
};

struct OverlayUiState {
    bool pause_menu_open = false;
    bool settings_open = false;
    bool ruleset_picker_open = false;
    int settings_tab = 0;
    AppScene last_scene = AppScene::HomeLobby;
};

struct WindowRequestState {
    bool hide_window = false;
    bool compact_stealth_window = false;
};

struct StudyGuideUiState {
    std::optional<uint64_t> generation;
    std::unordered_map<std::string, std::vector<BeginnerLesson>> lessons_by_deck;
    std::unordered_map<std::string, size_t> selected_by_deck;
    std::string active_deck_id;
    BeginnerQuiz quiz;
    bool reset_quiz_scroll = false;
};

struct UiState {
    const AppController* owner = nullptr;
    ImGuiContext* context = nullptr;
    LobbyUiState lobby;
    CoachUiState coach;
    ToolsUiState tools;
    PuzzleBankUiState puzzle_bank;
    DojoUiState dojo;
    SettingsUiState settings;
    TableUiState table;
    OverlayUiState overlays;
    WindowRequestState window;
    StudyGuideUiState study_guide;
};

inline void sync_overlay_scene(OverlayUiState& overlays, AppScene scene) {
    if (overlays.last_scene != scene) {
        overlays.pause_menu_open = false;
        overlays.last_scene = scene;
    }
}

inline UiState& ui_state_for(const AppController& app) {
    static UiState s;
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (s.owner != &app || s.context != ctx) {
        s = UiState{};
        s.owner = &app;
        s.context = ctx;
    }
    return s;
}

inline std::unordered_map<ImGuiID, float>& tile_hover_anim_state() {
    static std::unordered_map<ImGuiID, float> anims;
    static ImGuiContext* anim_ctx = nullptr;
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    if (anim_ctx != ctx) {
        anims.clear();
        anim_ctx = ctx;
    }
    return anims;
}

} // namespace mt::ui
