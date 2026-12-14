#include "app/updater.hpp"
#include "app/updater_platform_internal.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace mt::updater_platform {

namespace detail {

bool is_safe_https_url(const std::string& url) {
    if (url.rfind("https://", 0) != 0) return false;
    for (unsigned char ch : url) {
        if (ch <= 0x20 || ch == 0x7F) return false;
    }
    return true;
}

} // namespace detail

bool can_write_directory(const std::filesystem::path& dir) {
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) return false;
    const std::filesystem::path probe = dir / ".mt_update_write_test";
    {
        std::ofstream ofs(probe, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        ofs << "ok";
        if (!ofs.good()) {
            ofs.close();
            std::filesystem::remove(probe, ec);
            return false;
        }
    }
    std::filesystem::remove(probe, ec);
    return true;
}

} // namespace mt::updater_platform
