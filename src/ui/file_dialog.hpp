#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace mt::ui {

// A narrow desktop window still has desktop folder access; screen width is not a capability.
bool supports_external_folders();
// Mobile sandboxes do not host resizable, transparent, or multi-window desktop shells.
bool supports_desktop_window_controls();

// Opens the native OS folder picker dialog.
// Returns std::nullopt if the user cancels or if no native dialog helper is available.
std::optional<std::filesystem::path> pick_folder_dialog(
    const std::string& title,
    const std::filesystem::path& initial_dir = {});

// Opens an http:// or https:// URL in the system default web browser.
bool open_url_in_browser(const std::string& url);

} // namespace mt::ui
