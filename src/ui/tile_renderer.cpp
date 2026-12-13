#include "ui/tile_renderer.hpp"
#include "ui/theme.hpp"
#include "ui/layout_context.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace mt::ui {

namespace {

// Smooth per-tile lift animation state (exponential ease-out per impeccable motion spec)
std::unordered_map<ImGuiID, float> g_hover_anim;

ImU32 col_u32(float r, float g, float b, float a = 1.0f) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, a));
}

void draw_wan_face(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int rank, bool mini) {
    static constexpr const char* kCnNum[9] = {"一", "二", "三", "四", "五", "六", "七", "八", "九"};
    ImFont* f = mini ? fonts().tile_mini : fonts().tile_large;
    if (!f) f = ImGui::GetFont();
    float w = p1.x - p0.x;
    float h = p1.y - p0.y;
    float fs_num = mini ? std::clamp(w * 0.44f, 11.0f, 15.0f) : std::clamp(w * 0.43f, 18.0f, 25.0f);
    float fs_wan = mini ? std::clamp(w * 0.42f, 11.0f, 14.0f) : std::clamp(w * 0.40f, 17.0f, 23.0f);

    const char* num_str = kCnNum[std::clamp(rank - 1, 0, 8)];
    ImVec2 ns = f->CalcTextSizeA(fs_num, FLT_MAX, 0.0f, num_str);
    ImVec2 ws = f->CalcTextSizeA(fs_wan, FLT_MAX, 0.0f, "万");

    const auto& pal = palette();
    ImU32 ink_dark = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_dark);
    ImU32 ink_red  = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_red);

    float cx = (p0.x + p1.x) * 0.5f;
    dl->AddText(f, fs_num, ImVec2(cx - ns.x * 0.5f, p0.y + h * 0.10f), ink_dark, num_str);
    dl->AddText(f, fs_wan, ImVec2(cx - ws.x * 0.5f, p0.y + h * 0.48f), ink_red, "万");
}

void draw_pip(ImDrawList* dl, ImVec2 c, float r, ImU32 outer, ImU32 inner, ImU32 cutout_col) {
    dl->AddCircleFilled(c, r, outer, 16);
    dl->AddCircleFilled(c, r * 0.62f, cutout_col, 14);
    dl->AddCircleFilled(c, r * 0.34f, inner, 12);
}

void draw_tong_face(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int rank, ImU32 highlight_col) {
    float w = p1.x - p0.x;
    float h = p1.y - p0.y;
    const auto& pal = palette();
    ImU32 navy  = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_navy);
    ImU32 red   = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_red);
    ImU32 green = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_green);

    auto pt = [&](float nx, float ny) { return ImVec2(p0.x + w * nx, p0.y + h * ny); };

    if (rank == 1) {
        ImVec2 c = pt(0.5f, 0.5f);
        float R = std::min(w, h) * 0.34f;
        dl->AddCircleFilled(c, R, navy, 24);
        dl->AddCircleFilled(c, R * 0.72f, highlight_col, 20);
        for (int i = 0; i < 6; ++i) {
            float a = i * 3.14159265f / 3.0f;
            dl->AddCircleFilled(ImVec2(c.x + std::cos(a) * R * 0.44f, c.y + std::sin(a) * R * 0.44f), R * 0.17f, green, 10);
        }
        dl->AddCircleFilled(c, R * 0.28f, red, 14);
        return;
    }

    float r = std::min(w, h) * ((rank <= 4) ? 0.145f : (rank <= 6 ? 0.125f : 0.105f));
    switch (rank) {
        case 2:
            draw_pip(dl, pt(0.5f, 0.30f), r, navy, navy, highlight_col);
            draw_pip(dl, pt(0.5f, 0.70f), r, green, green, highlight_col);
            break;
        case 3:
            draw_pip(dl, pt(0.28f, 0.24f), r, navy, navy, highlight_col);
            draw_pip(dl, pt(0.50f, 0.50f), r, red, red, highlight_col);
            draw_pip(dl, pt(0.72f, 0.76f), r, green, green, highlight_col);
            break;
        case 4:
            draw_pip(dl, pt(0.32f, 0.28f), r, navy, navy, highlight_col);
            draw_pip(dl, pt(0.68f, 0.28f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.32f, 0.72f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.68f, 0.72f), r, navy, navy, highlight_col);
            break;
        case 5:
            draw_pip(dl, pt(0.28f, 0.24f), r, navy, navy, highlight_col);
            draw_pip(dl, pt(0.72f, 0.24f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.50f, 0.50f), r, red, red, highlight_col);
            draw_pip(dl, pt(0.28f, 0.76f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.72f, 0.76f), r, navy, navy, highlight_col);
            break;
        case 6:
            draw_pip(dl, pt(0.32f, 0.22f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.68f, 0.22f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.32f, 0.54f), r, red, red, highlight_col);
            draw_pip(dl, pt(0.68f, 0.54f), r, red, red, highlight_col);
            draw_pip(dl, pt(0.32f, 0.78f), r, red, red, highlight_col);
            draw_pip(dl, pt(0.68f, 0.78f), r, red, red, highlight_col);
            break;
        case 7:
            draw_pip(dl, pt(0.26f, 0.19f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.50f, 0.27f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.74f, 0.35f), r, green, green, highlight_col);
            draw_pip(dl, pt(0.32f, 0.60f), r, red, red, highlight_col);
            draw_pip(dl, pt(0.68f, 0.60f), r, red, red, highlight_col);
            draw_pip(dl, pt(0.32f, 0.82f), r, red, red, highlight_col);
            draw_pip(dl, pt(0.68f, 0.82f), r, red, red, highlight_col);
            break;
        case 8:
            for (int row = 0; row < 4; ++row) {
                float ny = 0.17f + row * 0.22f;
                draw_pip(dl, pt(0.32f, ny), r, navy, navy, highlight_col);
                draw_pip(dl, pt(0.68f, ny), r, navy, navy, highlight_col);
            }
            break;
        case 9:
            for (int row = 0; row < 3; ++row) {
                float ny = 0.22f + row * 0.28f;
                ImU32 c = (row == 0) ? navy : (row == 1 ? red : green);
                draw_pip(dl, pt(0.24f, ny), r, c, c, highlight_col);
                draw_pip(dl, pt(0.50f, ny), r, c, c, highlight_col);
                draw_pip(dl, pt(0.76f, ny), r, c, c, highlight_col);
            }
            break;
    }
}

void draw_stick(ImDrawList* dl, ImVec2 c, float sw, float sh, ImU32 col, ImU32 joint_col) {
    ImVec2 a(c.x - sw * 0.5f, c.y - sh * 0.5f);
    ImVec2 b(c.x + sw * 0.5f, c.y + sh * 0.5f);
    dl->AddRectFilled(a, b, col, sw * 0.45f);
    // Bamboo middle joint highlight
    dl->AddLine(ImVec2(a.x + 1.0f, c.y), ImVec2(b.x - 1.0f, c.y), joint_col, 1.1f);
}

void draw_angled_stick(ImDrawList* dl, ImVec2 p0, ImVec2 p1, float thickness, ImU32 col, ImU32 joint_col) {
    const float dx = p1.x - p0.x;
    const float dy = p1.y - p0.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    dl->AddLine(p0, p1, col, thickness);
    const float cap_r = thickness * 0.46f;
    dl->AddCircleFilled(p0, cap_r, col, 10);
    dl->AddCircleFilled(p1, cap_r, col, 10);
    if (len > 1.0f) {
        const ImVec2 mid((p0.x + p1.x) * 0.5f, (p0.y + p1.y) * 0.5f);
        const float nx = (-dy / len) * (thickness * 0.36f);
        const float ny = (dx / len) * (thickness * 0.36f);
        dl->AddLine(ImVec2(mid.x - nx, mid.y - ny), ImVec2(mid.x + nx, mid.y + ny),
                    joint_col, 1.1f);
    }
}

void draw_tiao_face(ImDrawList* dl, ImVec2 p0, ImVec2 p1, int rank, ImU32 highlight_col) {
    float w = p1.x - p0.x;
    float h = p1.y - p0.y;
    const auto& pal = palette();
    ImU32 green = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_green);
    ImU32 red   = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_red);
    ImU32 navy  = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_navy);

    auto pt = [&](float nx, float ny) { return ImVec2(p0.x + w * nx, p0.y + h * ny); };

    if (rank == 1) {
        // Stylized geometric 1-tiao emblem (clean crest + tail feathers)
        ImVec2 c = pt(0.50f, 0.52f);
        float R = std::min(w, h) * 0.26f;
        dl->AddCircleFilled(ImVec2(c.x, c.y - R * 0.65f), R * 0.45f, green, 14);
        dl->AddCircleFilled(ImVec2(c.x + R * 0.15f, c.y - R * 0.72f), R * 0.14f, red, 8);
        dl->AddTriangleFilled(
            ImVec2(c.x, c.y - R * 0.20f),
            ImVec2(c.x - R * 0.95f, c.y + R * 0.95f),
            ImVec2(c.x + R * 0.95f, c.y + R * 0.95f), green);
        dl->AddTriangleFilled(
            ImVec2(c.x, c.y + R * 0.15f),
            ImVec2(c.x - R * 0.55f, c.y + R * 1.10f),
            ImVec2(c.x + R * 0.55f, c.y + R * 1.10f), red);
        return;
    }

    float sw = std::max(3.6f, w * 0.115f);
    float sh = (rank >= 7) ? h * 0.22f : h * 0.29f;

    switch (rank) {
        case 2:
            draw_stick(dl, pt(0.50f, 0.30f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.50f, 0.70f), sw, sh, green, highlight_col);
            break;
        case 3:
            draw_stick(dl, pt(0.50f, 0.28f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.32f, 0.70f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.68f, 0.70f), sw, sh, green, highlight_col);
            break;
        case 4:
            draw_stick(dl, pt(0.33f, 0.30f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.67f, 0.30f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.33f, 0.70f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.67f, 0.70f), sw, sh, green, highlight_col);
            break;
        case 5:
            draw_stick(dl, pt(0.26f, 0.30f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.74f, 0.30f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.50f, 0.50f), sw, sh, red, highlight_col);
            draw_stick(dl, pt(0.26f, 0.70f), sw, sh, green, highlight_col);
            draw_stick(dl, pt(0.74f, 0.70f), sw, sh, green, highlight_col);
            break;
        case 6:
            for (int c = 0; c < 3; ++c) {
                float nx = 0.26f + c * 0.24f;
                draw_stick(dl, pt(nx, 0.30f), sw, sh, green, highlight_col);
                draw_stick(dl, pt(nx, 0.70f), sw, sh, green, highlight_col);
            }
            break;
        case 7:
            draw_stick(dl, pt(0.50f, 0.20f), sw, sh, red, highlight_col);
            for (int c = 0; c < 3; ++c) {
                float nx = 0.26f + c * 0.24f;
                draw_stick(dl, pt(nx, 0.50f), sw, sh, green, highlight_col);
                draw_stick(dl, pt(nx, 0.79f), sw, sh, green, highlight_col);
            }
            break;
        case 8: {
            // Classic M/W shape 8-tiao (upper M, lower W)
            const float diag_w = sw * 0.85f;
            draw_stick(dl, pt(0.23f, 0.30f), sw * 0.92f, sh * 1.08f, green, highlight_col);
            draw_angled_stick(dl, pt(0.27f, 0.20f), pt(0.49f, 0.40f), diag_w, green, highlight_col);
            draw_angled_stick(dl, pt(0.73f, 0.20f), pt(0.51f, 0.40f), diag_w, green, highlight_col);
            draw_stick(dl, pt(0.77f, 0.30f), sw * 0.92f, sh * 1.08f, green, highlight_col);

            draw_stick(dl, pt(0.23f, 0.70f), sw * 0.92f, sh * 1.08f, green, highlight_col);
            draw_angled_stick(dl, pt(0.27f, 0.80f), pt(0.49f, 0.60f), diag_w, green, highlight_col);
            draw_angled_stick(dl, pt(0.73f, 0.80f), pt(0.51f, 0.60f), diag_w, green, highlight_col);
            draw_stick(dl, pt(0.77f, 0.70f), sw * 0.92f, sh * 1.08f, green, highlight_col);
            break;
        }
        case 9:
            for (int row = 0; row < 3; ++row) {
                float ny = 0.21f + row * 0.29f;
                for (int c = 0; c < 3; ++c) {
                    float nx = 0.25f + c * 0.25f;
                    ImU32 col = (c == 1) ? red : (row == 1 ? navy : green);
                    draw_stick(dl, pt(nx, ny), sw * 0.9f, sh, col, highlight_col);
                }
            }
            break;
    }
}

void draw_stealth_chinese_face(ImDrawList* dl, ImVec2 p0, ImVec2 p1, Suit suit, int rank, bool mini) {
    static constexpr const char* kCnNum[9] = {"一", "二", "三", "四", "五", "六", "七", "八", "九"};
    ImFont* f = mini ? fonts().tile_mini : fonts().tile_large;
    if (!f) f = ImGui::GetFont();
    const float w = p1.x - p0.x;
    const float h = p1.y - p0.y;
    const float fs_num = mini ? std::clamp(w * 0.44f, 11.0f, 15.0f) : std::clamp(w * 0.43f, 18.0f, 25.0f);
    const float fs_suit = mini ? std::clamp(w * 0.42f, 11.0f, 14.0f) : std::clamp(w * 0.40f, 17.0f, 23.0f);

    const char* num_str = kCnNum[std::clamp(rank - 1, 0, 8)];
    const char* suit_str = (suit == Suit::Wan) ? "万" : (suit == Suit::Tong ? "筒" : "条");
    const ImVec2 ns = f->CalcTextSizeA(fs_num, FLT_MAX, 0.0f, num_str);
    const ImVec2 ss = f->CalcTextSizeA(fs_suit, FLT_MAX, 0.0f, suit_str);

    const auto& pal = palette();
    const ImU32 ink_num = ImGui::ColorConvertFloat4ToU32(pal.tile_ink_dark);
    const ImVec4 suit_vec = (suit == Suit::Wan) ? pal.tile_ink_red
                          : (suit == Suit::Tong ? pal.tile_ink_navy : pal.tile_ink_green);
    const ImU32 ink_suit = ImGui::ColorConvertFloat4ToU32(suit_vec);

    const float cx = (p0.x + p1.x) * 0.5f;
    dl->AddText(f, fs_num, ImVec2(cx - ns.x * 0.5f, p0.y + h * 0.12f), ink_num, num_str);
    dl->AddText(f, fs_suit, ImVec2(cx - ss.x * 0.5f, p0.y + h * 0.50f), ink_suit, suit_str);
}

} // namespace

bool draw_tile_widget(const char* unique_id, TileId tile, const TileVisualOptions& opts, bool* out_hovered) {
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 sz(opts.width, opts.height);

    bool clicked = false;
    bool hovered = false;
    ImGuiID wid = ImGui::GetID(unique_id);

    if (opts.interactive) {
        clicked = accepted_tap(ImGui::InvisibleButton(unique_id, sz, ImGuiButtonFlags_EnableNav));
        hovered = LayoutContext::current().pointer == PointerMode::Mouse && ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    } else {
        ImGui::Dummy(sz);
        hovered = LayoutContext::current().pointer == PointerMode::Mouse && ImGui::IsItemHovered();
    }
    if (out_hovered) *out_hovered = hovered;

    // Exponential ease-out hover lift animation
    float target_lift = (opts.lifted || opts.highlighted || (opts.interactive && hovered)) ? 1.0f : 0.0f;
    float& cur = g_hover_anim[wid];
    float dt = std::min(ImGui::GetIO().DeltaTime, 0.05f);
    cur += (target_lift - cur) * (1.0f - std::exp(-18.0f * dt));
    if (std::abs(cur - target_lift) < 0.005f) cur = target_lift;

    const auto& pal = palette();
    const bool stealth = pal.stealth_mode;
    float lift_px = cur * (opts.height * (stealth ? 0.04f : 0.12f));
    ImVec2 p0(pos.x, pos.y - lift_px);
    ImVec2 p1(pos.x + opts.width, pos.y + opts.height - lift_px);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    float rad = stealth ? std::clamp(opts.width * 0.08f, 3.0f, 5.0f) : std::clamp(opts.width * 0.12f, 4.0f, 8.0f);
    float depth = stealth ? 0.0f : std::clamp(opts.height * 0.075f, 3.0f, 6.0f);

    if (!stealth) {
        // Soft cast shadow with offset (per impeccable craft-floor)
        dl->AddRectFilled(
            ImVec2(p0.x + 2.0f, p0.y + 4.0f + lift_px * 0.45f),
            ImVec2(p1.x + 3.0f, p1.y + 5.0f + lift_px * 0.45f),
            ImGui::ColorConvertFloat4ToU32(pal.tile_shadow), rad + 1.0f);

        // Theme-coordinated tile back rim + 3D base thickness
        dl->AddRectFilled(ImVec2(p0.x, p0.y - 2.0f), ImVec2(p1.x, p1.y),
                          ImGui::ColorConvertFloat4ToU32(pal.tile_back_rim), rad);
        dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.tile_base_3d), rad);
    }
    // Porcelain/ivory or flat stealth main face
    ImVec2 face1(p1.x, p1.y - depth);
    ImU32 face_col = ImGui::ColorConvertFloat4ToU32(opts.dimmed ? pal.tile_face_dim : pal.tile_face);
    dl->AddRectFilled(p0, face1, face_col, rad);

    // Subtle crisp tile edge outline (helps tiles pop on light paper/mist surfaces and dark ink-blue tiles)
    const bool dark_face = (0.2126f * pal.tile_face.x + 0.7152f * pal.tile_face.y + 0.0722f * pal.tile_face.z) < 0.35f;
    ImU32 border_col = (pal.tile_border.w > 0.0f)
                           ? ImGui::ColorConvertFloat4ToU32(pal.tile_border)
                           : col_u32(0.15f, 0.18f, 0.22f, pal.is_dark ? 0.16f : 0.22f);
    dl->AddRect(p0, face1, border_col, rad, 0, 1.0f);
    if (pal.floating_island_stage) {
        dl->AddLine(ImVec2(p0.x + rad, p0.y + 1.0f), ImVec2(face1.x - rad, p0.y + 1.0f),
                    dark_face ? col_u32(0.68f, 0.82f, 1.0f, 0.22f) : col_u32(1.0f, 1.0f, 1.0f, 0.36f), 1.0f);
    }

    // Draw suit artwork inside face
    if (is_suited_tile(tile)) {
        Suit s = tile_suit(tile);
        int r = tile_rank(tile);
        ImVec2 fp0(p0.x + opts.width * 0.08f, p0.y + opts.height * 0.05f);
        ImVec2 fp1(face1.x - opts.width * 0.08f, face1.y - opts.height * 0.05f);
        bool mini = (opts.width < 42.0f);
        const ImU32 hi_col = ImGui::ColorConvertFloat4ToU32(
            (dark_face && opts.dimmed) ? pal.tile_face_dim : pal.tile_ink_highlight);
        if (pal.tile_style == TileVisualStyle::StealthChinese) {
            draw_stealth_chinese_face(dl, fp0, fp1, s, r, mini);
        } else {
            if (s == Suit::Wan) draw_wan_face(dl, fp0, fp1, r, mini);
            else if (s == Suit::Tong) draw_tong_face(dl, fp0, fp1, r, hi_col);
            else if (s == Suit::Tiao) draw_tiao_face(dl, fp0, fp1, r, hi_col);
        }
    }

    // Subtle overlay on tsumogiri (摸切) river tiles so hand-cut vs draw-cut reads at a glance
    if (opts.is_tsumogiri) {
        if (stealth) {
            ImVec4 wash = pal.ink_secondary;
            wash.w = pal.is_dark ? 0.14f : 0.10f;
            ImVec4 bar = pal.ink_secondary;
            bar.w = 0.55f;
            dl->AddRectFilled(p0, face1, ImGui::ColorConvertFloat4ToU32(wash), rad);
            dl->AddRectFilled(ImVec2(p0.x + 2.0f, face1.y - 2.0f), ImVec2(face1.x - 2.0f, face1.y),
                              ImGui::ColorConvertFloat4ToU32(bar), 1.0f);
        } else if (dark_face) {
            dl->AddRectFilled(p0, face1, col_u32(0.04f, 0.06f, 0.10f, 0.36f), rad);
            dl->AddRectFilled(ImVec2(p0.x + 2.0f, face1.y - 2.2f), ImVec2(face1.x - 2.0f, face1.y),
                              col_u32(0.46f, 0.62f, 0.84f, 0.80f), 1.0f);
        } else {
            dl->AddRectFilled(p0, face1, col_u32(0.14f, 0.20f, 0.28f, pal.is_dark ? 0.22f : 0.16f), rad);
            dl->AddRectFilled(ImVec2(p0.x + 2.0f, face1.y - 2.2f), ImVec2(face1.x - 2.0f, face1.y),
                              col_u32(0.32f, 0.42f, 0.56f, 0.65f), 1.0f);
        }
    }

    // Dim overlay for void-suit tiles
    if (opts.is_void_suit) {
        dl->AddRectFilled(p0, face1, col_u32(0.25f, 0.12f, 0.12f, stealth ? 0.08f : 0.18f), rad);
        ImFont* sf = fonts().tile_mini ? fonts().tile_mini : ImGui::GetFont();
        float br = std::max(7.5f, opts.width * 0.16f);
        ImVec2 bc(p1.x - br * 0.85f, p0.y + br * 0.85f);
        if (stealth) {
            dl->AddCircleFilled(bc, br, ImGui::ColorConvertFloat4ToU32(pal.sem_danger_bg), 16);
            dl->AddCircle(bc, br, ImGui::ColorConvertFloat4ToU32(pal.sem_danger), 16, 1.0f);
            ImVec2 ts = sf->CalcTextSizeA(br * 1.25f, FLT_MAX, 0.0f, "缺");
            dl->AddText(sf, br * 1.25f, ImVec2(bc.x - ts.x * 0.5f, bc.y - ts.y * 0.55f),
                        ImGui::ColorConvertFloat4ToU32(pal.sem_danger), "缺");
        } else {
            dl->AddCircleFilled(bc, br, ImGui::ColorConvertFloat4ToU32(palette().sem_danger), 16);
            ImVec2 ts = sf->CalcTextSizeA(br * 1.25f, FLT_MAX, 0.0f, "缺");
            dl->AddText(sf, br * 1.25f, ImVec2(bc.x - ts.x * 0.5f, bc.y - ts.y * 0.55f), col_u32(1, 1, 1), "缺");
        }
    }

    // Selection / Optimal / Danger border & top badge
    if (opts.highlighted) {
        dl->AddRect(ImVec2(p0.x - 1.5f, p0.y - 1.5f), ImVec2(p1.x + 1.5f, p1.y + 1.5f),
                    ImGui::ColorConvertFloat4ToU32(pal.accent_primary), rad + 1.0f, 0, 2.5f);
    }

    auto draw_top_pill = [&](const char* label, ImVec4 bg_col) {
        ImFont* sf = fonts().small ? fonts().small : ImGui::GetFont();
        float fs = std::clamp(sf->FontSize * 0.85f, 12.0f, 18.0f);
        ImVec2 ts = sf->CalcTextSizeA(fs, FLT_MAX, 0.0f, label);
        float pw = ts.x + 10.0f;
        float ph = ts.y + 4.0f;
        ImVec2 bp0((p0.x + p1.x - pw) * 0.5f, p0.y - ph - 3.0f);
        if (stealth) {
            ImVec4 pill_bg = bg_col;
            pill_bg.w = 0.22f;
            dl->AddRectFilled(bp0, ImVec2(bp0.x + pw, bp0.y + ph), ImGui::ColorConvertFloat4ToU32(pill_bg), ph * 0.5f);
            dl->AddRect(bp0, ImVec2(bp0.x + pw, bp0.y + ph), ImGui::ColorConvertFloat4ToU32(bg_col), ph * 0.5f, 0, 1.0f);
            dl->AddText(sf, fs, ImVec2(bp0.x + 5.0f, bp0.y + 2.0f), ImGui::ColorConvertFloat4ToU32(bg_col), label);
        } else {
            dl->AddRectFilled(bp0, ImVec2(bp0.x + pw, bp0.y + ph), ImGui::ColorConvertFloat4ToU32(bg_col), ph * 0.5f);
            dl->AddText(sf, fs, ImVec2(bp0.x + 5.0f, bp0.y + 2.0f), col_u32(1, 1, 1), label);
        }
    };

    switch (opts.badge) {
        case TileBadge::Optimal:
            dl->AddRect(ImVec2(p0.x - 1.5f, p0.y - 1.5f), ImVec2(p1.x + 1.5f, p1.y + 1.5f),
                        ImGui::ColorConvertFloat4ToU32(pal.sem_optimal), rad + 1.0f, 0, 2.5f);
            draw_top_pill("最优", pal.sem_optimal);
            break;
        case TileBadge::Selected:
            dl->AddRect(ImVec2(p0.x - 1.5f, p0.y - 1.5f), ImVec2(p1.x + 1.5f, p1.y + 1.5f),
                        ImGui::ColorConvertFloat4ToU32(pal.sem_acceptable), rad + 1.0f, 0, 2.5f);
            draw_top_pill("你选", pal.sem_acceptable);
            break;
        case TileBadge::Danger:
            dl->AddRect(ImVec2(p0.x - 1.5f, p0.y - 1.5f), ImVec2(p1.x + 1.5f, p1.y + 1.5f),
                        ImGui::ColorConvertFloat4ToU32(pal.sem_danger), rad + 1.0f, 0, 2.2f);
            draw_top_pill("高危", pal.sem_danger);
            break;
        case TileBadge::GoodShape:
            draw_icon_star(dl, ImVec2(p1.x - 6.0f, p0.y + 6.0f), 5.5f, ImGui::ColorConvertFloat4ToU32(pal.sem_optimal), true);
            break;
        case TileBadge::Correct:
            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.sem_optimal), rad, 0, 2.5f);
            break;
        case TileBadge::Wrong:
            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.sem_danger), rad, 0, 2.5f);
            break;
        case TileBadge::Missed:
            dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.sem_flaw), rad, 0, 2.5f);
            break;
        default:
            break;
    }

    if (!opts.sub_label.empty()) {
        ImFont* sf = fonts().small ? fonts().small : ImGui::GetFont();
        float sfs = std::clamp(sf->FontSize * 0.82f, 12.0f, 16.0f);
        ImVec2 ts = sf->CalcTextSizeA(sfs, FLT_MAX, 0.0f, opts.sub_label.c_str());
        dl->AddText(sf, sfs, ImVec2((p0.x + p1.x - ts.x) * 0.5f, p1.y + 2.0f),
                    ImGui::ColorConvertFloat4ToU32(pal.felt_text_muted), opts.sub_label.c_str());
    }

    return clicked;
}

void draw_tile_strip(
    const char* id_prefix,
    const std::vector<TileId>& tiles,
    float tile_w,
    float tile_h,
    Suit void_suit,
    int max_per_row) {
    TileVisualOptions opts;
    opts.width = tile_w;
    opts.height = tile_h;
    opts.interactive = false;

    for (size_t i = 0; i < tiles.size(); ++i) {
        if (i > 0 && static_cast<int>(i) % max_per_row != 0) {
            ImGui::SameLine(0.0f, 3.0f);
        }
        opts.is_void_suit = (void_suit != Suit::None && tile_suit(tiles[i]) == void_suit);
        std::string uid = std::string(id_prefix) + "_" + std::to_string(i);
        draw_tile_widget(uid.c_str(), tiles[i], opts);
    }
}

} // namespace mt::ui
