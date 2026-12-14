#include "ui/file_dialog.hpp"

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>
#else
#include <cstdio>
#include <cstdlib>
#endif

namespace mt::ui {

#if defined(__ANDROID__) || defined(__EMSCRIPTEN__) || (defined(__APPLE__) && TARGET_OS_IPHONE)

#if defined(__APPLE__) && TARGET_OS_IPHONE
bool ios_open_url_in_browser(const std::string& url);
#endif

bool supports_external_folders() { return false; }
bool supports_desktop_window_controls() { return false; }
std::optional<std::filesystem::path> pick_folder_dialog(const std::string&, const std::filesystem::path&) {
    return std::nullopt;
}
bool open_url_in_browser(const std::string& url) {
#if defined(__APPLE__) && TARGET_OS_IPHONE
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) return false;
    return ios_open_url_in_browser(url);
#else
    (void)url;
    return false;
#endif
}

#else

bool supports_external_folders() { return true; }
bool supports_desktop_window_controls() { return true; }

#ifdef _WIN32

namespace {

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int len = ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

} // namespace

std::optional<std::filesystem::path> pick_folder_dialog(
    const std::string& title,
    const std::filesystem::path& initial_dir) {
    HRESULT hr_init = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    bool should_uninit = SUCCEEDED(hr_init);
    if (FAILED(hr_init) && hr_init != RPC_E_CHANGED_MODE) {
        return std::nullopt;
    }

    std::optional<std::filesystem::path> result;
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = ::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&dlg));
    if (SUCCEEDED(hr) && dlg) {
        DWORD opts = 0;
        if (SUCCEEDED(dlg->GetOptions(&opts))) {
            dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
        }

        std::wstring wtitle = utf8_to_wide(title);
        if (!wtitle.empty()) {
            dlg->SetTitle(wtitle.c_str());
        }

        std::error_code ec;
        if (!initial_dir.empty() && std::filesystem::exists(initial_dir, ec)) {
            auto abs_dir = std::filesystem::absolute(initial_dir, ec);
            if (!ec) {
                IShellItem* init_item = nullptr;
                if (SUCCEEDED(::SHCreateItemFromParsingName(abs_dir.c_str(), nullptr, IID_PPV_ARGS(&init_item))) &&
                    init_item) {
                    dlg->SetFolder(init_item);
                    init_item->Release();
                }
            }
        }

        HWND owner = ::GetActiveWindow();
        if (SUCCEEDED(dlg->Show(owner))) {
            IShellItem* item = nullptr;
            if (SUCCEEDED(dlg->GetResult(&item)) && item) {
                PWSTR psz = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &psz)) && psz) {
                    result = std::filesystem::path(psz);
                    ::CoTaskMemFree(psz);
                }
                item->Release();
            }
        }
        dlg->Release();
    }

    if (should_uninit) {
        ::CoUninitialize();
    }
    return result;
}

bool open_url_in_browser(const std::string& url) {
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) return false;
    std::wstring wurl = utf8_to_wide(url);
    if (wurl.empty()) return false;
    HINSTANCE res = ::ShellExecuteW(nullptr, L"open", wurl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(res) > 32;
}

#else

std::optional<std::filesystem::path> pick_folder_dialog(
    const std::string& title,
    const std::filesystem::path& /*initial_dir*/) {
    // Portable fallback for macOS (osascript) and Linux (zenity)
    std::string cmd;
#if defined(__APPLE__)
    cmd = "osascript -e 'POSIX path of (choose folder with prompt \"" + title + "\")' 2>/dev/null";
#else
    cmd = "zenity --file-selection --directory --title=\"" + title + "\" 2>/dev/null";
#endif
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return std::nullopt;
    char buf[1024];
    std::string out;
    while (fgets(buf, sizeof(buf), pipe)) out += buf;
    int rc = pclose(pipe);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    if (rc != 0 || out.empty()) return std::nullopt;
    return std::filesystem::path(out);
}

bool open_url_in_browser(const std::string& url) {
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) return false;
    // Reject shell metacharacters before passing URL to OS launcher
    if (url.find_first_of("'\"`$;|&<>\\ \t\r\n") != std::string::npos) return false;
#if defined(__APPLE__)
    std::string cmd = "open '" + url + "' >/dev/null 2>&1 &";
#else
    std::string cmd = "xdg-open '" + url + "' >/dev/null 2>&1 &";
#endif
    return std::system(cmd.c_str()) == 0;
}

#endif
#endif // desktop folder/URL helpers

} // namespace mt::ui
