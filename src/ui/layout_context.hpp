#pragma once

#include <imgui.h>
#include <algorithm>

namespace mt::ui {

enum class ViewportClass : unsigned char { CompactPortrait, CompactLandscape, MediumTablet, ExpandedDesktop };
enum class PointerMode : unsigned char { Mouse, Touch };

// Insets are logical pixels, relative to the viewport work area (not the screen).
struct SafeInsets { float top = 0, bottom = 0, left = 0, right = 0; };

struct LayoutContext {
    ImVec2 origin{}, viewport_size{}; // ImGui coordinates; Win32 supplies physical client pixels.
    SafeInsets safe{};
    float density = 1.0f; // Device DPI only. A larger type preference must not turn a tablet into a phone.
    ViewportClass viewport = ViewportClass::ExpandedDesktop;
    PointerMode pointer = PointerMode::Mouse;

    ImVec2 safe_origin() const { return {origin.x + safe.left * density, origin.y + safe.top * density}; }
    ImVec2 safe_size() const {
        return {std::max(1.0f, viewport_size.x - (safe.left + safe.right) * density),
                std::max(1.0f, viewport_size.y - (safe.top + safe.bottom) * density)};
    }
    bool low_height() const { return safe_size().y < 500.0f * density; }
    bool compact() const {
        return viewport == ViewportClass::CompactPortrait || viewport == ViewportClass::CompactLandscape;
    }
    bool portrait_sheet() const {
        return viewport == ViewportClass::CompactPortrait || viewport == ViewportClass::MediumTablet;
    }
    bool show_shortcuts() const { return !compact() && pointer == PointerMode::Mouse; }
    float min_tap_target() const { return (pointer == PointerMode::Touch ? 44.0f : 32.0f) * density; }

    static LayoutContext from_viewport(ImVec2 pos, ImVec2 size, float dpi, SafeInsets insets, PointerMode mode) {
        LayoutContext ctx;
        ctx.origin = pos;
        ctx.viewport_size = {std::max(1.0f, size.x), std::max(1.0f, size.y)};
        ctx.density = dpi > 0.0f ? dpi : 1.0f;
        // Resizing/minimizing can momentarily make the work area smaller than the reported insets.
        // Always leave one drawable pixel inside the host rectangle.
        const float max_x = (ctx.viewport_size.x - 1.0f) / ctx.density;
        const float max_y = (ctx.viewport_size.y - 1.0f) / ctx.density;
        ctx.safe.left = std::clamp(insets.left, 0.0f, max_x);
        ctx.safe.top = std::clamp(insets.top, 0.0f, max_y);
        ctx.safe.right = std::clamp(insets.right, 0.0f, max_x - ctx.safe.left);
        ctx.safe.bottom = std::clamp(insets.bottom, 0.0f, max_y - ctx.safe.top);
        ctx.pointer = mode;
        const auto available = ctx.safe_size();
        const float w = available.x / ctx.density, h = available.y / ctx.density;
        if (w < 600.0f) ctx.viewport = ViewportClass::CompactPortrait;
        // Low-height split windows beyond phone width also need the overlay, not a tall desktop rail.
        else if (h < 500.0f) ctx.viewport = ViewportClass::CompactLandscape;
        else if (w < 1024.0f) ctx.viewport = ViewportClass::MediumTablet;
        return ctx;
    }
    static const LayoutContext& begin_frame(float dpi = 1.0f, SafeInsets insets = {});
    static const LayoutContext& current();
};

namespace layout_detail {
inline LayoutContext frame_layout;
inline ImGuiContext* frame_context = nullptr;
inline int frame_number = -1;
}

inline const LayoutContext& LayoutContext::begin_frame(float dpi, SafeInsets insets) {
    const auto& io = ImGui::GetIO();
    const auto* vp = ImGui::GetMainViewport();
    const bool touch = io.MouseSource == ImGuiMouseSource_TouchScreen ||
                       (io.ConfigFlags & ImGuiConfigFlags_IsTouchScreen) != 0;
    layout_detail::frame_layout = from_viewport(vp->WorkPos, vp->WorkSize, dpi, insets,
                                                touch ? PointerMode::Touch : PointerMode::Mouse);
    layout_detail::frame_context = ImGui::GetCurrentContext();
    layout_detail::frame_number = ImGui::GetFrameCount();
    return layout_detail::frame_layout;
}

inline const LayoutContext& LayoutContext::current() {
    // Isolated/headless views have no host; their display coordinates are already logical pixels.
    if (layout_detail::frame_context != ImGui::GetCurrentContext() ||
        layout_detail::frame_number != ImGui::GetFrameCount()) return begin_frame();
    return layout_detail::frame_layout;
}

// ImGui buttons already require press/release on the same item. Touch also rejects a swipe
// that ends back inside it. Navigation/keyboard activation doesn't depend on the last gesture.
inline bool accepted_tap(bool pressed) {
    if (!pressed || LayoutContext::current().pointer != PointerMode::Touch ||
        !ImGui::GetIO().MouseReleased[ImGuiMouseButton_Left]) return pressed;
    const auto& io = ImGui::GetIO();
    const float dx = io.MousePos.x - io.MouseClickedPos[0].x;
    const float dy = io.MousePos.y - io.MouseClickedPos[0].y;
    const float threshold = io.MouseDragThreshold * LayoutContext::current().density;
    return std::max(io.MouseDragMaxDistanceSqr[0], dx * dx + dy * dy) < threshold * threshold;
}

} // namespace mt::ui
