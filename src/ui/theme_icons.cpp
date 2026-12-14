#include "ui/theme.hpp"

#include <algorithm>
#include <cmath>

namespace mt::ui {

void draw_icon_gear(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
    dl->AddCircle(center, r * 0.44f, col, 16, 1.8f);
    dl->AddCircle(center, r * 0.78f, col, 16, 1.6f);
    for (int i = 0; i < 8; ++i) {
        float ang = i * 3.14159265f * 0.25f;
        ImVec2 p1(center.x + std::cos(ang) * r * 0.74f, center.y + std::sin(ang) * r * 0.74f);
        ImVec2 p2(center.x + std::cos(ang) * r * 1.05f, center.y + std::sin(ang) * r * 1.05f);
        dl->AddLine(p1, p2, col, 2.0f);
    }
}

void draw_icon_back(ImDrawList* dl, ImVec2 center, float size, ImU32 col) {
    float h = size * 0.45f;
    ImVec2 p1(center.x + h * 0.5f, center.y - h);
    ImVec2 p2(center.x - h * 0.5f, center.y);
    ImVec2 p3(center.x + h * 0.5f, center.y + h);
    dl->AddLine(p1, p2, col, 2.0f);
    dl->AddLine(p2, p3, col, 2.0f);
}

void draw_icon_star(ImDrawList* dl, ImVec2 center, float r, ImU32 col, bool filled) {
    ImVec2 pts[10];
    for (int i = 0; i < 10; ++i) {
        float ang = -3.14159265f * 0.5f + i * 3.14159265f / 5.0f;
        float rad = (i % 2 == 0) ? r : r * 0.46f;
        pts[i] = ImVec2(center.x + std::cos(ang) * rad, center.y + std::sin(ang) * rad);
    }
    if (filled) {
        for (int i = 0; i < 5; ++i) {
            dl->AddTriangleFilled(center, pts[i * 2], pts[i * 2 + 1], col);
            dl->AddTriangleFilled(center, pts[i * 2 + 1], pts[(i * 2 + 2) % 10], col);
        }
    } else {
        dl->AddPolyline(pts, 10, col, ImDrawFlags_Closed, 1.6f);
    }
}

void draw_icon_warn(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
    ImVec2 top(center.x, center.y - r);
    ImVec2 bl(center.x - r * 0.92f, center.y + r * 0.78f);
    ImVec2 br(center.x + r * 0.92f, center.y + r * 0.78f);
    dl->AddTriangle(top, br, bl, col, 1.8f);
    dl->AddLine(ImVec2(center.x, center.y - r * 0.35f), ImVec2(center.x, center.y + r * 0.22f), col, 1.8f);
    dl->AddCircleFilled(ImVec2(center.x, center.y + r * 0.50f), 1.3f, col);
}

void draw_icon_check(ImDrawList* dl, ImVec2 center, float r, ImU32 col) {
    ImVec2 p1(center.x - r * 0.75f, center.y + r * 0.05f);
    ImVec2 p2(center.x - r * 0.15f, center.y + r * 0.65f);
    ImVec2 p3(center.x + r * 0.85f, center.y - r * 0.55f);
    dl->AddLine(p1, p2, col, 2.2f);
    dl->AddLine(p2, p3, col, 2.2f);
}

void draw_pill_badge(const char* text, ImVec4 accent_col, float bg_alpha) {
    ImFont* f = fonts().small ? fonts().small : ImGui::GetFont();
    ImGui::PushFont(f);
    ImVec2 ts = ImGui::CalcTextSize(text);
    ImVec2 pad(8.0f, 3.0f);
    ImVec2 pos = ImGui::GetCursorScreenPos();
    ImVec2 sz(ts.x + pad.x * 2.0f, ts.y + pad.y * 2.0f);

    ImGui::Dummy(sz);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec4 bg = accent_col;
    bg.w = bg_alpha;
    dl->AddRectFilled(pos, ImVec2(pos.x + sz.x, pos.y + sz.y), ImGui::ColorConvertFloat4ToU32(bg), sz.y * 0.5f);
    dl->AddText(ImVec2(pos.x + pad.x, pos.y + pad.y), ImGui::ColorConvertFloat4ToU32(accent_col), text);
    ImGui::PopFont();
}

void draw_stage_backdrop(ImDrawList* dl, ImVec2 pos, ImVec2 size, float inset, float rounding) {
    const auto& pal = palette();
    if (!dl || !pal.floating_island_stage ||
        size.x <= inset * 2.0f + 8.0f || size.y <= inset * 2.0f + 8.0f) {
        return;
    }

    const ImVec2 full1(pos.x + size.x, pos.y + size.y);
    dl->AddRectFilled(pos, full1, ImGui::ColorConvertFloat4ToU32(pal.stage_frame_bg));

    const ImVec2 p0(pos.x + inset, pos.y + inset);
    const ImVec2 p1(full1.x - inset, full1.y - inset);
    const float span_x = std::max(1.0f, p1.x - p0.x);
    const float span_y = std::max(1.0f, p1.y - p0.y);

    const int vtx_start = dl->VtxBuffer.Size;
    dl->AddRectFilled(p0, p1, 0xFFFFFFFFu, rounding);
    const int vtx_end = dl->VtxBuffer.Size;

    const ImVec4& top = pal.stage_grad_top;
    const ImVec4& bot = pal.stage_grad_bottom;
    for (int i = vtx_start; i < vtx_end; ++i) {
        ImDrawVert& v = dl->VtxBuffer[i];
        const float ty = std::clamp((v.pos.y - p0.y) / span_y, 0.0f, 1.0f);
        const float cx = 1.0f - std::abs(((v.pos.x - p0.x) / span_x) * 2.0f - 1.0f);
        const float lift = cx * 0.014f;
        const float a = static_cast<float>((v.col & IM_COL32_A_MASK) >> IM_COL32_A_SHIFT) / 255.0f;
        const ImVec4 c(
            std::clamp(top.x + (bot.x - top.x) * ty + lift, 0.0f, 1.0f),
            std::clamp(top.y + (bot.y - top.y) * ty + lift, 0.0f, 1.0f),
            std::clamp(top.z + (bot.z - top.z) * ty + lift * 1.15f, 0.0f, 1.0f),
            a);
        v.col = ImGui::ColorConvertFloat4ToU32(c);
    }

    dl->AddLine(ImVec2(p0.x + rounding, p0.y + 1.0f),
                ImVec2(p1.x - rounding, p0.y + 1.0f),
                ImGui::ColorConvertFloat4ToU32(ImVec4(1.0f, 1.0f, 1.0f, 0.045f)), 1.0f);
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.felt_border), rounding, 0, 1.0f);
}

} // namespace mt::ui
