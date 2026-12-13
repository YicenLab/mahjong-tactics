#include "app/updater.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <limits>
#include <string>
#include <vector>

namespace mt {

using json = nlohmann::json;

namespace {

std::string to_lower_ascii(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

bool starts_with_https(std::string_view url) {
    return url.rfind("https://", 0) == 0;
}

bool parse_non_negative_int(std::string_view part, int& out) {
    if (part.empty()) return false;
    int64_t val = 0;
    for (char ch : part) {
        if (ch < '0' || ch > '9') return false;
        val = val * 10 + (ch - '0');
        if (val > std::numeric_limits<int>::max()) return false;
    }
    out = static_cast<int>(val);
    return true;
}

std::string truncate_utf8_summary(std::string_view text, size_t max_bytes) {
    // Trim leading/trailing whitespace and collapse multiple blank lines
    size_t start = 0;
    while (start < text.size() && (text[start] == ' ' || text[start] == '\t' || text[start] == '\r' || text[start] == '\n')) {
        ++start;
    }
    size_t end = text.size();
    while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' || text[end - 1] == '\r' || text[end - 1] == '\n')) {
        --end;
    }
    std::string cleaned;
    cleaned.reserve(std::min(end - start, max_bytes + 4));
    for (size_t i = start; i < end; ++i) {
        if (text[i] == '\r') continue;
        cleaned.push_back(text[i]);
    }
    if (cleaned.size() <= max_bytes) return cleaned;
    size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(cleaned[cut]) & 0xC0u) == 0x80u) {
        --cut;
    }
    cleaned.resize(cut);
    cleaned += "...";
    return cleaned;
}

std::string sanitize_version_for_path(std::string_view ver) {
    std::string out;
    out.reserve(ver.size());
    for (char ch : ver) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (std::isalnum(uch) || ch == '.' || ch == '-' || ch == '_') {
            out.push_back(ch);
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? std::string("unknown") : out;
}

bool ends_with_ci(std::string_view s, std::string_view suffix) {
    if (s.size() < suffix.size()) return false;
    return to_lower_ascii(s.substr(s.size() - suffix.size())) == to_lower_ascii(suffix);
}

bool contains_ci(std::string_view hay, std::string_view needle) {
    return to_lower_ascii(hay).find(to_lower_ascii(needle)) != std::string::npos;
}

bool has_expected_package_layout(const std::filesystem::path& dir, UpdatePlatform platform) {
    std::error_code ec;
    if (!std::filesystem::is_directory(dir, ec)) return false;
    const char* exe_name = (platform == UpdatePlatform::WindowsX64) ? "mahjong_tactics.exe" : "mahjong_tactics";
    return std::filesystem::is_regular_file(dir / exe_name, ec) &&
           std::filesystem::is_directory(dir / "data", ec);
}

std::string archive_filename_for(const ReleaseInfo& rel) {
    if (ends_with_ci(rel.asset_name, ".tar.gz")) return "package.tar.gz";
    if (ends_with_ci(rel.asset_name, ".tgz")) return "package.tgz";
    return "package.zip";
}

} // namespace

UpdatePlatform current_update_platform() {
#if defined(_WIN32)
    return UpdatePlatform::WindowsX64;
#elif defined(__linux__)
    return UpdatePlatform::LinuxX64;
#else
    return UpdatePlatform::Unknown;
#endif
}

SemVer parse_semver(std::string_view text) {
    SemVer out;
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r' || text.back() == '\n')) {
        text.remove_suffix(1);
    }
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) {
        text.remove_prefix(1);
    }
    if (const auto plus_pos = text.find('+'); plus_pos != std::string_view::npos) {
        text = text.substr(0, plus_pos);
    }
    if (const auto dash_pos = text.find('-'); dash_pos != std::string_view::npos) {
        if (dash_pos + 1 < text.size()) out.is_prerelease = true;
        text = text.substr(0, dash_pos);
    }
    if (text.empty()) return out;

    const auto dot1 = text.find('.');
    if (dot1 == std::string_view::npos) return out;
    const auto dot2 = text.find('.', dot1 + 1);

    std::string_view p0 = text.substr(0, dot1);
    std::string_view p1 = (dot2 == std::string_view::npos) ? text.substr(dot1 + 1)
                                                           : text.substr(dot1 + 1, dot2 - dot1 - 1);
    std::string_view p2 = (dot2 == std::string_view::npos) ? std::string_view("0")
                                                           : text.substr(dot2 + 1);
    if (p2.find('.') != std::string_view::npos) return out;

    if (!parse_non_negative_int(p0, out.major) ||
        !parse_non_negative_int(p1, out.minor) ||
        !parse_non_negative_int(p2, out.patch)) {
        return SemVer{};
    }
    out.valid = true;
    return out;
}

bool is_newer_version(std::string_view current_ver, std::string_view candidate_ver) {
    const SemVer cur = parse_semver(current_ver);
    const SemVer cand = parse_semver(candidate_ver);
    if (!cur.valid || !cand.valid) return false;
    if (cand.major != cur.major) return cand.major > cur.major;
    if (cand.minor != cur.minor) return cand.minor > cur.minor;
    if (cand.patch != cur.patch) return cand.patch > cur.patch;
    // Stable release beats prerelease on the same core version
    return cur.is_prerelease && !cand.is_prerelease;
}

std::optional<ReleaseInfo> parse_github_release_json(
    const std::string& json_body,
    UpdatePlatform platform,
    std::string* err_out) {
    json j;
    try {
        j = json::parse(json_body);
    } catch (const std::exception& ex) {
        if (err_out) *err_out = std::string("Release JSON 解析失败: ") + ex.what();
        return std::nullopt;
    }

    if (!j.is_object()) {
        if (err_out) *err_out = "Release 数据格式无效";
        return std::nullopt;
    }
    if (j.value("draft", false)) {
        if (err_out) *err_out = "跳过草稿版本";
        return std::nullopt;
    }

    ReleaseInfo info;
    info.tag_name = j.value("tag_name", std::string{});
    const SemVer parsed = parse_semver(info.tag_name);
    if (!parsed.valid) {
        if (err_out) *err_out = "Release tag 版本格式无效: " + info.tag_name;
        return std::nullopt;
    }
    info.version = std::to_string(parsed.major) + "." + std::to_string(parsed.minor) + "." + std::to_string(parsed.patch);
    info.release_name = j.value("name", info.tag_name);
    if (info.release_name.empty()) info.release_name = info.tag_name;
    info.release_notes = truncate_utf8_summary(j.value("body", std::string{}), 400);
    info.html_url = j.value("html_url", std::string{});
    if (!info.html_url.empty() && !starts_with_https(info.html_url)) {
        info.html_url.clear();
    }

    struct AssetItem {
        std::string name;
        std::string url;
        uint64_t size = 0;
    };
    std::vector<AssetItem> assets;
    if (j.contains("assets") && j["assets"].is_array()) {
        for (const auto& a : j["assets"]) {
            if (!a.is_object()) continue;
            AssetItem item;
            item.name = a.value("name", std::string{});
            item.url = a.value("browser_download_url", std::string{});
            item.size = a.value("size", uint64_t{0});
            if (!item.name.empty() && starts_with_https(item.url)) {
                assets.push_back(std::move(item));
            }
        }
    }

    auto pick_asset = [&](auto&& predicate) -> const AssetItem* {
        for (const auto& a : assets) {
            if (predicate(a)) return &a;
        }
        return nullptr;
    };

    const AssetItem* chosen = nullptr;
    if (platform == UpdatePlatform::WindowsX64) {
        chosen = pick_asset([](const AssetItem& a) {
            return to_lower_ascii(a.name) == "mahjong-tactics-windows-x64.zip";
        });
        if (!chosen) {
            chosen = pick_asset([](const AssetItem& a) {
                return ends_with_ci(a.name, ".zip") && contains_ci(a.name, "windows") &&
                       (contains_ci(a.name, "x64") || contains_ci(a.name, "win64") || contains_ci(a.name, "amd64"));
            });
        }
    } else if (platform == UpdatePlatform::LinuxX64) {
        chosen = pick_asset([](const AssetItem& a) {
            return to_lower_ascii(a.name) == "mahjong-tactics-linux-x64.tar.gz";
        });
        if (!chosen) {
            chosen = pick_asset([](const AssetItem& a) {
                const bool is_tgz = ends_with_ci(a.name, ".tar.gz") || ends_with_ci(a.name, ".tgz");
                const bool is_linux = contains_ci(a.name, "linux") || contains_ci(a.name, "ubuntu") || contains_ci(a.name, "debian");
                const bool is_x64 = contains_ci(a.name, "x64") || contains_ci(a.name, "x86_64") || contains_ci(a.name, "amd64");
                return is_tgz && is_linux && is_x64;
            });
        }
    }

    if (chosen) {
        info.asset_name = chosen->name;
        info.asset_download_url = chosen->url;
        info.asset_size = chosen->size;
        const std::string expected_sha_name = to_lower_ascii(chosen->name + ".sha256");
        const AssetItem* sha_asset = pick_asset([&](const AssetItem& a) {
            return to_lower_ascii(a.name) == expected_sha_name;
        });
        if (!sha_asset) {
            const char* plat_kw = (platform == UpdatePlatform::WindowsX64) ? "windows" : "linux";
            sha_asset = pick_asset([&](const AssetItem& a) {
                return ends_with_ci(a.name, ".sha256") && contains_ci(a.name, plat_kw);
            });
        }
        if (sha_asset) {
            info.sha256_download_url = sha_asset->url;
        }
    }

    return info;
}

std::optional<std::string> parse_sha256_text(const std::string& text) {
    std::string hex;
    hex.reserve(64);
    for (char ch : text) {
        const unsigned char uch = static_cast<unsigned char>(ch);
        if (std::isxdigit(uch)) {
            hex.push_back(static_cast<char>(std::tolower(uch)));
            if (hex.size() == 64) {
                return hex;
            }
        } else if (!hex.empty()) {
            // Stop if partial token was broken by non-hex characters
            hex.clear();
        }
    }
    return std::nullopt;
}

bool validate_extracted_package_dir(
    const std::filesystem::path& extracted_dir,
    UpdatePlatform platform,
    std::filesystem::path& package_root_out) {
    if (platform == UpdatePlatform::Unknown) return false;
    if (has_expected_package_layout(extracted_dir, platform)) {
        package_root_out = extracted_dir;
        return true;
    }

    std::error_code ec;
    std::vector<std::filesystem::path> child_dirs;
    for (const auto& entry : std::filesystem::directory_iterator(extracted_dir, ec)) {
        if (ec) return false;
        if (entry.is_directory(ec)) {
            child_dirs.push_back(entry.path());
        }
    }
    if (child_dirs.size() == 1 && has_expected_package_layout(child_dirs.front(), platform)) {
        package_root_out = child_dirs.front();
        return true;
    }
    return false;
}

bool backup_userdata_before_update(
    const std::filesystem::path& userdata_dir,
    const std::string& target_version,
    std::filesystem::path* backup_dir_out) {
    std::error_code ec;
    const std::string folder_name = "backup_before_" + sanitize_version_for_path(target_version);
    const std::filesystem::path backup_dir = userdata_dir / folder_name;
    if (backup_dir_out) *backup_dir_out = backup_dir;

    if (!std::filesystem::exists(userdata_dir, ec)) {
        return true;
    }

    std::filesystem::create_directories(backup_dir, ec);
    if (ec) return false;

    static constexpr const char* kFiles[] = {
        "config.json",
        "memory_store.json",
        "puzzle_progress.json"
    };
    for (const char* name : kFiles) {
        const std::filesystem::path src = userdata_dir / name;
        if (std::filesystem::is_regular_file(src, ec)) {
            std::filesystem::copy_file(src, backup_dir / name, std::filesystem::copy_options::overwrite_existing, ec);
            if (ec) return false;
        }
    }
    return true;
}

AppUpdater::~AppUpdater() {
    cancel();
}

void AppUpdater::join_worker() {
    if (worker_.joinable()) {
        worker_.join();
    }
}

void AppUpdater::cancel() {
    cancel_flag_.store(true);
    join_worker();
    busy_.store(false);
    cancel_flag_.store(false);
}

void AppUpdater::dismiss_banner() {
    std::lock_guard<std::mutex> lk(mtx_);
    state_.dismissed = true;
}

UpdateSnapshot AppUpdater::snapshot() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return state_;
}

void AppUpdater::check_for_updates(
    const UpdateConfig& cfg,
    const std::filesystem::path& app_root,
    bool silent) {
    if (busy_.load()) return;
    join_worker();
    cancel_flag_.store(false);
    should_exit_for_update_.store(false);

    const std::string repo = cfg.github_repo.empty() ? std::string(MT_GITHUB_REPO) : cfg.github_repo;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        state_.status = UpdateStatus::Checking;
        state_.silent_check = silent;
        state_.dismissed = false;
        state_.can_auto_update = false;
        state_.current_version = MT_APP_VERSION;
        state_.latest_release.reset();
        state_.downloaded_bytes = 0;
        state_.total_bytes = 0;
        state_.message = "正在检查 GitHub 最新版本...";
    }

    busy_.store(true);
    worker_ = std::thread([this, repo, app_root, silent]() {
        auto finish = [&](UpdateStatus status, std::string msg, std::optional<ReleaseInfo> rel = std::nullopt, bool can_auto = false) {
            std::lock_guard<std::mutex> lk(mtx_);
            state_.status = status;
            state_.silent_check = silent;
            state_.latest_release = std::move(rel);
            state_.can_auto_update = can_auto;
            state_.message = std::move(msg);
            busy_.store(false);
        };

        const std::string url = "https://api.github.com/repos/" + repo + "/releases/latest";
        const std::string ua = std::string("MahjongTactics/") + MT_APP_VERSION;
        const auto resp = updater_platform::http_get_text(url, ua, cancel_flag_);
        if (cancel_flag_.load()) {
            finish(UpdateStatus::Idle, "已取消检查更新");
            return;
        }
        if (resp.status_code == 404) {
            finish(UpdateStatus::UpToDate, std::string("当前已是最新版本 v") + MT_APP_VERSION);
            return;
        }
        if (!resp.error.empty() || resp.status_code < 200 || resp.status_code >= 300) {
            std::string err = resp.error.empty()
                ? ("检查更新失败（HTTP " + std::to_string(resp.status_code) + "）")
                : resp.error;
            finish(UpdateStatus::Failed, std::move(err));
            return;
        }

        std::string parse_err;
        auto rel = parse_github_release_json(resp.body, current_update_platform(), &parse_err);
        if (!rel.has_value()) {
            finish(UpdateStatus::Failed, parse_err.empty() ? "无法解析版本信息" : parse_err);
            return;
        }

        if (!is_newer_version(MT_APP_VERSION, rel->tag_name)) {
            finish(UpdateStatus::UpToDate, std::string("当前已是最新版本 v") + MT_APP_VERSION, std::move(rel));
            return;
        }

        const bool has_asset = !rel->asset_download_url.empty();
        const bool writable = has_asset && updater_platform::supports_self_update() &&
                              updater_platform::can_write_directory(app_root);
        std::string msg = "发现新版本 " + rel->tag_name + "（当前 v" + MT_APP_VERSION + "）";
        if (!has_asset) {
            msg += " · 暂未找到当前平台安装包，请前往发布页查看";
        } else if (!writable) {
            msg += " · 应用目录只读，请前往发布页手动更新";
        }
        finish(UpdateStatus::UpdateAvailable, std::move(msg), std::move(rel), writable);
    });
}

void AppUpdater::start_download_and_apply(
    const std::filesystem::path& app_root,
    const std::filesystem::path& userdata_dir) {
    if (busy_.load()) return;

    ReleaseInfo rel;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        if (state_.status != UpdateStatus::UpdateAvailable || !state_.latest_release.has_value() || !state_.can_auto_update) {
            return;
        }
        rel = *state_.latest_release;
        state_.status = UpdateStatus::Downloading;
        state_.silent_check = false;
        state_.downloaded_bytes = 0;
        state_.total_bytes = rel.asset_size;
        state_.message = "正在下载 " + rel.asset_name + "...";
    }

    join_worker();
    cancel_flag_.store(false);
    should_exit_for_update_.store(false);
    busy_.store(true);

    worker_ = std::thread([this, rel = std::move(rel), app_root, userdata_dir]() {
        auto fail = [&](std::string msg) {
            std::lock_guard<std::mutex> lk(mtx_);
            state_.status = UpdateStatus::Failed;
            state_.message = std::move(msg);
            busy_.store(false);
        };

        std::error_code ec;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        const std::filesystem::path staging_root =
            std::filesystem::temp_directory_path(ec) /
            ("mt_update_" + sanitize_version_for_path(rel.version) + "_" + std::to_string(stamp));
        const std::filesystem::path extract_dir = staging_root / "extracted";
        std::filesystem::create_directories(extract_dir, ec);
        if (ec) {
            fail("无法创建临时更新目录");
            return;
        }

        const std::filesystem::path archive_path = staging_root / archive_filename_for(rel);
        const std::string ua = std::string("MahjongTactics/") + MT_APP_VERSION;
        std::string err;
        const bool dl_ok = updater_platform::http_download_file(
            rel.asset_download_url,
            ua,
            archive_path,
            cancel_flag_,
            [this](uint64_t done, uint64_t total) {
                std::lock_guard<std::mutex> lk(mtx_);
                state_.downloaded_bytes = done;
                if (total > 0) state_.total_bytes = total;
            },
            err);

        if (cancel_flag_.load()) {
            std::filesystem::remove_all(staging_root, ec);
            std::lock_guard<std::mutex> lk(mtx_);
            state_.status = UpdateStatus::UpdateAvailable;
            state_.downloaded_bytes = 0;
            state_.message = "已取消下载";
            busy_.store(false);
            return;
        }
        if (!dl_ok) {
            std::filesystem::remove_all(staging_root, ec);
            fail(err.empty() ? "下载安装包失败" : err);
            return;
        }

        {
            std::lock_guard<std::mutex> lk(mtx_);
            state_.status = UpdateStatus::Verifying;
            state_.message = "正在校验安装包并备份个人数据...";
        }

        if (!rel.sha256_download_url.empty()) {
            const auto sha_resp = updater_platform::http_get_text(rel.sha256_download_url, ua, cancel_flag_);
            if (sha_resp.status_code < 200 || sha_resp.status_code >= 300 || !sha_resp.error.empty()) {
                std::filesystem::remove_all(staging_root, ec);
                fail(sha_resp.error.empty() ? "下载 SHA-256 校验文件失败" : sha_resp.error);
                return;
            }
            const auto expected_sha = parse_sha256_text(sha_resp.body);
            const auto actual_sha = updater_platform::sha256_file(archive_path, err);
            if (!expected_sha.has_value() || !actual_sha.has_value() || *expected_sha != *actual_sha) {
                std::filesystem::remove_all(staging_root, ec);
                fail(err.empty() ? "安装包 SHA-256 校验未通过，已终止更新" : err);
                return;
            }
        }

        if (!updater_platform::extract_archive(archive_path, extract_dir, err)) {
            std::filesystem::remove_all(staging_root, ec);
            fail(err.empty() ? "解压安装包失败" : err);
            return;
        }

        std::filesystem::path package_root;
        if (!validate_extracted_package_dir(extract_dir, current_update_platform(), package_root)) {
            std::filesystem::remove_all(staging_root, ec);
            fail("安装包结构校验失败，已取消覆盖");
            return;
        }

        if (!backup_userdata_before_update(userdata_dir, rel.version)) {
            std::filesystem::remove_all(staging_root, ec);
            fail("备份本地用户数据失败，已终止更新");
            return;
        }

        if (!updater_platform::launch_apply_helper(app_root, package_root, staging_root, err)) {
            std::filesystem::remove_all(staging_root, ec);
            fail(err.empty() ? "启动更新脚本失败" : err);
            return;
        }

        {
            std::lock_guard<std::mutex> lk(mtx_);
            state_.status = UpdateStatus::ReadyToRestart;
            state_.message = "准备完成，正在自动重启应用...";
        }
        should_exit_for_update_.store(true);
        busy_.store(false);
    });
}

} // namespace mt
