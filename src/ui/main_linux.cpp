#include "app/app_controller.hpp"
#include "ui/app_frame.hpp"
#include "ui/theme.hpp"

#include <SDL.h>
#include <SDL_opengl.h>

#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <unistd.h>

namespace {

std::filesystem::path get_exe_directory(const char* argv0) {
    char buf[4096]{};
    const ssize_t len = ::readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (len > 0) {
        buf[len] = '\0';
        return std::filesystem::path(buf).parent_path();
    }
    if (argv0 && argv0[0] != '\0') {
        std::error_code ec;
        auto p = std::filesystem::weakly_canonical(std::filesystem::path(argv0), ec);
        if (!ec && p.has_parent_path()) return p.parent_path();
    }
    return std::filesystem::current_path();
}

void write_crash_log(const std::filesystem::path& userdata_dir, const std::string& msg) {
    std::error_code ec;
    const std::filesystem::path dir = userdata_dir.empty() ? std::filesystem::path("userdata") : userdata_dir;
    std::filesystem::create_directories(dir, ec);
    std::ofstream ofs(dir / "crash.log", std::ios::binary | std::ios::app);
    if (ofs.is_open()) {
        ofs << msg << "\n";
    }
}

bool detect_linux_dark_mode() {
    const char* gtk = std::getenv("GTK_THEME");
    if (gtk && std::strstr(gtk, ":light") != nullptr) return false;
    return true;
}

std::string effective_window_title(const mt::AppConfig& cfg) {
    if (cfg.theme_id == "stealth") {
        return cfg.stealth.window_title.empty() ? std::string("mahjong-tactics") : cfg.stealth.window_title;
    }
    return "雀理破局 · 牌效精算与博弈进阶";
}

void compute_stealth_bounds(const mt::StealthConfig& sc, const SDL_Rect& usable, bool use_saved,
                            int& out_x, int& out_y, int& out_w, int& out_h) {
    const int max_w = std::max(380, usable.w - 24);
    const int max_h = std::max(480, usable.h - 24);
    out_w = std::min(std::clamp(sc.window_w, 380, 1600), max_w);
    out_h = std::min(std::clamp(sc.window_h, 480, 1200), max_h);
    if (use_saved && sc.window_x >= 0 && sc.window_y >= 0) {
        out_x = std::clamp(sc.window_x, usable.x, usable.x + usable.w - out_w);
        out_y = std::clamp(sc.window_y, usable.y, usable.y + usable.h - out_h);
        return;
    }
    out_x = std::max(usable.x, usable.x + usable.w - out_w - 24);
    out_y = std::max(usable.y, usable.y + usable.h - out_h - 24);
}

void save_stealth_window_bounds(SDL_Window* window, mt::AppConfig& cfg) {
    if (!window || cfg.theme_id != "stealth" || !cfg.stealth.remember_window_bounds) return;
    const Uint32 flags = SDL_GetWindowFlags(window);
    if ((flags & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN)) != 0) return;
    int x = 0, y = 0, w = 0, h = 0;
    SDL_GetWindowPosition(window, &x, &y);
    SDL_GetWindowSize(window, &w, &h);
    if (w < 320 || h < 400) return;
    cfg.stealth.window_x = x;
    cfg.stealth.window_y = y;
    cfg.stealth.window_w = w;
    cfg.stealth.window_h = h;
}

} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path exe_dir = get_exe_directory(argc > 0 ? argv[0] : nullptr);
    std::filesystem::path crash_dir = exe_dir / "userdata";

    try {
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
            write_crash_log(crash_dir, std::string("[SDL] Init failed: ") + SDL_GetError());
            return 1;
        }

        const char* glsl_version = "#version 130";
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);

        SDL_SetHint(SDL_HINT_IME_SHOW_UI, "1");

        SDL_Rect usable{0, 0, 1280, 820};
        if (SDL_GetDisplayUsableBounds(0, &usable) == 0 && usable.w > 0 && usable.h > 0) {
            // Keep initial window comfortable inside GNOME top bar / dock
        }

        mt::AppController app(exe_dir);
        app.initialize();
        app.start_auto_update_check_if_enabled();
        crash_dir = app.resolve_path(mt::AppConfig::utf8_to_path(app.config().userdata_dir));

        const bool os_dark = detect_linux_dark_mode();
        const bool start_stealth = (app.config().theme_id == "stealth");
        int init_x = SDL_WINDOWPOS_CENTERED;
        int init_y = SDL_WINDOWPOS_CENTERED;
        int init_w = std::clamp(static_cast<int>(usable.w * 0.86f), 420, 1440);
        int init_h = std::clamp(static_cast<int>(usable.h * 0.88f), 640, 920);
        if (start_stealth && app.config().stealth.remember_window_bounds) {
            compute_stealth_bounds(app.config().stealth, usable, true, init_x, init_y, init_w, init_h);
        }
        std::string applied_title = effective_window_title(app.config());

        SDL_Window* window = SDL_CreateWindow(
            applied_title.c_str(),
            init_x, init_y,
            init_w, init_h,
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        if (!window) {
            write_crash_log(crash_dir, std::string("[SDL] CreateWindow failed: ") + SDL_GetError());
            SDL_Quit();
            return 1;
        }
        SDL_SetWindowMinimumSize(window, 380, 600);
        float current_opacity = start_stealth ? std::clamp(app.config().stealth.active_opacity, 0.35f, 1.0f) : 1.0f;
        float applied_opacity = current_opacity;
        if (start_stealth) {
            SDL_SetWindowOpacity(window, current_opacity);
        }

        SDL_GLContext gl_context = SDL_GL_CreateContext(window);
        if (!gl_context) {
            write_crash_log(crash_dir, std::string("[GL] CreateContext failed: ") + SDL_GetError());
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 1;
        }
        SDL_GL_MakeCurrent(window, gl_context);
        SDL_GL_SetSwapInterval(1);
        GLint max_tex_size = 4096;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_tex_size);
        const mt::ui::FontProfile font_profile =
            (max_tex_size < 8192) ? mt::ui::FontProfile::Mobile4096 : mt::ui::FontProfile::Desktop;

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;

        float applied_user_scale = app.config().ui_scale;
        uint64_t applied_kb_gen = app.kb_generation();

        mt::ui::set_system_dark_mode(os_dark);
        mt::ui::apply_stealth_config(app.config().stealth);
        mt::ui::set_theme(app.config().theme_id);
        mt::ui::load_chinese_fonts(applied_user_scale, mt::ui::collect_kb_scan_dirs(app), exe_dir / "data" / "fonts", font_profile);
        mt::ui::apply_game_theme();

        ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
        ImGui_ImplOpenGL3_Init(glsl_version);

        auto free_cpu_font_ram = [&]() {
            io.Fonts->ClearInputData();
            io.Fonts->ClearTexData();
        };
        // Calling CreateFontsTexture() alone leaves ShaderHandle == 0, causing the first
        // ImGui_ImplOpenGL3_NewFrame() to run CreateDeviceObjects() -> CreateFontsTexture()
        // a second time after CPU font buffers were already cleared.
        ImGui_ImplOpenGL3_CreateDeviceObjects();
        free_cpu_font_ram();

        bool done = false;
        int active_anim_frames = 30;
        const Uint32 window_id = SDL_GetWindowID(window);
        bool window_focused = true;
        bool window_hovered = true;
        bool bounds_dirty = false;

        auto handle_window_event = [&](const SDL_Event& ev) {
            if (ev.type == SDL_QUIT) done = true;
            if (ev.type == SDL_WINDOWEVENT && ev.window.windowID == window_id) {
                switch (ev.window.event) {
                    case SDL_WINDOWEVENT_CLOSE:        done = true; break;
                    case SDL_WINDOWEVENT_FOCUS_GAINED: window_focused = true; break;
                    case SDL_WINDOWEVENT_FOCUS_LOST:   window_focused = false; break;
                    case SDL_WINDOWEVENT_ENTER:        window_hovered = true; break;
                    case SDL_WINDOWEVENT_LEAVE:        window_hovered = false; break;
                    case SDL_WINDOWEVENT_MOVED:
                    case SDL_WINDOWEVENT_RESIZED:      bounds_dirty = true; break;
                    default: break;
                }
            }
        };

        while (!done) {
            SDL_Event event;
            bool had_event = false;
            while (SDL_PollEvent(&event)) {
                ImGui_ImplSDL2_ProcessEvent(&event);
                handle_window_event(event);
                had_event = true;
            }
            if (done) break;

            if (had_event || app.ai_coach().is_streaming() || app.updater().is_busy()) {
                active_anim_frames = 40;
            } else if (active_anim_frames <= 0) {
                if (SDL_WaitEventTimeout(&event, 120) == 1) {
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    handle_window_event(event);
                    active_anim_frames = 40;
                }
            } else {
                --active_anim_frames;
            }
            if (done) break;

            if (bounds_dirty) {
                bounds_dirty = false;
                save_stealth_window_bounds(window, app.config());
            }

            const bool scale_changed = std::abs(app.config().ui_scale - applied_user_scale) > 0.01f;
            bool kb_needs_glyphs = false;
            if (app.kb_generation() != applied_kb_gen) {
                applied_kb_gen = app.kb_generation();
                kb_needs_glyphs = mt::ui::fonts_missing_glyphs_in_dirs(mt::ui::collect_kb_scan_dirs(app));
            }
            if (scale_changed || kb_needs_glyphs) {
                applied_user_scale = app.config().ui_scale;
                ImGui_ImplOpenGL3_DestroyFontsTexture();
                mt::ui::load_chinese_fonts(applied_user_scale, mt::ui::collect_kb_scan_dirs(app), exe_dir / "data" / "fonts", font_profile);
                mt::ui::apply_game_theme();
                ImGui_ImplOpenGL3_CreateFontsTexture();
                free_cpu_font_ram();
                active_anim_frames = 30;
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            mt::ui::render_app_frame(app, 1.0f);

            if (app.updater().should_exit_for_update()) {
                done = true;
            }

            auto& win_req = mt::ui::ui_state_for(app).window;
            if (win_req.hide_window) {
                win_req.hide_window = false;
                SDL_MinimizeWindow(window);
            }
            if (win_req.compact_stealth_window) {
                win_req.compact_stealth_window = false;
                SDL_RestoreWindow(window);
                SDL_Rect cur_usable = usable;
                const int disp_idx = SDL_GetWindowDisplayIndex(window);
                if (disp_idx >= 0) SDL_GetDisplayUsableBounds(disp_idx, &cur_usable);
                app.config().stealth.window_w = 540;
                app.config().stealth.window_h = 720;
                int sx = 0, sy = 0, sw = 0, sh = 0;
                compute_stealth_bounds(app.config().stealth, cur_usable, false, sx, sy, sw, sh);
                SDL_SetWindowSize(window, sw, sh);
                SDL_SetWindowPosition(window, sx, sy);
                app.config().stealth.window_x = sx;
                app.config().stealth.window_y = sy;
                app.config().stealth.window_w = sw;
                app.config().stealth.window_h = sh;
                app.save_config();
                active_anim_frames = 30;
            }

            const std::string desired_title = effective_window_title(app.config());
            if (desired_title != applied_title) {
                applied_title = desired_title;
                SDL_SetWindowTitle(window, applied_title.c_str());
            }

            const bool is_stealth = (app.config().theme_id == "stealth");
            float target_opacity = 1.0f;
            if (is_stealth) {
                const auto& sc = app.config().stealth;
                const bool active = window_focused || window_hovered || !sc.auto_dim_on_unfocus;
                target_opacity = active
                                     ? std::clamp(sc.active_opacity, 0.35f, 1.0f)
                                     : std::min(std::clamp(sc.unfocused_opacity, 0.0f, 0.95f),
                                                std::clamp(sc.active_opacity, 0.35f, 1.0f));
            }
            const float dt = std::min(io.DeltaTime, 0.05f);
            const float diff = target_opacity - current_opacity;
            if (std::abs(diff) > 0.004f) {
                current_opacity += diff * (1.0f - std::exp(-12.0f * dt));
                active_anim_frames = std::max(active_anim_frames, 8);
            } else {
                current_opacity = target_opacity;
            }
            if (std::abs(current_opacity - applied_opacity) > 0.005f ||
                (current_opacity == target_opacity && current_opacity != applied_opacity)) {
                SDL_SetWindowOpacity(window, current_opacity);
                applied_opacity = current_opacity;
            }

            ImGui::Render();
            glViewport(0, 0,
                       static_cast<int>(io.DisplaySize.x * io.DisplayFramebufferScale.x),
                       static_cast<int>(io.DisplaySize.y * io.DisplayFramebufferScale.y));
            const auto& bg = mt::ui::palette().felt_bg;
            glClearColor(bg.x, bg.y, bg.z, bg.w);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            SDL_GL_SwapWindow(window);
        }

        save_stealth_window_bounds(window, app.config());
        app.cancel_ai();
        app.cancel_update();
        app.save_config();

        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplSDL2_Shutdown();
        ImGui::DestroyContext();
        SDL_GL_DeleteContext(gl_context);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 0;
    } catch (const std::exception& ex) {
        write_crash_log(crash_dir, std::string("[CXX] Unhandled std::exception: ") + ex.what());
        return 1;
    } catch (...) {
        write_crash_log(crash_dir, "[CXX] Unhandled unknown exception");
        return 1;
    }
}
