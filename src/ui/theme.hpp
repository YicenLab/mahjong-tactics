#pragma once

#include "app/config.hpp"

#include <imgui.h>
#include <filesystem>
#include <string>
#include <vector>

namespace mt::ui {

enum class TileVisualStyle : uint8_t {
    Porcelain = 0,
    StealthMinimal = 1,
    StealthChinese = 2
};

// Complete semantic color token system (impeccable colorize & craft-floor compliant).
// Zero hardcoded surface colors in views; both dark and light worlds are independently composed.
struct Palette {
    bool is_dark = true;

    // Experience Stage (Lobby & Mahjong Table)
    ImVec4 felt_bg            = ImVec4(0.059f, 0.129f, 0.208f, 1.0f); // Surface 0
    ImVec4 felt_inner         = ImVec4(0.039f, 0.094f, 0.157f, 0.94f);// Center compass & opponent tray
    ImVec4 felt_card_bg       = ImVec4(0.075f, 0.161f, 0.255f, 0.96f);
    ImVec4 felt_card_hover    = ImVec4(0.098f, 0.208f, 0.329f, 1.0f);
    ImVec4 felt_card_active   = ImVec4(0.114f, 0.243f, 0.388f, 1.0f);
    ImVec4 felt_hud_bg        = ImVec4(0.035f, 0.082f, 0.141f, 0.78f);
    ImVec4 felt_hud_hover     = ImVec4(0.082f, 0.165f, 0.263f, 0.94f);
    ImVec4 felt_border        = ImVec4(0.482f, 0.643f, 0.831f, 0.26f);
    ImVec4 felt_border_active = ImVec4(0.894f, 0.682f, 0.271f, 0.72f);
    ImVec4 felt_text_main     = ImVec4(0.945f, 0.961f, 0.980f, 1.0f);
    ImVec4 felt_text_muted    = ImVec4(0.588f, 0.710f, 0.839f, 1.0f); // Hue-tinted, never dead gray

    // Operate Surfaces (Coach Drawer, Memory Dojo, Settings, Tools)
    ImVec4 drawer_bg          = ImVec4(0.067f, 0.086f, 0.122f, 0.98f); // Surface 1
    ImVec4 rail_bg            = ImVec4(0.047f, 0.063f, 0.090f, 1.0f);  // Recessed rail
    ImVec4 card_bg            = ImVec4(0.098f, 0.129f, 0.180f, 1.0f);  // Surface 2
    ImVec4 card_hover         = ImVec4(0.133f, 0.176f, 0.243f, 1.0f);
    ImVec4 card_active        = ImVec4(0.165f, 0.220f, 0.302f, 1.0f);
    ImVec4 overlay_scrim      = ImVec4(0.020f, 0.035f, 0.055f, 0.78f);
    ImVec4 hairline           = ImVec4(0.240f, 0.310f, 0.410f, 0.48f);
    ImVec4 ink_primary        = ImVec4(0.933f, 0.949f, 0.969f, 1.0f);
    ImVec4 ink_secondary      = ImVec4(0.604f, 0.663f, 0.745f, 1.0f);

    // Primary CTA Accent
    ImVec4 accent_primary     = ImVec4(0.894f, 0.682f, 0.271f, 1.0f);
    ImVec4 accent_hover       = ImVec4(0.941f, 0.749f, 0.361f, 1.0f);
    ImVec4 accent_active      = ImVec4(0.792f, 0.592f, 0.216f, 1.0f);
    ImVec4 accent_ink         = ImVec4(0.067f, 0.086f, 0.122f, 1.0f);

    // Physical Mahjong Tile Tokens
    ImVec4 tile_back_rim      = ImVec4(0.122f, 0.329f, 0.533f, 1.0f);
    ImVec4 tile_face          = ImVec4(0.980f, 0.984f, 0.992f, 1.0f);
    ImVec4 tile_face_dim      = ImVec4(0.815f, 0.835f, 0.865f, 1.0f);
    ImVec4 tile_base_3d       = ImVec4(0.812f, 0.839f, 0.878f, 1.0f);
    ImVec4 tile_shadow        = ImVec4(0.000f, 0.000f, 0.000f, 0.30f);
    ImVec4 tile_border        = ImVec4(0.000f, 0.000f, 0.000f, 0.00f); // alpha==0 时沿用默认描边
    ImVec4 tile_ink_dark      = ImVec4(0.110f, 0.130f, 0.160f, 1.00f); // 万字数字墨色
    ImVec4 tile_ink_red       = ImVec4(0.790f, 0.220f, 0.170f, 1.00f); // 红万/红筒/红条
    ImVec4 tile_ink_green     = ImVec4(0.115f, 0.480f, 0.280f, 1.00f); // 条子与绿筒
    ImVec4 tile_ink_navy      = ImVec4(0.120f, 0.290f, 0.510f, 1.00f); // 蓝筒与九条蓝竹
    ImVec4 tile_ink_highlight = ImVec4(0.980f, 0.960f, 0.920f, 1.00f); // 筒心圆环与竹节中段高光/内圈底色

    // Semantic Feedback
    ImVec4 sem_optimal        = ImVec4(0.196f, 0.686f, 0.353f, 1.0f);
    ImVec4 sem_optimal_bg     = ImVec4(0.075f, 0.212f, 0.141f, 1.0f);
    ImVec4 sem_acceptable     = ImVec4(0.282f, 0.588f, 0.996f, 1.0f);
    ImVec4 sem_accept_bg      = ImVec4(0.078f, 0.157f, 0.275f, 1.0f);
    ImVec4 sem_flaw           = ImVec4(0.878f, 0.643f, 0.169f, 1.0f);
    ImVec4 sem_flaw_bg        = ImVec4(0.239f, 0.180f, 0.078f, 1.0f);
    ImVec4 sem_danger         = ImVec4(0.973f, 0.345f, 0.322f, 1.0f);
    ImVec4 sem_danger_bg      = ImVec4(0.263f, 0.106f, 0.118f, 1.0f);

    // KB Source Distinction Badges
    ImVec4 kb_personal        = ImVec4(0.910f, 0.722f, 0.286f, 1.0f);
    ImVec4 kb_general         = ImVec4(0.369f, 0.675f, 1.000f, 1.0f);

    // Floating-Island Stage Backdrop (used by Winc-inspired dark themes)
    bool floating_island_stage = false;
    bool stealth_mode          = false;
    TileVisualStyle tile_style = TileVisualStyle::Porcelain;
    ImVec4 stage_frame_bg      = ImVec4(0.063f, 0.067f, 0.078f, 1.0f);
    ImVec4 stage_grad_top      = ImVec4(0.110f, 0.125f, 0.161f, 1.0f);
    ImVec4 stage_grad_bottom   = ImVec4(0.078f, 0.090f, 0.114f, 1.0f);
};

struct ThemePreset {
    std::string id;
    std::string name;
    std::string subtitle;
    Palette palette;
};

enum class FontProfile { Desktop, Mobile4096, MobileRetina };

// Empty paths mean that no Chinese face was available and ImGui's default was used.
struct FontSources {
    std::filesystem::path regular;
    std::filesystem::path bold;
};

struct Fonts {
    ImFont* body = nullptr;       // 19px regular
    ImFont* bold = nullptr;       // 19px bold
    ImFont* heading = nullptr;    // 25px bold
    ImFont* display = nullptr;    // 40px bold
    ImFont* small = nullptr;      // 16px regular
    ImFont* tile_large = nullptr; // 26px bold
    ImFont* tile_mini = nullptr;  // 15px bold
};

const Palette& palette();
const std::string& current_theme_id();
const std::vector<ThemePreset>& list_themes();
void set_theme(const std::string& theme_id);
void set_system_dark_mode(bool is_dark);
void apply_stealth_config(const mt::StealthConfig& cfg);
bool resolve_stealth_is_dark(const mt::StealthConfig& cfg, bool system_dark);

Fonts& fonts();
float ui_scale();
void apply_game_theme();
// Pass the host's read-only <resource root>/data/fonts (not the working directory).
// A desktop preset keeps installed faces first; mobile presets prefer the shipped subset.
// MobileRetina rasterizes glyphs up to native Retina density (3.60/s for CJK text, full density for tiles/display).
FontSources load_chinese_fonts(float total_scale = 1.0f,
                               const std::vector<std::filesystem::path>& extra_scan_dirs = {},
                               const std::filesystem::path& bundled_font_dir = {},
                               FontProfile profile = FontProfile::Desktop,
                               float raster_density = 1.0f);
bool fonts_missing_glyphs_in_dirs(const std::vector<std::filesystem::path>& dirs);

// Crisp geometric vector icons drawn with ImDrawList (zero emoji tofu boxes)
void draw_icon_gear(ImDrawList* dl, ImVec2 center, float radius, ImU32 col);
void draw_icon_back(ImDrawList* dl, ImVec2 center, float size, ImU32 col);
void draw_icon_star(ImDrawList* dl, ImVec2 center, float radius, ImU32 col, bool filled = true);
void draw_icon_warn(ImDrawList* dl, ImVec2 center, float radius, ImU32 col);
void draw_icon_check(ImDrawList* dl, ImVec2 center, float radius, ImU32 col);

void draw_pill_badge(const char* text, ImVec4 accent_col, float bg_alpha = 0.18f);
void draw_stage_backdrop(ImDrawList* dl, ImVec2 pos, ImVec2 size, float inset = 12.0f, float rounding = 14.0f);

} // namespace mt::ui
