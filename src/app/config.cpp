#include "app/config.hpp"

#include <nlohmann/json.hpp>

#include <fstream>

namespace mt {

using json = nlohmann::json;

std::filesystem::path AppConfig::utf8_to_path(const std::string& utf8) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(utf8.data()), utf8.size()));
}

std::string AppConfig::path_to_utf8(const std::filesystem::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

namespace {

std::string mount_mode_to_str(KbMountMode m) {
    switch (m) {
        case KbMountMode::PersonalFirstWithBuiltin: return "personal_first_with_builtin";
        case KbMountMode::PersonalOnly:             return "personal_only";
        case KbMountMode::BuiltinOnly:              return "builtin_only";
    }
    return "personal_first_with_builtin";
}

KbMountMode mount_mode_from_str(const std::string& s) {
    if (s == "personal_only") return KbMountMode::PersonalOnly;
    if (s == "builtin_only") return KbMountMode::BuiltinOnly;
    return KbMountMode::PersonalFirstWithBuiltin;
}

} // namespace

AppConfig AppConfig::make_default(const std::filesystem::path& /*base_dir*/) {
    AppConfig cfg;
    cfg.ruleset_id = "sichuan";
    cfg.theme_id = "indigo_night";
    cfg.confirm_before_discard = false;
    cfg.ui_scale = 1.0f;

    cfg.knowledge.mount_mode = KbMountMode::PersonalFirstWithBuiltin;
    cfg.knowledge.enable_personal_live_override = true;
    cfg.knowledge.personal_live_dir = utf8_to_path("data/personal_kb");
    cfg.knowledge.personal_builtin_dir = utf8_to_path("data/personal_kb");
    cfg.knowledge.general_builtin_dir = utf8_to_path("data/builtin_kb");

    cfg.ai.base_url = "https://api.deepseek.com/v1";
    cfg.ai.model = "deepseek-chat";
    cfg.ai.temperature = 0.3;

    cfg.update.auto_check_on_startup = true;
    cfg.update.github_repo = MT_GITHUB_REPO;

    cfg.userdata_dir = "userdata";
    return cfg;
}

bool AppConfig::load_from_file(const std::filesystem::path& file) {
    std::ifstream ifs(file, std::ios::binary);
    if (!ifs.is_open()) return false;
    json j;
    try {
        ifs >> j;
    } catch (...) {
        return false;
    }

    ruleset_id = j.value("ruleset_id", ruleset_id);
    theme_id = j.value("theme_id", theme_id);
    confirm_before_discard = j.value("confirm_before_discard", confirm_before_discard);
    confirm_before_touch_discard = j.value("confirm_before_touch_discard", true);
    ui_scale = j.value("ui_scale", ui_scale);
    userdata_dir = j.value("userdata_dir", userdata_dir);

    if (j.contains("knowledge") && j["knowledge"].is_object()) {
        const auto& k = j["knowledge"];
        knowledge.mount_mode = mount_mode_from_str(k.value("mount_mode", mount_mode_to_str(knowledge.mount_mode)));
        knowledge.enable_personal_live_override = k.value("enable_personal_live_override", knowledge.enable_personal_live_override);
        if (k.contains("personal_live_dir")) knowledge.personal_live_dir = utf8_to_path(k["personal_live_dir"].get<std::string>());
        if (k.contains("personal_builtin_dir")) knowledge.personal_builtin_dir = utf8_to_path(k["personal_builtin_dir"].get<std::string>());
        if (k.contains("general_builtin_dir")) knowledge.general_builtin_dir = utf8_to_path(k["general_builtin_dir"].get<std::string>());
    }
    if (j.contains("ai") && j["ai"].is_object()) {
        const auto& a = j["ai"];
        ai.base_url = a.value("base_url", ai.base_url);
        ai.api_key = a.value("api_key", ai.api_key);
        ai.model = a.value("model", ai.model);
        ai.temperature = a.value("temperature", ai.temperature);
    }
    if (j.contains("sync") && j["sync"].is_object()) {
        const auto& s = j["sync"];
        sync.enabled = s.value("enabled", sync.enabled);
        sync.server_url = s.value("server_url", sync.server_url);
        sync.auth_token = s.value("auth_token", sync.auth_token);
        sync.user_id = s.value("user_id", sync.user_id);
    }
    if (j.contains("update") && j["update"].is_object()) {
        const auto& u = j["update"];
        update.auto_check_on_startup = u.value("auto_check_on_startup", update.auto_check_on_startup);
        update.github_repo = u.value("github_repo", update.github_repo);
        if (update.github_repo.empty()) update.github_repo = MT_GITHUB_REPO;
    }
    return true;
}

bool AppConfig::save_to_file(const std::filesystem::path& file) const {
    std::error_code ec;
    if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);

    json j;
    j["ruleset_id"] = ruleset_id;
    j["theme_id"] = theme_id;
    j["confirm_before_discard"] = confirm_before_discard;
    j["confirm_before_touch_discard"] = confirm_before_touch_discard;
    j["ui_scale"] = ui_scale;
    j["userdata_dir"] = userdata_dir;
    j["knowledge"] = json{
        {"mount_mode", mount_mode_to_str(knowledge.mount_mode)},
        {"enable_personal_live_override", knowledge.enable_personal_live_override},
        {"personal_live_dir", path_to_utf8(knowledge.personal_live_dir)},
        {"personal_builtin_dir", path_to_utf8(knowledge.personal_builtin_dir)},
        {"general_builtin_dir", path_to_utf8(knowledge.general_builtin_dir)}
    };
    j["ai"] = json{
        {"base_url", ai.base_url},
        {"api_key", ai.api_key},
        {"model", ai.model},
        {"temperature", ai.temperature}
    };
    j["sync"] = json{
        {"enabled", sync.enabled},
        {"server_url", sync.server_url},
        {"auth_token", sync.auth_token},
        {"user_id", sync.user_id}
    };
    j["update"] = json{
        {"auto_check_on_startup", update.auto_check_on_startup},
        {"github_repo", update.github_repo}
    };

    std::ofstream ofs(file, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs << j.dump(2);
    return ofs.good();
}

} // namespace mt
