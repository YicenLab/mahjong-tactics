#include "app/app_controller.hpp"
#include "ui/app_frame.hpp"
#include "ui/theme.hpp"

#include <d3d11.h>
#include <dwmapi.h>
#include <windows.h>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {

ID3D11Device* g_pd3dDevice = nullptr;
ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
IDXGISwapChain* g_pSwapChain = nullptr;
ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;
UINT g_ResizeWidth = 0;
UINT g_ResizeHeight = 0;
bool g_window_focused = true;
bool g_os_theme_dirty = false;
bool g_window_bounds_dirty = false;

void CreateRenderTarget() {
    ID3D11Texture2D* pBackBuffer = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    if (pBackBuffer) {
        g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
        pBackBuffer->Release();
    }
}

void CleanupRenderTarget() {
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
        featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain,
        &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    if (res == DXGI_ERROR_UNSUPPORTED) {
        res = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags,
            featureLevelArray, 2, D3D11_SDK_VERSION, &sd, &g_pSwapChain,
            &g_pd3dDevice, &featureLevel, &g_pd3dDeviceContext);
    }
    if (res != S_OK) return false;
    CreateRenderTarget();
    return true;
}

void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;
    switch (msg) {
        case WM_ACTIVATE:
            g_window_focused = (LOWORD(wParam) != WA_INACTIVE);
            return 0;
        case WM_SETTINGCHANGE:
            if (lParam == 0 || ::wcscmp(reinterpret_cast<LPCWSTR>(lParam), L"ImmersiveColorSet") == 0) {
                g_os_theme_dirty = true;
            }
            break;
        case WM_EXITSIZEMOVE:
            g_window_bounds_dirty = true;
            return 0;
        case WM_SIZE:
            if (wParam == SIZE_MINIMIZED) return 0;
            g_ResizeWidth = LOWORD(lParam);
            g_ResizeHeight = HIWORD(lParam);
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_DESTROY:
            ::PostQuitMessage(0);
            return 0;
    }
    return ::DefWindowProcW(hWnd, msg, wParam, lParam);
}

std::filesystem::path get_exe_directory() {
    wchar_t buf[MAX_PATH]{};
    DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len > 0) return std::filesystem::path(buf).parent_path();
    return std::filesystem::current_path();
}

std::filesystem::path g_crash_userdata_dir;
const mt::AppController* g_crash_app = nullptr;

std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    const int len = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (len <= 0) return {};
    std::wstring out(static_cast<size_t>(len), L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), len);
    return out;
}

bool detect_windows_dark_mode() {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    const LSTATUS st = ::RegGetValueW(
        HKEY_CURRENT_USER,
        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
        L"AppsUseLightTheme",
        RRF_RT_REG_DWORD,
        nullptr,
        &val,
        &sz);
    if (st == ERROR_SUCCESS) return val == 0;
    return true;
}

RECT compute_stealth_window_rect(const mt::StealthConfig& sc, bool use_saved, HWND ref_hwnd = nullptr) {
    RECT work{0, 0, ::GetSystemMetrics(SM_CXSCREEN), ::GetSystemMetrics(SM_CYSCREEN)};
    ::SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int w = std::clamp(sc.window_w, 380, 1600);
    int h = std::clamp(sc.window_h, 480, 1200);
    if (use_saved && sc.window_x >= 0 && sc.window_y >= 0) {
        RECT desired{sc.window_x, sc.window_y, sc.window_x + w, sc.window_y + h};
        HMONITOR mon = ::MonitorFromRect(&desired, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (mon && ::GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
        const int max_w = std::max(380, static_cast<int>(work.right - work.left));
        const int max_h = std::max(480, static_cast<int>(work.bottom - work.top));
        w = std::min(w, max_w);
        h = std::min(h, max_h);
        const int x = std::clamp(sc.window_x, static_cast<int>(work.left), static_cast<int>(work.right) - w);
        const int y = std::clamp(sc.window_y, static_cast<int>(work.top), static_cast<int>(work.bottom) - h);
        return RECT{x, y, x + w, y + h};
    }
    if (ref_hwnd) {
        HMONITOR mon = ::MonitorFromWindow(ref_hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (mon && ::GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
    }
    const int max_w = std::max(380, static_cast<int>(work.right - work.left) - 24);
    const int max_h = std::max(480, static_cast<int>(work.bottom - work.top) - 24);
    w = std::min(w, max_w);
    h = std::min(h, max_h);
    const int x = std::max(static_cast<int>(work.left), static_cast<int>(work.right) - w - 24);
    const int y = std::max(static_cast<int>(work.top), static_cast<int>(work.bottom) - h - 24);
    return RECT{x, y, x + w, y + h};
}

std::wstring effective_window_title(const mt::AppConfig& cfg) {
    if (cfg.theme_id == "stealth") {
        std::wstring title = utf8_to_wide(cfg.stealth.window_title);
        return title.empty() ? std::wstring(L"mahjong-tactics") : title;
    }
    return L"雀理破局 · 牌效精算与博弈进阶";
}

void save_stealth_window_bounds(HWND hwnd, mt::AppConfig& cfg) {
    if (cfg.theme_id != "stealth" || !cfg.stealth.remember_window_bounds) return;
    if (::IsIconic(hwnd) || ::IsZoomed(hwnd)) return;
    RECT rc{};
    if (!::GetWindowRect(hwnd, &rc)) return;
    const int w = rc.right - rc.left;
    const int h = rc.bottom - rc.top;
    if (w < 320 || h < 400) return;
    cfg.stealth.window_x = rc.left;
    cfg.stealth.window_y = rc.top;
    cfg.stealth.window_w = w;
    cfg.stealth.window_h = h;
}

void write_crash_log(const std::filesystem::path& userdata_dir, const std::string& msg) {
    std::error_code ec;
    const std::filesystem::path dir = userdata_dir.empty() ? (get_exe_directory() / "userdata") : userdata_dir;
    std::filesystem::create_directories(dir, ec);
    std::ofstream ofs(dir / "crash.log", std::ios::binary | std::ios::app);
    if (!ofs.is_open()) return;
    ofs << msg << "\n";
    if (g_crash_app) {
        ofs << "  scene=" << static_cast<int>(g_crash_app->scene())
            << " theme=" << mt::ui::current_theme_id()
            << " puzzle=" << g_crash_app->current_scenario().curated_puzzle_id << "\n";
    }
    ofs.flush();
}

LONG WINAPI crash_exception_filter(EXCEPTION_POINTERS* info) {
    char buf[160];
    const DWORD code = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionCode : 0;
    const void* addr = (info && info->ExceptionRecord) ? info->ExceptionRecord->ExceptionAddress : nullptr;
    std::snprintf(buf, sizeof(buf), "[SEH] Unhandled exception code=0x%08lX addr=%p",
                  static_cast<unsigned long>(code), addr);
    write_crash_log(g_crash_userdata_dir, buf);
    return EXCEPTION_EXECUTE_HANDLER;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int nCmdShow) {
    const std::filesystem::path exe_dir = get_exe_directory();
    g_crash_userdata_dir = exe_dir / "userdata";
    ::SetUnhandledExceptionFilter(crash_exception_filter);

    try {
    ImGui_ImplWin32_EnableDpiAwareness();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"MahjongTacticsWindowClass";
    ::RegisterClassExW(&wc);

    mt::AppController app(exe_dir);
    app.initialize();
    app.start_auto_update_check_if_enabled();
    g_crash_app = &app;
    g_crash_userdata_dir = app.resolve_path(mt::AppConfig::utf8_to_path(app.config().userdata_dir));

    bool os_dark = detect_windows_dark_mode();
    const bool start_stealth = (app.config().theme_id == "stealth");

    // Compute real monitor DPI scale so fonts & window size are crisp and never tiny on 125%/150%/200% displays
    int screen_w = ::GetSystemMetrics(SM_CXSCREEN);
    int screen_h = ::GetSystemMetrics(SM_CYSCREEN);
    int init_w = std::min(1560, static_cast<int>(screen_w * 0.86));
    int init_h = std::min(960, static_cast<int>(screen_h * 0.86));
    int init_x = std::max(20, (screen_w - init_w) / 2);
    int init_y = std::max(20, (screen_h - init_h) / 2);
    if (start_stealth && app.config().stealth.remember_window_bounds) {
        const RECT sr = compute_stealth_window_rect(app.config().stealth, true);
        init_x = sr.left;
        init_y = sr.top;
        init_w = sr.right - sr.left;
        init_h = sr.bottom - sr.top;
    }

    std::wstring applied_title = effective_window_title(app.config());
    HWND hwnd = ::CreateWindowExW(
        start_stealth ? WS_EX_LAYERED : 0,
        wc.lpszClassName, applied_title.c_str(),
        WS_OVERLAPPEDWINDOW, init_x, init_y, init_w, init_h,
        nullptr, nullptr, wc.hInstance, nullptr);

    float current_opacity = start_stealth ? std::clamp(app.config().stealth.active_opacity, 0.35f, 1.0f) : 1.0f;
    int applied_alpha_byte = static_cast<int>(std::clamp(std::lround(current_opacity * 255.0f), 0L, 255L));
    if (start_stealth) {
        ::SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(applied_alpha_byte), LWA_ALPHA);
    }

    // Enable Windows 10/11 dark/light immersive title bar matching theme before showing window
    bool last_titlebar_dark = start_stealth
                                  ? mt::ui::resolve_stealth_is_dark(app.config().stealth, os_dark)
                                  : (app.config().theme_id != "xuanzhi" && app.config().theme_id != "qinglan");
    BOOL use_dark = last_titlebar_dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd, 20, &use_dark, sizeof(use_dark));

    if (!CreateDeviceD3D(hwnd)) {
        write_crash_log(g_crash_userdata_dir, "[DX11] CreateDeviceD3D failed");
        CleanupDeviceD3D();
        ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    ::ShowWindow(hwnd, nCmdShow);
    ::UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr; // Clean game-style layout; no stray imgui.ini clutter

    float dpi_scale = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd);
    if (dpi_scale < 0.75f || dpi_scale > 3.0f) dpi_scale = 1.0f;
    float applied_user_scale = app.config().ui_scale;
    uint64_t applied_kb_gen = app.kb_generation();

    mt::ui::set_system_dark_mode(os_dark);
    mt::ui::apply_stealth_config(app.config().stealth);
    mt::ui::set_theme(app.config().theme_id);
    mt::ui::load_chinese_fonts(dpi_scale * applied_user_scale, mt::ui::collect_kb_scan_dirs(app), exe_dir / "data" / "fonts");
    mt::ui::apply_game_theme();

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    auto upload_fonts_and_free_cpu_ram = [&]() {
        ImGui_ImplDX11_CreateDeviceObjects();
        // Font atlas is now resident in GPU memory; immediately release raw .ttc buffers (~118MB)
        // and CPU Alpha8/RGBA32 pixel staging buffers (~64-160MB) back to the OS!
        io.Fonts->ClearInputData();
        io.Fonts->ClearTexData();
    };
    upload_fonts_and_free_cpu_ram();

    if (mt::ui::palette().is_dark != last_titlebar_dark) {
        last_titlebar_dark = mt::ui::palette().is_dark;
        BOOL dark_flag = last_titlebar_dark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, 20, &dark_flag, sizeof(dark_flag));
    }

    bool done = false;
    int active_anim_frames = 30; // Keep smooth 60fps for ~0.5s after any user input or animation

    while (!done) {
        MSG msg;
        bool had_event = false;
        while (::PeekMessageW(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            ::TranslateMessage(&msg);
            ::DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) done = true;
            had_event = true;
        }
        if (done) break;

        if (had_event || app.ai_coach().is_streaming() || app.updater().is_busy()) {
            active_anim_frames = 40;
        } else if (active_anim_frames <= 0) {
            // Low-power wait when completely idle (wakes immediately on mouse/keyboard/window events)
            ::MsgWaitForMultipleObjects(0, nullptr, FALSE, 120, QS_ALLINPUT);
        } else {
            --active_anim_frames;
        }

        if (g_ResizeWidth != 0 && g_ResizeHeight != 0) {
            CleanupRenderTarget();
            g_pSwapChain->ResizeBuffers(0, g_ResizeWidth, g_ResizeHeight, DXGI_FORMAT_UNKNOWN, 0);
            g_ResizeWidth = g_ResizeHeight = 0;
            CreateRenderTarget();
        }

        if (g_os_theme_dirty) {
            g_os_theme_dirty = false;
            os_dark = detect_windows_dark_mode();
            mt::ui::set_system_dark_mode(os_dark);
            active_anim_frames = 30;
        }
        if (g_window_bounds_dirty) {
            g_window_bounds_dirty = false;
            save_stealth_window_bounds(hwnd, app.config());
            if (app.config().theme_id == "stealth" && app.config().stealth.remember_window_bounds) {
                app.save_config();
            }
        }

        // Live razor-sharp font rebuild when user changes font scale, moves across DPI monitors, or reloads KB with new glyphs
        float cur_dpi = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd);
        if (cur_dpi < 0.75f || cur_dpi > 3.0f) cur_dpi = 1.0f;
        bool scale_changed = std::abs(app.config().ui_scale - applied_user_scale) > 0.01f ||
                             std::abs(cur_dpi - dpi_scale) > 0.05f;
        bool kb_needs_glyphs = false;
        if (app.kb_generation() != applied_kb_gen) {
            applied_kb_gen = app.kb_generation();
            kb_needs_glyphs = mt::ui::fonts_missing_glyphs_in_dirs(mt::ui::collect_kb_scan_dirs(app));
        }
        if (scale_changed || kb_needs_glyphs) {
            dpi_scale = cur_dpi;
            applied_user_scale = app.config().ui_scale;
            ImGui_ImplDX11_InvalidateDeviceObjects();
            mt::ui::load_chinese_fonts(dpi_scale * applied_user_scale, mt::ui::collect_kb_scan_dirs(app), exe_dir / "data" / "fonts");
            mt::ui::apply_game_theme();
            upload_fonts_and_free_cpu_ram();
            active_anim_frames = 30;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        mt::ui::render_app_frame(app, dpi_scale);

        if (app.updater().should_exit_for_update()) {
            done = true;
        }

        auto& win_req = mt::ui::ui_state_for(app).window;
        if (win_req.hide_window) {
            win_req.hide_window = false;
            ::ShowWindow(hwnd, SW_MINIMIZE);
        }
        if (win_req.compact_stealth_window) {
            win_req.compact_stealth_window = false;
            if (::IsZoomed(hwnd)) ::ShowWindow(hwnd, SW_RESTORE);
            app.config().stealth.window_w = 540;
            app.config().stealth.window_h = 720;
            const RECT sr = compute_stealth_window_rect(app.config().stealth, false, hwnd);
            ::SetWindowPos(hwnd, nullptr, sr.left, sr.top, sr.right - sr.left, sr.bottom - sr.top,
                           SWP_NOZORDER | SWP_NOACTIVATE);
            app.config().stealth.window_x = sr.left;
            app.config().stealth.window_y = sr.top;
            app.config().stealth.window_w = sr.right - sr.left;
            app.config().stealth.window_h = sr.bottom - sr.top;
            app.save_config();
            active_anim_frames = 30;
        }

        const bool is_stealth = (app.config().theme_id == "stealth");
        const std::wstring desired_title = effective_window_title(app.config());
        if (desired_title != applied_title) {
            applied_title = desired_title;
            ::SetWindowTextW(hwnd, applied_title.c_str());
        }

        const LONG_PTR ex_style = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if (is_stealth) {
            if ((ex_style & WS_EX_LAYERED) == 0) {
                ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style | WS_EX_LAYERED);
                applied_alpha_byte = -1; // Force SetLayeredWindowAttributes sync on entry
            }
            POINT pt{};
            RECT wr{};
            const bool cursor_inside = ::GetCursorPos(&pt) && ::GetWindowRect(hwnd, &wr) && ::PtInRect(&wr, pt);
            const auto& sc = app.config().stealth;
            const bool active = g_window_focused || cursor_inside || !sc.auto_dim_on_unfocus;
            const float target_opacity = active
                                             ? std::clamp(sc.active_opacity, 0.35f, 1.0f)
                                             : std::min(std::clamp(sc.unfocused_opacity, 0.0f, 0.95f),
                                                        std::clamp(sc.active_opacity, 0.35f, 1.0f));
            const float dt = std::min(io.DeltaTime, 0.05f);
            const float diff = target_opacity - current_opacity;
            if (std::abs(diff) > 0.004f) {
                current_opacity += diff * (1.0f - std::exp(-12.0f * dt));
                active_anim_frames = std::max(active_anim_frames, 8);
            } else {
                current_opacity = target_opacity;
            }
            const int alpha_byte = static_cast<int>(std::clamp(std::lround(current_opacity * 255.0f), 0L, 255L));
            if (alpha_byte != applied_alpha_byte) {
                ::SetLayeredWindowAttributes(hwnd, 0, static_cast<BYTE>(alpha_byte), LWA_ALPHA);
                applied_alpha_byte = alpha_byte;
            }
        } else if ((ex_style & WS_EX_LAYERED) != 0) {
            current_opacity = 1.0f;
            applied_alpha_byte = 255;
            ::SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
            ::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style & ~WS_EX_LAYERED);
        }

        // Keep OS title bar synced when user switches between dark/light themes
        if (mt::ui::palette().is_dark != last_titlebar_dark) {
            last_titlebar_dark = mt::ui::palette().is_dark;
            BOOL dark_flag = last_titlebar_dark ? TRUE : FALSE;
            DwmSetWindowAttribute(hwnd, 20, &dark_flag, sizeof(dark_flag));
        }

        ImGui::Render();
        const auto& bg = mt::ui::palette().felt_bg;
        const float clear_color[4] = {bg.x, bg.y, bg.z, bg.w};
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        g_pSwapChain->Present(1, 0);
    }

    g_crash_app = nullptr;
    save_stealth_window_bounds(hwnd, app.config());
    app.cancel_ai();
    app.cancel_update();
    app.save_config();

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    CleanupDeviceD3D();
    ::DestroyWindow(hwnd);
    ::UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return 0;
    } catch (const std::exception& ex) {
        g_crash_app = nullptr;
        write_crash_log(g_crash_userdata_dir, std::string("[CXX] Unhandled std::exception: ") + ex.what());
        return 1;
    } catch (...) {
        g_crash_app = nullptr;
        write_crash_log(g_crash_userdata_dir, "[CXX] Unhandled unknown exception");
        return 1;
    }
}
