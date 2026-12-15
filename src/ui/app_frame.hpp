#pragma once

#include "app/app_controller.hpp"
#include "ui/layout_context.hpp"
#include "ui/lobby_view.hpp"
#include "ui/memory_dojo_view.hpp"
#include "ui/puzzle_bank_view.hpp"
#include "ui/settings_overlay.hpp"
#include "ui/table_view.hpp"
#include "ui/theme.hpp"
#include "ui/tools_views.hpp"
#include "ui/touch_scroll.hpp"
#include "ui/ui_state.hpp"

#include <imgui.h>

#include <filesystem>
#include <fstream>
#include <system_error>
#include <vector>

namespace mt::ui {

inline std::vector<std::filesystem::path> collect_kb_scan_dirs(const AppController& app) {
    std::vector<std::filesystem::path> dirs;
    const auto& kc = app.config().knowledge;
    if (!kc.personal_builtin_dir.empty()) dirs.push_back(app.resolve_path(kc.personal_builtin_dir));
    if (!kc.general_builtin_dir.empty()) dirs.push_back(app.resolve_path(kc.general_builtin_dir));
    if (kc.enable_personal_live_override && !kc.personal_live_dir.empty()) {
        dirs.push_back(app.resolve_path(kc.personal_live_dir));
    }
    const auto& pc = app.config().puzzles;
    if (pc.enable_custom_dir && !pc.custom_dir.empty()) {
        dirs.push_back(app.resolve_path(pc.custom_dir));
    }
    dirs.push_back(app.resolve_path("data/puzzles"));
    return dirs;
}

inline void handle_global_shortcuts(AppController& app) {
    auto& ui = ui_state_for(app);
    auto& ov = ui.overlays;
    sync_overlay_scene(ov, app.scene());
    // A focused list or river dialog handles its own keys, not the table behind it.
    if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;
    // Do not hijack typing inside text inputs
    if (ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ov.settings_open = false;
            ov.ruleset_picker_open = false;
            ov.pause_menu_open = false;
        }
        return;
    }

    if (mt::ui::palette().stealth_mode && ImGui::IsKeyPressed(ImGuiKey_F9)) {
        ui.window.hide_window = true;
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        if (ov.settings_open) {
            ov.settings_open = false;
        } else if (ov.ruleset_picker_open) {
            ov.ruleset_picker_open = false;
        } else if (ov.pause_menu_open) {
            ov.pause_menu_open = false;
        } else if (close_table_review(app)) {
            return;
        } else if (app.scene() != AppScene::HomeLobby) {
            ov.pause_menu_open = true;
        } else {
            ov.settings_open = true;
        }
        return;
    }

    if (ov.settings_open || ov.ruleset_picker_open || ov.pause_menu_open) return;

    if (app.scene() == AppScene::MatchTable) {
        if (app.has_revealed()) {
            if (ImGui::IsKeyPressed(ImGuiKey_Space)) app.next_puzzle();
            if (ImGui::IsKeyPressed(ImGuiKey_S) && !app.current_bookmarked) app.bookmark_current_to_mistakes();
            if (ImGui::IsKeyPressed(ImGuiKey_A)) app.request_ai_explanation();
        } else {
            if (app.is_curated_puzzle_active() && ImGui::IsKeyPressed(ImGuiKey_H)) {
                app.puzzle_focus_hint = !app.puzzle_focus_hint;
            }
            if (app.current_scenario().mode == DrillMode::Dingque) {
                if (ImGui::IsKeyPressed(ImGuiKey_1)) app.submit_dingque(Suit::Wan);
                else if (ImGui::IsKeyPressed(ImGuiKey_2)) app.submit_dingque(Suit::Tong);
                else if (ImGui::IsKeyPressed(ImGuiKey_3)) app.submit_dingque(Suit::Tiao);
            } else if (app.current_scenario().mode == DrillMode::SwapThree) {
                if (ImGui::IsKeyPressed(ImGuiKey_Enter) && app.swap_selected_indices.size() == 3) {
                    auto sorted = app.current_scenario().self_hand.to_sorted_tiles();
                    std::vector<TileId> chosen;
                    for (int si : app.swap_selected_indices) {
                        if (si >= 0 && si < static_cast<int>(sorted.size())) chosen.push_back(sorted[si]);
                    }
                    if (chosen.size() == 3) app.submit_swap_three(chosen);
                }
            } else if (app.current_scenario().mode == DrillMode::PengGangDecision) {
                const auto& acts = app.current_scenario().meld_opportunity.legal_actions;
                if (acts.size() >= 1 && ImGui::IsKeyPressed(ImGuiKey_1)) app.submit_meld_decision(acts[0]);
                else if (acts.size() >= 2 && ImGui::IsKeyPressed(ImGuiKey_2)) app.submit_meld_decision(acts[1]);
                else if (acts.size() >= 3 && ImGui::IsKeyPressed(ImGuiKey_3)) app.submit_meld_decision(acts[2]);
            } else if (app.current_scenario().mode == DrillMode::TenpaiSpeed) {
                if (ImGui::IsKeyPressed(ImGuiKey_Enter)) app.submit_tenpai_waits(app.tenpai_selected_waits);
            }
        }
    }
}

inline void initialize_host_theme_and_fonts(
    const AppController& app,
    float font_scale,
    bool os_dark,
    FontProfile profile = FontProfile::Desktop,
    float raster_density = 1.0f) {
    set_system_dark_mode(os_dark);
    apply_stealth_config(app.config().stealth);
    set_theme(app.config().theme_id);
    load_chinese_fonts(font_scale, collect_kb_scan_dirs(app), app.app_root() / "data" / "fonts", profile, raster_density);
    apply_game_theme();
}

inline void release_cpu_font_buffers(ImGuiIO& io) {
    io.Fonts->ClearInputData();
    io.Fonts->ClearTexData();
}

inline void append_crash_log(
    const std::filesystem::path& userdata_dir,
    const std::string& msg,
    const AppController* app = nullptr) {
    if (userdata_dir.empty()) return;
    std::error_code ec;
    std::filesystem::create_directories(userdata_dir, ec);
    std::ofstream ofs(userdata_dir / "crash.log", std::ios::binary | std::ios::app);
    if (!ofs.is_open()) return;
    ofs << msg << "\n";
    if (app) {
        ofs << "  scene=" << static_cast<int>(app->scene())
            << " theme=" << current_theme_id()
            << " puzzle=" << app->current_scenario().curated_puzzle_id << "\n";
    }
    ofs.flush();
}

inline void render_app_frame(AppController& app, float dpi_scale, SafeInsets insets = {}) {
    const auto& layout = LayoutContext::begin_frame(dpi_scale, insets);
    update_touch_scroll();

    handle_global_shortcuts(app);

    // Full-viewport borderless game stage
    ImGui::SetNextWindowPos(layout.safe_origin());
    ImGui::SetNextWindowSize(layout.safe_size());
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##main_canvas", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoSavedSettings);
    ImGui::PopStyleVar();

    switch (app.scene()) {
        case AppScene::HomeLobby:     render_lobby_view(app); break;
        case AppScene::MatchTable:    render_table_view(app); break;
        case AppScene::MemoryDojo:    render_memory_dojo_view(app); break;
        case AppScene::CustomBuilder: render_custom_builder_view(app); break;
        case AppScene::TableAudit:    render_table_audit_view(app); break;
        case AppScene::PuzzleBank:    render_puzzle_bank_view(app); break;
    }

    ImGui::End();

    render_pause_and_settings_overlays(app);
}

} // namespace mt::ui
