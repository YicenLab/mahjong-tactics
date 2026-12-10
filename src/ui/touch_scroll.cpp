#include "ui/touch_scroll.hpp"
#include "ui/layout_context.hpp"

#include <imgui_internal.h>
#include <algorithm>
#include <cmath>

namespace mt::ui {
namespace {

// Capture a target at touch-down, not each frame. Moving across a nested card or the sheet edge
// must not transfer the gesture to another scroll area halfway through.
struct Pan {
    ImGuiContext* context = nullptr;
    ImVec2 down{}, start_scroll{};
    ImGuiID target[2]{};
    int axis = -1;
};
Pan pan;

void begin_pan(ImGuiContext& ctx) {
    pan = {};
    pan.context = &ctx;
    pan.down = ctx.IO.MousePos;
    auto* win = ctx.HoveredWindow;
    for (; win; win = (win->Flags & ImGuiWindowFlags_ChildWindow) ? win->ParentWindow : nullptr) {
        // Scrollbar drags keep ImGui's native behavior.
        if ((win->ScrollbarY && ImGui::GetWindowScrollbarRect(win, ImGuiAxis_Y).Contains(pan.down)) ||
            (win->ScrollbarX && ImGui::GetWindowScrollbarRect(win, ImGuiAxis_X).Contains(pan.down))) {
            pan = {};
            return;
        }
        if (win->Flags & (ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMouseInputs)) continue;
        if (!pan.target[ImGuiAxis_Y] && win->ScrollMax.y > 0.0f) {
            pan.target[ImGuiAxis_Y] = win->ID;
            pan.start_scroll.y = win->Scroll.y;
        }
        // Only intentionally horizontal strips (such as the narrowest settings tabs) pan on X.
        if (!pan.target[ImGuiAxis_X] && win->ScrollbarX && win->ScrollMax.x > 0.0f) {
            pan.target[ImGuiAxis_X] = win->ID;
            pan.start_scroll.x = win->Scroll.x;
        }
    }
}

} // namespace

void update_touch_scroll() {
    const auto& layout = LayoutContext::current();
    ImGuiContext* ctx = ImGui::GetCurrentContext();
    const auto& io = ctx->IO;
    if (layout.pointer != PointerMode::Touch || !ImGui::IsMousePosValid(&io.MousePos) ||
        (!io.MouseDown[0] && !io.MouseReleased[0])) {
        pan = {};
        return;
    }
    if (io.MouseClicked[0]) { begin_pan(*ctx); return; }
    if (pan.context != ctx) return;
    const float dx = io.MousePos.x - pan.down.x, dy = io.MousePos.y - pan.down.y;
    if (pan.axis < 0) {
        const float threshold = io.MouseDragThreshold * layout.density;
        if (std::max(std::abs(dx), std::abs(dy)) < threshold) return;
        pan.axis = std::abs(dx) >= std::abs(dy) ? ImGuiAxis_X : ImGuiAxis_Y;
        // In a vertically scrolling form, sliders keep horizontal drags and editors keep text selection.
        if (!pan.target[pan.axis] || ImGui::GetInputTextState(ctx->ActiveId)) { pan = {}; return; }
        ImGui::ClearActiveID(); // Cancel the pressed card before its release can start a level/grade.
    }
    auto* win = ImGui::FindWindowByID(pan.target[pan.axis]);
    if (!win || win->LastFrameActive != ctx->FrameCount - 1) { pan = {}; return; }
    if (pan.axis == ImGuiAxis_Y) ImGui::SetScrollY(win, std::clamp(pan.start_scroll.y - dy, 0.0f, win->ScrollMax.y));
    else ImGui::SetScrollX(win, std::clamp(pan.start_scroll.x - dx, 0.0f, win->ScrollMax.x));
    if (io.MouseReleased[0]) pan = {};
}

} // namespace mt::ui
