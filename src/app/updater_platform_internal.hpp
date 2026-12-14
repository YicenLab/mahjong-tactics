#pragma once

#include <string>

namespace mt::updater_platform::detail {

bool is_safe_https_url(const std::string& url);

} // namespace mt::updater_platform::detail
