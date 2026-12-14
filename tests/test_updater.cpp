#include "test_framework.hpp"

#include "app/config.hpp"
#include "app/updater.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

using namespace mt;

namespace {

struct TempDir {
    std::filesystem::path path;
    explicit TempDir(const std::string& prefix) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / (prefix + "_" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

void write_text_file(const std::filesystem::path& p, const std::string& content) {
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    MT_ASSERT(ofs.is_open());
    ofs << content;
}

std::string read_text_file(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    MT_ASSERT(ifs.is_open());
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

} // namespace

MT_TEST(updater_semver_parse_and_compare) {
    const SemVer v1 = parse_semver("v0.2.1");
    MT_ASSERT(v1.valid);
    MT_ASSERT_EQ(v1.major, 0);
    MT_ASSERT_EQ(v1.minor, 2);
    MT_ASSERT_EQ(v1.patch, 1);
    MT_ASSERT(!v1.is_prerelease);

    const SemVer v2 = parse_semver("1.10.0-rc1+build42");
    MT_ASSERT(v2.valid);
    MT_ASSERT_EQ(v2.major, 1);
    MT_ASSERT_EQ(v2.minor, 10);
    MT_ASSERT_EQ(v2.patch, 0);
    MT_ASSERT(v2.is_prerelease);

    MT_ASSERT(!parse_semver("").valid);
    MT_ASSERT(!parse_semver("invalid").valid);
    MT_ASSERT(!parse_semver("1.2.3.4").valid);

    MT_ASSERT(is_newer_version("0.1.0", "v0.2.0"));
    MT_ASSERT(is_newer_version("0.2.0", "v0.10.0"));
    MT_ASSERT(is_newer_version("0.2.0-beta.1", "v0.2.0"));
    MT_ASSERT(!is_newer_version("0.2.0", "v0.2.0"));
    MT_ASSERT(!is_newer_version("0.2.0", "v0.2.0-beta.1"));
    MT_ASSERT(!is_newer_version("0.3.0", "v0.2.9"));
    MT_ASSERT(!is_newer_version("0.1.0", "not-a-version"));
}

MT_TEST(updater_parse_github_release_windows_and_linux) {
    const std::string body = R"({
        "tag_name": "v0.2.0",
        "name": "Mahjong Tactics v0.2.0",
        "draft": false,
        "html_url": "https://github.com/YicenLab/mahjong-tactics/releases/tag/v0.2.0",
        "body": "新增跨平台更新检查\r\n优化川麻拆搭提示",
        "assets": [
            {
                "name": "mahjong-tactics-windows-x64.zip",
                "size": 12345678,
                "browser_download_url": "https://github.com/YicenLab/mahjong-tactics/releases/download/v0.2.0/mahjong-tactics-windows-x64.zip"
            },
            {
                "name": "mahjong-tactics-windows-x64.zip.sha256",
                "size": 98,
                "browser_download_url": "https://github.com/YicenLab/mahjong-tactics/releases/download/v0.2.0/mahjong-tactics-windows-x64.zip.sha256"
            },
            {
                "name": "mahjong-tactics-linux-x64.tar.gz",
                "size": 11223344,
                "browser_download_url": "https://github.com/YicenLab/mahjong-tactics/releases/download/v0.2.0/mahjong-tactics-linux-x64.tar.gz"
            },
            {
                "name": "mahjong-tactics-linux-x64.tar.gz.sha256",
                "size": 101,
                "browser_download_url": "https://github.com/YicenLab/mahjong-tactics/releases/download/v0.2.0/mahjong-tactics-linux-x64.tar.gz.sha256"
            }
        ]
    })";

    std::string err;
    const auto win = parse_github_release_json(body, UpdatePlatform::WindowsX64, &err);
    MT_ASSERT(win.has_value());
    MT_ASSERT_EQ(win->tag_name, std::string("v0.2.0"));
    MT_ASSERT_EQ(win->version, std::string("0.2.0"));
    MT_ASSERT_EQ(win->asset_name, std::string("mahjong-tactics-windows-x64.zip"));
    MT_ASSERT_EQ(win->asset_size, uint64_t{12345678});
    MT_ASSERT(!win->asset_download_url.empty());
    MT_ASSERT(!win->sha256_download_url.empty());

    const auto lin = parse_github_release_json(body, UpdatePlatform::LinuxX64, &err);
    MT_ASSERT(lin.has_value());
    MT_ASSERT_EQ(lin->asset_name, std::string("mahjong-tactics-linux-x64.tar.gz"));
    MT_ASSERT_EQ(lin->asset_size, uint64_t{11223344});
    MT_ASSERT(!lin->asset_download_url.empty());
    MT_ASSERT(!lin->sha256_download_url.empty());

    // Fallback asset naming and rejection of insecure URLs
    const std::string fallback_body = R"({
        "tag_name": "v0.3.0",
        "html_url": "https://github.com/YicenLab/mahjong-tactics/releases/tag/v0.3.0",
        "assets": [
            {
                "name": "Mahjong-Windows-Win64-Portable.zip",
                "size": 1000,
                "browser_download_url": "https://example.com/Mahjong-Windows-Win64-Portable.zip"
            },
            {
                "name": "mahjong-ubuntu-amd64.tar.gz",
                "size": 2000,
                "browser_download_url": "http://insecure.example.com/mahjong-ubuntu-amd64.tar.gz"
            }
        ]
    })";
    const auto fb_win = parse_github_release_json(fallback_body, UpdatePlatform::WindowsX64, &err);
    MT_ASSERT(fb_win.has_value());
    MT_ASSERT_EQ(fb_win->asset_name, std::string("Mahjong-Windows-Win64-Portable.zip"));
    const auto fb_lin = parse_github_release_json(fallback_body, UpdatePlatform::LinuxX64, &err);
    MT_ASSERT(fb_lin.has_value());
    MT_ASSERT(fb_lin->asset_download_url.empty()); // HTTP rejected

    // Draft and malformed JSON rejected
    MT_ASSERT(!parse_github_release_json(R"({"tag_name":"v0.9.0","draft":true})", UpdatePlatform::WindowsX64).has_value());
    MT_ASSERT(!parse_github_release_json("{bad json", UpdatePlatform::WindowsX64).has_value());
}

MT_TEST(updater_parse_sha256_text) {
    const auto parsed = parse_sha256_text("ABCDEF0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789  mahjong-tactics-windows-x64.zip\n");
    MT_ASSERT(parsed.has_value());
    MT_ASSERT_EQ(*parsed, std::string("abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789"));
    MT_ASSERT(!parse_sha256_text("too_short_1234").has_value());
}

MT_TEST(updater_validate_package_layout_both_platforms) {
    TempDir tmp("mt_pkg_layout");

    // Direct root Windows layout
    const auto win_root = tmp.path / "win_direct";
    write_text_file(win_root / "mahjong_tactics.exe", "exe");
    std::filesystem::create_directories(win_root / "data");
    std::filesystem::path resolved;
    MT_ASSERT(validate_extracted_package_dir(win_root, UpdatePlatform::WindowsX64, resolved));
    MT_ASSERT_EQ(resolved, win_root);
    MT_ASSERT(!validate_extracted_package_dir(win_root, UpdatePlatform::LinuxX64, resolved));

    // Single nested Linux layout
    const auto lin_outer = tmp.path / "lin_nested";
    const auto lin_inner = lin_outer / "mahjong-tactics-linux-x64";
    write_text_file(lin_inner / "mahjong_tactics", "elf");
    std::filesystem::create_directories(lin_inner / "data");
    MT_ASSERT(validate_extracted_package_dir(lin_outer, UpdatePlatform::LinuxX64, resolved));
    MT_ASSERT_EQ(resolved, lin_inner);

    // Invalid layout missing data/
    const auto bad_dir = tmp.path / "bad_pkg";
    write_text_file(bad_dir / "mahjong_tactics.exe", "exe");
    MT_ASSERT(!validate_extracted_package_dir(bad_dir, UpdatePlatform::WindowsX64, resolved));
}

MT_TEST(updater_backup_userdata_preserves_originals) {
    TempDir tmp("mt_ud_backup");
    const auto ud = tmp.path / "userdata";
    write_text_file(ud / "config.json", "{\"theme_id\":\"indigo_night\"}");
    write_text_file(ud / "memory_store.json", "{\"cards\":[1,2]}");
    write_text_file(ud / "puzzle_progress.json", "{\"passed\":42}");

    std::filesystem::path backup_dir;
    MT_ASSERT(backup_userdata_before_update(ud, "0.2.0", &backup_dir));
    MT_ASSERT(std::filesystem::is_directory(backup_dir));
    MT_ASSERT_EQ(read_text_file(backup_dir / "config.json"), std::string("{\"theme_id\":\"indigo_night\"}"));
    MT_ASSERT_EQ(read_text_file(backup_dir / "memory_store.json"), std::string("{\"cards\":[1,2]}"));
    MT_ASSERT_EQ(read_text_file(backup_dir / "puzzle_progress.json"), std::string("{\"passed\":42}"));
    MT_ASSERT_EQ(read_text_file(ud / "config.json"), std::string("{\"theme_id\":\"indigo_night\"}"));
}

MT_TEST(updater_config_roundtrip_and_legacy_default) {
    TempDir tmp("mt_cfg_update");
    const auto cfg_path = tmp.path / "config.json";

    // Legacy config without "update" field keeps defaults
    write_text_file(cfg_path, "{\"ruleset_id\":\"general\"}");
    AppConfig loaded = AppConfig::make_default(tmp.path);
    MT_ASSERT(loaded.load_from_file(cfg_path));
    MT_ASSERT(loaded.update.auto_check_on_startup);
    MT_ASSERT_EQ(loaded.update.github_repo, std::string("YicenLab/mahjong-tactics"));

    // Save modified update config and reload
    loaded.update.auto_check_on_startup = false;
    loaded.update.github_repo = "CustomOrg/custom-repo";
    MT_ASSERT(loaded.save_to_file(cfg_path));

    AppConfig reloaded = AppConfig::make_default(tmp.path);
    MT_ASSERT(reloaded.load_from_file(cfg_path));
    MT_ASSERT(!reloaded.update.auto_check_on_startup);
    MT_ASSERT_EQ(reloaded.update.github_repo, std::string("CustomOrg/custom-repo"));
}

MT_TEST(updater_apply_helper_replaces_binary_and_data_preserving_userdata) {
    if (!updater_platform::supports_self_update()) return;

    TempDir tmp("mt_apply_helper");
    const auto app_root = tmp.path / "app";
    const auto staging_root = tmp.path / "staging";
    const auto package_root = staging_root / "extracted" / "mahjong-tactics";
    const std::string exe_name =
        (current_update_platform() == UpdatePlatform::WindowsX64) ? "mahjong_tactics.exe" : "mahjong_tactics";

    write_text_file(app_root / exe_name, "old-binary-v0.1.1");
    write_text_file(app_root / "data" / "old.txt", "stale");
    write_text_file(app_root / "userdata" / "config.json", "{\"theme_id\":\"stealth\"}");
    write_text_file(app_root / "userdata" / "personal_kb" / "note.md", "# my notes");

    write_text_file(package_root / exe_name, "new-binary-v0.1.2");
    write_text_file(package_root / "data" / "new.txt", "fresh");
    write_text_file(package_root / "licenses" / "test.txt", "MIT");
    std::filesystem::create_directories(package_root / "userdata" / "personal_kb");

    std::string err;
    MT_ASSERT(updater_platform::launch_apply_helper(app_root, package_root, staging_root, err, uint64_t{0}, false));

    bool staging_cleaned = false;
    std::error_code ec;
    for (int i = 0; i < 300; ++i) {
        if (!std::filesystem::exists(staging_root, ec)) {
            staging_cleaned = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    MT_ASSERT(staging_cleaned);
    MT_ASSERT(!std::filesystem::exists(app_root / "userdata" / "update_error.log", ec));
    MT_ASSERT_EQ(read_text_file(app_root / exe_name), std::string("new-binary-v0.1.2"));
    MT_ASSERT(!std::filesystem::exists(app_root / "data" / "old.txt", ec));
    MT_ASSERT_EQ(read_text_file(app_root / "data" / "new.txt"), std::string("fresh"));
    MT_ASSERT_EQ(read_text_file(app_root / "licenses" / "test.txt"), std::string("MIT"));
    MT_ASSERT_EQ(read_text_file(app_root / "userdata" / "config.json"), std::string("{\"theme_id\":\"stealth\"}"));
    MT_ASSERT_EQ(read_text_file(app_root / "userdata" / "personal_kb" / "note.md"), std::string("# my notes"));
}
