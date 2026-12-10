#include "app/app_controller.hpp"
#include "ui/lobby_view.hpp"
#include "ui/layout_context.hpp"
#include "ui/touch_scroll.hpp"
#include "ui/memory_dojo_view.hpp"
#include "ui/puzzle_bank_view.hpp"
#include "ui/settings_overlay.hpp"
#include "ui/table_view.hpp"
#include "ui/theme.hpp"
#include "ui/tools_views.hpp"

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

void handle_global_shortcuts(mt::AppController& app) {
    // A focused list or river dialog handles its own keys, not the table behind it.
    if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) return;
    // Do not hijack typing inside text inputs
    if (ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            app.settings_open = false;
            app.ruleset_picker_open = false;
            app.pause_menu_open = false;
        }
        return;
    }

    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        if (app.settings_open) {
            app.settings_open = false;
        } else if (app.ruleset_picker_open) {
            app.ruleset_picker_open = false;
        } else if (app.pause_menu_open) {
            app.pause_menu_open = false;
        } else if (mt::ui::close_table_review(app)) {
            return;
        } else if (app.scene() != mt::AppScene::HomeLobby) {
            app.pause_menu_open = true;
        } else {
            app.settings_open = true;
        }
        return;
    }

    if (app.settings_open || app.ruleset_picker_open || app.pause_menu_open) return;

    if (app.scene() == mt::AppScene::MatchTable) {
        if (app.has_revealed()) {
            if (ImGui::IsKeyPressed(ImGuiKey_Space)) app.next_puzzle();
            if (ImGui::IsKeyPressed(ImGuiKey_S) && !app.current_bookmarked) app.bookmark_current_to_mistakes();
            if (ImGui::IsKeyPressed(ImGuiKey_A)) app.request_ai_explanation();
        } else {
            if (app.is_curated_puzzle_active() && ImGui::IsKeyPressed(ImGuiKey_H)) {
                app.puzzle_focus_hint = !app.puzzle_focus_hint;
            }
            if (app.current_scenario().mode == mt::DrillMode::Dingque) {
                if (ImGui::IsKeyPressed(ImGuiKey_1)) app.submit_dingque(mt::Suit::Wan);
                else if (ImGui::IsKeyPressed(ImGuiKey_2)) app.submit_dingque(mt::Suit::Tong);
                else if (ImGui::IsKeyPressed(ImGuiKey_3)) app.submit_dingque(mt::Suit::Tiao);
            } else if (app.current_scenario().mode == mt::DrillMode::SwapThree) {
                if (ImGui::IsKeyPressed(ImGuiKey_Enter) && app.swap_selected_indices.size() == 3) {
                    auto sorted = app.current_scenario().self_hand.to_sorted_tiles();
                    std::vector<mt::TileId> chosen;
                    for (int si : app.swap_selected_indices) {
                        if (si >= 0 && si < static_cast<int>(sorted.size())) chosen.push_back(sorted[si]);
                    }
                    if (chosen.size() == 3) app.submit_swap_three(chosen);
                }
            } else if (app.current_scenario().mode == mt::DrillMode::PengGangDecision) {
                const auto& acts = app.current_scenario().meld_opportunity.legal_actions;
                if (acts.size() >= 1 && ImGui::IsKeyPressed(ImGuiKey_1)) app.submit_meld_decision(acts[0]);
                else if (acts.size() >= 2 && ImGui::IsKeyPressed(ImGuiKey_2)) app.submit_meld_decision(acts[1]);
                else if (acts.size() >= 3 && ImGui::IsKeyPressed(ImGuiKey_3)) app.submit_meld_decision(acts[2]);
            } else if (app.current_scenario().mode == mt::DrillMode::TenpaiSpeed) {
                if (ImGui::IsKeyPressed(ImGuiKey_Enter)) app.submit_tenpai_waits(app.tenpai_selected_waits);
            }
        }
    }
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

    // Compute real monitor DPI scale so fonts & window size are crisp and never tiny on 125%/150%/200% displays
    int screen_w = ::GetSystemMetrics(SM_CXSCREEN);
    int screen_h = ::GetSystemMetrics(SM_CYSCREEN);
    int init_w = std::min(1560, static_cast<int>(screen_w * 0.86));
    int init_h = std::min(960, static_cast<int>(screen_h * 0.86));
    int init_x = std::max(20, (screen_w - init_w) / 2);
    int init_y = std::max(20, (screen_h - init_h) / 2);

    HWND hwnd = ::CreateWindowW(
        wc.lpszClassName, L"雀理破局 · 牌效精算与博弈进阶",
        WS_OVERLAPPEDWINDOW, init_x, init_y, init_w, init_h,
        nullptr, nullptr, wc.hInstance, nullptr);

    // Enable Windows 10/11 dark immersive title bar when supported
    BOOL use_dark = TRUE;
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

    mt::AppController app(exe_dir);
    app.initialize();
    g_crash_app = &app;
    g_crash_userdata_dir = app.resolve_path(mt::AppConfig::utf8_to_path(app.config().userdata_dir));

    float dpi_scale = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd);
    if (dpi_scale < 0.75f || dpi_scale > 3.0f) dpi_scale = 1.0f;
    float applied_user_scale = app.config().ui_scale;
    uint64_t applied_kb_gen = app.kb_generation();

    auto collect_kb_scan_dirs = [&]() -> std::vector<std::filesystem::path> {
        std::vector<std::filesystem::path> dirs;
        const auto& kc = app.config().knowledge;
        if (!kc.personal_builtin_dir.empty()) dirs.push_back(app.resolve_path(kc.personal_builtin_dir));
        if (!kc.general_builtin_dir.empty()) dirs.push_back(app.resolve_path(kc.general_builtin_dir));
        if (kc.enable_personal_live_override && !kc.personal_live_dir.empty()) {
            dirs.push_back(app.resolve_path(kc.personal_live_dir));
        }
        dirs.push_back(app.resolve_path("data/puzzles"));
        return dirs;
    };

    mt::ui::set_theme(app.config().theme_id);
    mt::ui::load_chinese_fonts(dpi_scale * applied_user_scale, collect_kb_scan_dirs(), exe_dir / "data" / "fonts");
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

    bool last_titlebar_dark = mt::ui::palette().is_dark;
    {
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

        if (had_event || app.ai_coach().is_streaming()) {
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

        // Live razor-sharp font rebuild when user changes font scale, moves across DPI monitors, or reloads KB with new glyphs
        float cur_dpi = ImGui_ImplWin32_GetDpiScaleForHwnd(hwnd);
        if (cur_dpi < 0.75f || cur_dpi > 3.0f) cur_dpi = 1.0f;
        bool scale_changed = std::abs(app.config().ui_scale - applied_user_scale) > 0.01f ||
                             std::abs(cur_dpi - dpi_scale) > 0.05f;
        bool kb_needs_glyphs = false;
        if (app.kb_generation() != applied_kb_gen) {
            applied_kb_gen = app.kb_generation();
            kb_needs_glyphs = mt::ui::fonts_missing_glyphs_in_dirs(collect_kb_scan_dirs());
        }
        if (scale_changed || kb_needs_glyphs) {
            dpi_scale = cur_dpi;
            applied_user_scale = app.config().ui_scale;
            ImGui_ImplDX11_InvalidateDeviceObjects();
            mt::ui::load_chinese_fonts(dpi_scale * applied_user_scale, collect_kb_scan_dirs(), exe_dir / "data" / "fonts");
            mt::ui::apply_game_theme();
            upload_fonts_and_free_cpu_ram();
            active_anim_frames = 30;
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        const auto& layout = mt::ui::LayoutContext::begin_frame(dpi_scale);
        mt::ui::update_touch_scroll();

        handle_global_shortcuts(app);

        // Full-viewport borderless game stage
        ImGui::SetNextWindowPos(layout.safe_origin());
        ImGui::SetNextWindowSize(layout.safe_size());
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##main_canvas", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBringToFrontOnFocus |
                         ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar();

        switch (app.scene()) {
            case mt::AppScene::HomeLobby:     mt::ui::render_lobby_view(app); break;
            case mt::AppScene::MatchTable:    mt::ui::render_table_view(app); break;
            case mt::AppScene::MemoryDojo:    mt::ui::render_memory_dojo_view(app); break;
            case mt::AppScene::CustomBuilder: mt::ui::render_custom_builder_view(app); break;
            case mt::AppScene::TableAudit:    mt::ui::render_table_audit_view(app); break;
            case mt::AppScene::PuzzleBank:    mt::ui::render_puzzle_bank_view(app); break;
        }

        ImGui::End();

        mt::ui::render_pause_and_settings_overlays(app);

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
    app.cancel_ai();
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
