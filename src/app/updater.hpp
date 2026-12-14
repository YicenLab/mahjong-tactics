#pragma once

#include "app/config.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#ifndef MT_APP_VERSION
#define MT_APP_VERSION "0.1.0"
#endif

namespace mt {

enum class UpdatePlatform : uint8_t {
    WindowsX64 = 0,
    LinuxX64,
    Unknown
};

UpdatePlatform current_update_platform();

struct SemVer {
    int major = 0;
    int minor = 0;
    int patch = 0;
    bool is_prerelease = false;
    bool valid = false;
};

SemVer parse_semver(std::string_view text);
bool is_newer_version(std::string_view current_ver, std::string_view candidate_ver);

struct ReleaseInfo {
    std::string tag_name;
    std::string version;
    std::string release_name;
    std::string release_notes;
    std::string html_url;
    std::string asset_name;
    std::string asset_download_url;
    std::string sha256_download_url;
    uint64_t asset_size = 0;
};

std::optional<ReleaseInfo> parse_github_release_json(
    const std::string& json_body,
    UpdatePlatform platform = current_update_platform(),
    std::string* err_out = nullptr);

std::optional<std::string> parse_sha256_text(const std::string& text);

bool validate_extracted_package_dir(
    const std::filesystem::path& extracted_dir,
    UpdatePlatform platform,
    std::filesystem::path& package_root_out);

inline bool validate_extracted_package_dir(
    const std::filesystem::path& extracted_dir,
    std::filesystem::path& package_root_out) {
    return validate_extracted_package_dir(extracted_dir, current_update_platform(), package_root_out);
}

bool backup_userdata_before_update(
    const std::filesystem::path& userdata_dir,
    const std::string& target_version,
    std::filesystem::path* backup_dir_out = nullptr);

enum class UpdateStatus : uint8_t {
    Idle = 0,
    Checking,
    UpToDate,
    UpdateAvailable,
    Downloading,
    Verifying,
    ReadyToRestart,
    Failed
};

struct UpdateSnapshot {
    UpdateStatus status = UpdateStatus::Idle;
    bool silent_check = false;
    bool dismissed = false;
    bool can_auto_update = false;
    std::string current_version = MT_APP_VERSION;
    std::optional<ReleaseInfo> latest_release;
    uint64_t downloaded_bytes = 0;
    uint64_t total_bytes = 0;
    std::string message;
};

class AppUpdater {
public:
    AppUpdater() = default;
    ~AppUpdater();

    AppUpdater(const AppUpdater&) = delete;
    AppUpdater& operator=(const AppUpdater&) = delete;

    void check_for_updates(
        const UpdateConfig& cfg,
        const std::filesystem::path& app_root,
        bool silent);

    void start_download_and_apply(
        const std::filesystem::path& app_root,
        const std::filesystem::path& userdata_dir);

    void cancel();
    void dismiss_banner();

    bool is_busy() const { return busy_.load(); }
    bool should_exit_for_update() const { return should_exit_for_update_.load(); }
    UpdateSnapshot snapshot() const;

private:
    void join_worker();

    mutable std::mutex mtx_;
    UpdateSnapshot state_;
    std::atomic<bool> busy_{false};
    std::atomic<bool> cancel_flag_{false};
    std::atomic<bool> should_exit_for_update_{false};
    std::thread worker_;
};

namespace updater_platform {

struct HttpTextResponse {
    int status_code = 0;
    std::string body;
    std::string error;
};

bool supports_self_update();
bool can_write_directory(const std::filesystem::path& dir);

HttpTextResponse http_get_text(
    const std::string& url,
    const std::string& user_agent,
    const std::atomic<bool>& cancel_flag);

bool http_download_file(
    const std::string& url,
    const std::string& user_agent,
    const std::filesystem::path& dest_file,
    const std::atomic<bool>& cancel_flag,
    const std::function<void(uint64_t downloaded, uint64_t total)>& on_progress,
    std::string& err_out);

std::optional<std::string> sha256_file(
    const std::filesystem::path& file_path,
    std::string& err_out);

bool extract_archive(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& dest_dir,
    std::string& err_out);

bool launch_apply_helper(
    const std::filesystem::path& app_root,
    const std::filesystem::path& package_root,
    const std::filesystem::path& staging_root,
    std::string& err_out,
    std::optional<uint64_t> wait_pid = std::nullopt,
    bool relaunch = true);

} // namespace updater_platform

} // namespace mt
