#include "app/app_controller.hpp"
#include "ui/app_frame.hpp"
#include "ui/theme.hpp"

#include <SDL.h>
#include <SDL_opengl.h>

#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl2.h>

#include <cmath>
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
        const int init_w = std::clamp(static_cast<int>(usable.w * 0.86f), 420, 1440);
        const int init_h = std::clamp(static_cast<int>(usable.h * 0.88f), 640, 920);

        SDL_Window* window = SDL_CreateWindow(
            "雀理破局 · 牌效精算与博弈进阶",
            SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
            init_w, init_h,
            SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
        if (!window) {
            write_crash_log(crash_dir, std::string("[SDL] CreateWindow failed: ") + SDL_GetError());
            SDL_Quit();
            return 1;
        }
        SDL_SetWindowMinimumSize(window, 380, 600);

        SDL_GLContext gl_context = SDL_GL_CreateContext(window);
        if (!gl_context) {
            write_crash_log(crash_dir, std::string("[GL] CreateContext failed: ") + SDL_GetError());
            SDL_DestroyWindow(window);
            SDL_Quit();
            return 1;
        }
        SDL_GL_MakeCurrent(window, gl_context);
        SDL_GL_SetSwapInterval(1);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;

        mt::AppController app(exe_dir);
        app.initialize();
        app.start_auto_update_check_if_enabled();
        crash_dir = app.resolve_path(mt::AppConfig::utf8_to_path(app.config().userdata_dir));

        float applied_user_scale = app.config().ui_scale;
        uint64_t applied_kb_gen = app.kb_generation();

        mt::ui::set_theme(app.config().theme_id);
        mt::ui::load_chinese_fonts(applied_user_scale, mt::ui::collect_kb_scan_dirs(app), exe_dir / "data" / "fonts");
        mt::ui::apply_game_theme();

        ImGui_ImplSDL2_InitForOpenGL(window, gl_context);
        ImGui_ImplOpenGL3_Init(glsl_version);

        auto upload_fonts_and_free_cpu_ram = [&]() {
            ImGui_ImplOpenGL3_CreateFontsTexture();
            io.Fonts->ClearInputData();
            io.Fonts->ClearTexData();
        };
        upload_fonts_and_free_cpu_ram();

        bool done = false;
        int active_anim_frames = 30;
        const Uint32 window_id = SDL_GetWindowID(window);

        while (!done) {
            SDL_Event event;
            bool had_event = false;
            while (SDL_PollEvent(&event)) {
                ImGui_ImplSDL2_ProcessEvent(&event);
                if (event.type == SDL_QUIT) done = true;
                if (event.type == SDL_WINDOWEVENT &&
                    event.window.event == SDL_WINDOWEVENT_CLOSE &&
                    event.window.windowID == window_id) {
                    done = true;
                }
                had_event = true;
            }
            if (done) break;

            if (had_event || app.ai_coach().is_streaming() || app.updater().is_busy()) {
                active_anim_frames = 40;
            } else if (active_anim_frames <= 0) {
                if (SDL_WaitEventTimeout(&event, 120) == 1) {
                    ImGui_ImplSDL2_ProcessEvent(&event);
                    if (event.type == SDL_QUIT) done = true;
                    if (event.type == SDL_WINDOWEVENT &&
                        event.window.event == SDL_WINDOWEVENT_CLOSE &&
                        event.window.windowID == window_id) {
                        done = true;
                    }
                    active_anim_frames = 40;
                }
            } else {
                --active_anim_frames;
            }
            if (done) break;

            const bool scale_changed = std::abs(app.config().ui_scale - applied_user_scale) > 0.01f;
            bool kb_needs_glyphs = false;
            if (app.kb_generation() != applied_kb_gen) {
                applied_kb_gen = app.kb_generation();
                kb_needs_glyphs = mt::ui::fonts_missing_glyphs_in_dirs(mt::ui::collect_kb_scan_dirs(app));
            }
            if (scale_changed || kb_needs_glyphs) {
                applied_user_scale = app.config().ui_scale;
                ImGui_ImplOpenGL3_DestroyFontsTexture();
                mt::ui::load_chinese_fonts(applied_user_scale, mt::ui::collect_kb_scan_dirs(app), exe_dir / "data" / "fonts");
                mt::ui::apply_game_theme();
                upload_fonts_and_free_cpu_ram();
                active_anim_frames = 30;
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL2_NewFrame();
            ImGui::NewFrame();

            mt::ui::render_app_frame(app, 1.0f);

            if (app.updater().should_exit_for_update()) {
                done = true;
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
