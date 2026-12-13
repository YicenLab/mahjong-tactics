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
    AiConfig ai;
    SyncEndpointConfig sync;
    UpdateConfig update;
    std::string userdata_dir = "userdata";

    static AppConfig make_default(const std::filesystem::path& base_dir);
    static std::filesystem::path utf8_to_path(const std::string& utf8);
    static std::string path_to_utf8(const std::filesystem::path& p);

    bool load_from_file(const std::filesystem::path& file);
    bool save_to_file(const std::filesystem::path& file) const;
};

} // namespace mt
