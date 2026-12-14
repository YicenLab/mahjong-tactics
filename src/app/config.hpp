#pragma once

#include "coach/ai_coach.hpp"
#include "coach/knowledge_base.hpp"
#include "sync/sync_client.hpp"

#include <filesystem>
#include <string>

#ifndef MT_GITHUB_REPO
#define MT_GITHUB_REPO "YicenLab/mahjong-tactics"
#endif

namespace mt {

struct UpdateConfig {
    bool auto_check_on_startup = true;
    std::string github_repo = MT_GITHUB_REPO;
};

enum class StealthToneMode : uint8_t {
    Auto = 0,
    Dark = 1,
    Light = 2
};

enum class StealthTileStyle : uint8_t {
    MinimalGraphic = 0,
    PlainChinese = 1
};

struct StealthConfig {
    StealthToneMode tone_mode = StealthToneMode::Auto;
    StealthTileStyle tile_style = StealthTileStyle::MinimalGraphic;
    float active_opacity = 0.82f;
    float unfocused_opacity = 0.28f;
    bool auto_dim_on_unfocus = true;
    bool remember_window_bounds = true;
    std::string window_title = "mahjong-tactics";
    int window_x = -1;
    int window_y = -1;
    int window_w = 540;
    int window_h = 720;
};

struct PuzzleConfig {
    bool enable_custom_dir = true;
    std::filesystem::path custom_dir = "userdata/puzzles";
};

struct AppConfig {
    std::string ruleset_id = "sichuan";
    std::string theme_id = "indigo_night";
    bool confirm_before_discard = false; // Existing mouse preference, including older saved configs.
    bool confirm_before_touch_discard = true;
    bool confirm_discard_for(bool touch) const {
        return touch ? confirm_before_touch_discard : confirm_before_discard;
    }
    float ui_scale = 1.0f;

    KbConfig knowledge;
    PuzzleConfig puzzles;
    AiConfig ai;
    SyncEndpointConfig sync;
    UpdateConfig update;
    StealthConfig stealth;
    std::string userdata_dir = "userdata";

    static AppConfig make_default(const std::filesystem::path& base_dir);
    static std::filesystem::path utf8_to_path(const std::string& utf8);
    static std::string path_to_utf8(const std::filesystem::path& p);

    bool load_from_file(const std::filesystem::path& file);
    bool save_to_file(const std::filesystem::path& file) const;
};

} // namespace mt
