#include "test_framework.hpp"

#include "app/app_controller.hpp"
#include "ui/layout_context.hpp"
#include "ui/lobby_view.hpp"
#include "ui/memory_dojo_view.hpp"
#include "ui/puzzle_bank_view.hpp"
#include "ui/settings_overlay.hpp"
#include "ui/table_view.hpp"
#include "ui/theme.hpp"
#include "ui/tools_views.hpp"
#include "ui/touch_scroll.hpp"
#include "ui/ui_state.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <unordered_map>
#include <vector>

namespace {

using namespace mt;
using ui::LayoutContext;
using ui::PointerMode;
using ui::ViewportClass;

struct Widget {
    ImGuiID id, seed;
    ImGuiWindow* window;
    ImRect rect, clip;
    ImGuiItemFlags flags;
    ImGuiItemStatusFlags status;
    int first_vertex;
    std::string label;
};
using Widgets = std::unordered_map<ImGuiID, Widget>;

} // namespace

// Dear ImGui's built-in, test-only hooks. ItemAdd runs BEFORE clipping: the original
// hit rectangle (including that of a scrolled-out row) is observable without turning
// on logging, changing navigation/focus or adding test branches to application views.
void ImGuiTestEngineHook_ItemAdd(ImGuiContext* ctx, ImGuiID id, const ImRect&, const ImGuiLastItemData* item) {
    auto* entries = static_cast<Widgets*>(ctx->TestEngine);
    auto* window = ctx->CurrentWindow;
    if (!entries || !item || !id || !window || window->IDStack.empty()) return;
    entries->insert_or_assign(id, Widget{id, window->IDStack.back(), window, item->Rect, window->ClipRect,
                                        item->ItemFlags, item->StatusFlags, window->DrawList->VtxBuffer.Size, {}});
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext* ctx, ImGuiID id, const char* label, ImGuiItemStatusFlags flags) {
    if (auto* entries = static_cast<Widgets*>(ctx->TestEngine)) {
        const auto it = entries->find(id);
        if (it != entries->end()) { it->second.label = label; it->second.status = flags; }
    }
}
void ImGuiTestEngineHook_Log(ImGuiContext*, const char*, ...) {}
const char* ImGuiTestEngine_FindItemDebugLabel(ImGuiContext* ctx, ImGuiID id) {
    if (auto* entries = static_cast<Widgets*>(ctx->TestEngine)) {
        const auto it = entries->find(id);
        if (it != entries->end()) return it->second.label.c_str();
    }
    return nullptr;
}

namespace {

struct View {
    const char* name;
    int width, height;
    float zoom;
    PointerMode pointer;
    ViewportClass kind;
};
constexpr std::array<View, 6> views{{
    {"PhonePortraitStd",      390,  844, 1.00f, PointerMode::Touch, ViewportClass::CompactPortrait},
    {"PhonePortraitHighZoom", 440,  640, 1.45f, PointerMode::Touch, ViewportClass::CompactPortrait},
    {"PhoneLandscape",        844,  390, 1.00f, PointerMode::Touch, ViewportClass::CompactLandscape},
    {"TabletPortrait",        768, 1024, 1.25f, PointerMode::Touch, ViewportClass::MediumTablet},
    {"TabletLandscape",      1194,  834, 1.25f, PointerMode::Touch, ViewportClass::ExpandedDesktop},
    {"DesktopStdRegression", 1280,  800, 1.00f, PointerMode::Mouse, ViewportClass::ExpandedDesktop}
}};
constexpr float tolerance = 1.0f; // ImGui truncates window positions and sizes to pixels.

bool near(float a, float b, float margin = tolerance) { return std::abs(a - b) <= margin; }

std::string describe(ImRect r) {
    std::ostringstream out;
    out << '[' << r.Min.x << ',' << r.Min.y << " .. " << r.Max.x << ',' << r.Max.y << ']';
    return out.str();
}

bool is_window(const ImGuiWindow* window, std::string_view label) {
    std::string_view leaf(window->Name);
    if (const auto slash = leaf.rfind('/'); slash != leaf.npos) leaf.remove_prefix(slash + 1);
    // ImGui's named children are stored as parent/name_XXXXXXXX; a grandchild
    // mentioning the same ancestor in its full path is NOT that ancestor.
    return leaf == label || (leaf.size() == label.size() + 9 && leaf.starts_with(label) && leaf[label.size()] == '_');
}

struct Scratch {
    std::filesystem::path root = std::filesystem::temp_directory_path() /
        ("mt_mobile_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Scratch() { MT_ASSERT(std::filesystem::create_directory(root)); }
    ~Scratch() { std::error_code ec; std::filesystem::remove_all(root, ec); }
};

class Screen {
    Scratch scratch_;
    std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> context_{ImGui::CreateContext(), ImGui::DestroyContext};
    Widgets widgets_;
    std::map<std::string, std::string> failures_;
    ui::SafeInsets insets_{};
    std::string phase_ = "bootstrap";

    std::string prefix() const {
        std::ostringstream out;
        out << view.name << ' ' << view.width << 'x' << view.height << " @" << view.zoom << " / " << phase_;
        return out.str();
    }
    void source() const {
        ImGui::GetIO().AddMouseSourceEvent(touch() ? ImGuiMouseSource_TouchScreen : ImGuiMouseSource_Mouse);
    }
public:
    View view;
    AppController app;

    explicit Screen(View v, ui::FontProfile profile = ui::FontProfile::Desktop) : view(v), app(scratch_.root, 284u) {
        const auto data = AppConfig::utf8_to_path(MT_SOURCE_DIR) / "data";
        std::filesystem::create_directories(scratch_.root / "data/puzzles");
        std::filesystem::copy_file(data / "puzzles/chaidada_puzzles.json", scratch_.root / "data/puzzles/chaidada_puzzles.json");
        std::filesystem::create_directories(scratch_.root / "userdata/puzzles");
        {
            std::ofstream ofs(scratch_.root / "userdata/puzzles/chaidada_puzzles.json", std::ios::binary);
            ofs << "{\n  \"version\": 1,\n  \"puzzles\": [\n";
            for (int i = 1; i <= 48; ++i) {
                ofs << "    {\"id\":\"fixture_" << i << "\",\"source_id\":" << i
                    << ",\"scope\":\"common\",\"void_suit\":\"tiao\","
                       "\"hand\":\"123m 456m 789m 23p 55p 8p\","
                       "\"focus_options\":[\"8p\",\"2p\",\"3p\",\"5p\"],"
                       "\"best_tiles\":[\"8p\"],\"shanten_after\":0,"
                       "\"category\":\"听牌示例\",\"topic_tag\":\"听牌选叫\","
                       "\"explanation\":\"切8筒听14筒两面\"}"
                    << (i < 48 ? ",\n" : "\n");
            }
            ofs << "  ]\n}\n";
        }
        app.config().knowledge.personal_builtin_dir = data / "personal_kb";
        app.config().knowledge.general_builtin_dir = data / "builtin_kb";
        app.config().knowledge.enable_personal_live_override = false;
        app.initialize();
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
        io.DeltaTime = 0.05f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset; // Same indexed draw-list capability as the DX11 backend.
        context_->TestEngine = &widgets_;
        context_->TestEngineHookItems = true;
        resize(v);
        ui::load_chinese_fonts(v.zoom, {}, data / "fonts", profile);
        ui::set_theme(app.config().theme_id);
        require(io.Fonts->Build(), "Chinese font atlas did not build");
    }
    ~Screen() { context_->TestEngineHookItems = false; context_->TestEngine = nullptr; }
    bool touch() const { return view.pointer == PointerMode::Touch; }
    bool phone() const { return view.kind == ViewportClass::CompactPortrait; }
    bool tablet_portrait() const { return view.kind == ViewportClass::MediumTablet; }
    bool landscape_phone() const { return view.kind == ViewportClass::CompactLandscape; }
    void resize(View target, ui::SafeInsets insets = {}) {
        view = target;
        insets_ = insets;
        app.config().ui_scale = view.zoom;
        ImGui::GetIO().DisplaySize = {static_cast<float>(view.width), static_cast<float>(view.height)};
        move({-static_cast<float>(view.width), -10.0f}); // A distinct position event also switches real mouse source.
    }
    void phase(std::string name) { phase_ = std::move(name); }
    void require(bool ok, const std::string& what) const {
        if (!ok) throw std::runtime_error(prefix() + ": " + what);
    }
    void expect(bool ok, const std::string& what, const std::string& measured = {}) {
        if (!ok) failures_.try_emplace(prefix() + ": " + what, measured);
    }
    template<typename Fn> void run(const char* name, Fn fn) {
        phase(name);
        // A broken scene must not hide coverage of the other independent matrix cells.
        auto& ov = ui::ui_state_for(app).overlays;
        ov.settings_open = ov.ruleset_picker_open = ov.pause_menu_open = false;
        button(false);
        move({-12.0f, -12.0f});
        try { fn(); } catch (const std::exception& e) { failures_.try_emplace(e.what(), ""); }
    }
    void finish() const {
        if (failures_.empty()) return;
        std::ostringstream out;
        out << failures_.size() << " matrix failure(s)";
        for (const auto& [what, detail] : failures_) out << "\n  " << what << (detail.empty() ? "" : " — ") << detail;
        throw std::runtime_error(out.str());
    }
    ImGuiWindow* find_window(std::string_view label) const {
        for (auto* w : context_->Windows)
            if (w->LastFrameActive == context_->FrameCount && is_window(w, label)) return w;
        return nullptr;
    }
    ImGuiWindow* window(std::string_view label) const {
        auto* w = find_window(label);
        require(w != nullptr, "missing active window " + std::string(label));
        return w;
    }
    const Widget* find(std::string_view key, std::string_view parent = {}) const {
        for (const auto& [id, w] : widgets_) {
            if (!parent.empty() && !is_window(w.window, parent)) continue;
            if (w.label == key || (key.starts_with("##") && w.label.ends_with(key)) ||
                ImHashStr(key.data(), key.size(), w.seed) == id) return &w;
        }
        return nullptr;
    }
    Widget item(std::string_view key, std::string_view parent = {}) const {
        const auto* found = find(key, parent);
        require(found != nullptr, "missing widget " + std::string(parent) + '/' + std::string(key));
        return *found;
    }
    std::string label_containing(std::string_view fragment, std::string_view parent) const {
        for (const auto& [id, w] : widgets_) {
            (void)id;
            if (is_window(w.window, parent) && w.label.find(fragment) != std::string::npos) return w.label;
        }
        require(false, "missing button containing " + std::string(fragment) + " in " + std::string(parent));
        return {};
    }
    void move(ImVec2 p) const { source(); ImGui::GetIO().AddMousePosEvent(p.x, p.y); }
    void button(bool down) const { source(); ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Left, down); }

    std::string frame(bool log = false) {
        widgets_.clear();
        ImGui::NewFrame();
        // Matrix dimensions are logical pixels. User font preference is NOT device DPI.
        const auto& layout = LayoutContext::begin_frame(1.0f, insets_);
        ui::update_touch_scroll();
        if (log) ImGui::LogToBuffer(0); // Never use the forced-unclipped logging frame for geometry/hit tests.
        ImGui::SetNextWindowPos(layout.safe_origin());
        ImGui::SetNextWindowSize(layout.safe_size());
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
        ImGui::Begin("##main_canvas", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PopStyleVar();
        switch (app.scene()) {
        case AppScene::HomeLobby: ui::render_lobby_view(app); break;
        case AppScene::MatchTable: ui::render_table_view(app); break;
        case AppScene::MemoryDojo: ui::render_memory_dojo_view(app); break;
        case AppScene::CustomBuilder: ui::render_custom_builder_view(app); break;
        case AppScene::TableAudit: ui::render_table_audit_view(app); break;
        case AppScene::PuzzleBank: ui::render_puzzle_bank_view(app); break;
        }
        ImGui::End();
        ui::render_pause_and_settings_overlays(app);
        std::string text;
        if (log) { text = context_->LogBuffer.c_str(); ImGui::LogFinish(); }
        ImGui::Render();
        const auto* data = ImGui::GetDrawData();
        require(data && data->Valid && data->TotalVtxCount > 0 && data->TotalIdxCount > 0, "empty scene draw data");
        require(layout.pointer == view.pointer && layout.viewport == view.kind, "frame classified wrong pointer or viewport");
        return text;
    }
    void settle(int frames = 4) { for (int f = 0; f < frames; ++f) frame(); }
    ImRect safe_rect() const {
        const auto& c = LayoutContext::current();
        const ImVec2 o = c.safe_origin(), size = c.safe_size();
        return {o.x, o.y, o.x + size.x, o.y + size.y};
    }
    void check_layout() {
        const ImRect safe = safe_rect();
        const ImRect root = window("##main_canvas")->Rect();
        expect(near(root.Min.x, safe.Min.x) && near(root.Min.y, safe.Min.y) && near(root.Max.x, safe.Max.x) &&
               near(root.Max.y, safe.Max.y), "main canvas outside safe area", describe(root));
        for (auto* w : context_->Windows) {
            if (w->LastFrameActive != context_->FrameCount || !(w->Flags & ImGuiWindowFlags_ChildWindow)) continue;
            const std::string name(w->Name);
            const auto* parent = w->ParentWindow;
            expect(w->Size.x > 0 && w->Size.y > 0, name + " nonpositive child size", describe(w->Rect()));
            if (parent) {
                // Vertical clipping inside a scrollable document is intentional; horizontal clipping never is.
                expect(w->Pos.x >= parent->InnerRect.Min.x - tolerance &&
                       w->Pos.x + w->Size.x <= parent->InnerRect.Max.x + tolerance,
                       name + " child wider than parent", describe(w->Rect()) + " parent " + describe(parent->InnerRect));
                if ((parent->Flags & ImGuiWindowFlags_NoScrollbar) && (parent->Flags & ImGuiWindowFlags_NoScrollWithMouse))
                    expect(w->Pos.y >= parent->InnerRect.Min.y - tolerance && w->Pos.y + w->Size.y <= parent->InnerRect.Max.y + tolerance,
                           name + " child outside fixed parent vertically", describe(w->Rect()) + " parent " + describe(parent->InnerRect));
            }
            // ScrollMax is updated from the previous frame's REAL measured content, even without
            // HorizontalScrollbar. Do not filter on ScrollbarX (usually false on broken layouts).
            // Painted, fixed canvases with *both* scrolling paths disabled are not scroll panels;
            // their descendants/actual controls are still checked here and below.
            const bool fixed = (w->Flags & ImGuiWindowFlags_NoScrollbar) && (w->Flags & ImGuiWindowFlags_NoScrollWithMouse);
            if (!fixed) {
                std::ostringstream measured;
                measured << "scrollX=" << w->ScrollMax.x << ", content=" << w->ContentSize.x
                         << ", padding=" << w->WindowPadding.x << ", inner=" << w->InnerRect.GetWidth();
                expect(w->ScrollMax.x == 0.0f && !w->ScrollbarX, name + " horizontal overflow", measured.str());
            }
        }
        for (const auto& [id, w] : widgets_) {
            (void)id;
            if (w.label.empty()) continue; // An unnamed child/decoration is not a user control.
            const std::string name = std::string(w.window->Name) + '/' + w.label;
            expect(w.rect.GetWidth() > 0 && w.rect.GetHeight() > 0, name + " empty hit box", describe(w.rect));
            expect(w.rect.Min.x >= w.window->InnerRect.Min.x - tolerance && w.rect.Max.x <= w.window->InnerRect.Max.x + tolerance,
                   name + " hit box outside window width", describe(w.rect) + " inner " + describe(w.window->InnerRect));
            // TabletLandscape requires all buttons to keep finger-sized hit rectangles, not just
            // those in a hand-picked list. Text editors/slider tracks and disabled widgets are distinct roles.
            if (touch() && view.kind == ViewportClass::ExpandedDesktop && !(w.flags & ImGuiItemFlags_Disabled) &&
                !(w.status & ImGuiItemStatusFlags_Inputable)) {
                expect(w.rect.GetWidth() >= 44.0f && w.rect.GetHeight() >= 44.0f, name + " touch target below 44x44", describe(w.rect));
            }
        }
    }
    bool painted_children(ImGuiWindow* parent) const {
        for (auto* w : context_->Windows) {
            if (w->LastFrameActive != context_->FrameCount || !w->DrawList || w->DrawList->VtxBuffer.empty()) continue;
            for (auto* ancestor = w->ParentWindow; ancestor; ancestor = ancestor->ParentWindow) {
                if (ancestor == parent) return true;
            }
        }
        return false;
    }
    void inspect(std::string_view evidence, int frames = 4) {
        settle(frames);
        auto* w = window(evidence);
        require(w->DrawList && (!w->DrawList->VtxBuffer.empty() || painted_children(w)),
                "empty rendered panel " + std::string(evidence));
        check_layout();
    }
    // Scroll only to make an item visible for POINTER input. Never activate it by assigning
    // ActiveId or changing application state. A clipped/unreachable control still fails.
    Widget reach(std::string_view key, std::string_view parent = {}) {
        if (!find(key, parent) && !parent.empty()) {
            auto* w = window(parent);
            if (w->ParentWindow) { ImGui::ScrollToRectEx(w->ParentWindow, w->Rect(), ImGuiScrollFlags_KeepVisibleEdgeY); settle(2); }
        }
        Widget w = item(key, parent);
        if (!w.clip.Contains(w.rect.GetCenter())) {
            ImGui::ScrollToRectEx(w.window, w.rect, ImGuiScrollFlags_KeepVisibleCenterY);
            settle(2);
            w = item(key, parent);
        }
        require(w.clip.Contains(w.rect.GetCenter()) && safe_rect().Contains(w.rect.GetCenter()),
                "unreachable " + std::string(w.window->Name) + '/' + std::string(key) + " rect=" + describe(w.rect) + " clip=" + describe(w.clip));
        return w;
    }
    void click_at(ImVec2 point) {
        move(point); frame();
        button(true); frame();
        button(false); frame();
        frame();
    }
    void click(std::string_view key, std::string_view parent = {}) {
        click_at(reach(key, parent).rect.GetCenter());
    }
    void drag(ImVec2 start, ImVec2 middle, ImVec2 end) {
        move(start); frame(); button(true); frame(); move(middle); frame(); move(end); frame(); button(false); frame(); frame();
    }
};

void touch_box(Screen& s, std::string_view key, std::string_view parent = {}) {
    const auto w = s.item(key, parent);
    if (s.touch()) s.expect(w.rect.GetWidth() >= 44.0f && w.rect.GetHeight() >= 44.0f,
                            std::string(w.window->Name) + '/' + std::string(key) + " below 44x44", describe(w.rect));
}

void lobby(Screen& s) {
    s.app.set_scene(AppScene::HomeLobby);
    s.inspect("##lobby_scroll");
    touch_box(s, "##lobby_settings");
    const auto a = s.item("##card_puzzles"), b = s.item("##card_drills");
    s.expect(s.phone() ? b.rect.Min.y >= a.rect.Max.y : near(a.rect.Min.y, b.rect.Min.y),
             "lobby card flow", describe(a.rect) + " vs " + describe(b.rect));
    if (s.landscape_phone()) s.expect(s.window("##lobby_scroll")->ScrollMax.y > 0, "low lobby not vertically scrollable");
    if (!s.find_window("##drill_picker")) s.click("##card_drills");
    auto* picker = s.window("##drill_picker");
    // Opening the accordion may put its controls below the fold of the OUTER scroll panel.
    ImGui::ScrollToRectEx(picker->ParentWindow, picker->Rect(), ImGuiScrollFlags_KeepVisibleEdgeY);
    s.inspect("##drill_picker");
    const auto drills = s.app.active_ruleset()->supported_drills();
    s.require(drills.size() >= 3, "missing supported training choices");
    if (s.phone() || s.landscape_phone()) {
        const auto first = s.item("##drill_btn_0"), third = s.item("##drill_btn_2");
        s.expect(third.rect.Min.y >= first.rect.Max.y, "compact drill picker exceeds two columns");
    }
    s.click("##drill_btn_0", "##drill_picker");
    s.require(s.app.scene() == AppScene::MatchTable && s.app.active_drill_mode() == drills.front().mode, "drill picker did not start its training mode");
    s.app.set_scene(AppScene::HomeLobby); s.settle();
    if (s.find_window("##drill_picker")) s.click("##card_drills");
}

void settings(Screen& s) {
    s.app.set_scene(AppScene::HomeLobby); s.settle();
    s.click("##lobby_settings");
    const auto& ov = ui::ui_state_for(s.app).overlays;
    s.require(ov.settings_open, "lobby settings action did not open overlay");
    s.inspect("##settings_content");
    auto* tabs = s.find_window("##settings_tabs");
    if (s.view.kind != ViewportClass::ExpandedDesktop) s.require(tabs != nullptr, "compact settings omitted top tabs");
    if (s.view.kind == ViewportClass::ExpandedDesktop) s.require(s.find_window("##settings_rail") != nullptr, "expanded settings omitted side rail");
    const auto tab_window = tabs ? "##settings_tabs" : "##settings_rail";
    const std::array<const char*, 5> evidence{"##ui_scale_slider", "###mount_mode_0", "##ai_base_url", "##sync_server_url", "###check_updates_btn"};
    for (int t = 0; t < 5; ++t) {
        s.phase("Settings/tab " + std::to_string(t));
        const auto key = "###settings_tab_" + std::to_string(t);
        touch_box(s, key, tab_window);
        s.click(key, tab_window);
        s.require(ov.settings_tab == t, "tab press did not switch form");
        s.inspect("##settings_content");
        s.item(evidence[t], "##settings_content"); // Different, real form content in each tab.
        if (t == 0) {
            const auto& themes = ui::list_themes();
            s.require(themes.size() >= 3, "need at least three settings swatches");
            const auto first = s.item("##theme_pick_" + themes[0].id);
            const auto second = s.item("##theme_pick_" + themes[1].id);
            const auto third = s.item("##theme_pick_" + themes[2].id);
            s.expect(!s.phone() || second.rect.Min.y >= first.rect.Max.y, "phone themes not in single column");
            s.expect(third.rect.Min.y >= first.rect.Max.y, "settings theme grid exceeds two columns");
            const bool before = s.app.config().confirm_discard_for(s.touch());
            const bool other = s.app.config().confirm_discard_for(!s.touch());
            s.click("###confirm_discard", "##settings_content");
            s.require(s.app.config().confirm_discard_for(s.touch()) != before && s.app.config().confirm_discard_for(!s.touch()) == other,
                      "setting did not change only the active input preference");
            s.click("###confirm_discard", "##settings_content"); // Restore defaults before the table tests.
        }
    }
    s.click("保存并关闭", "##settings_shell");
    s.require(!ov.settings_open, "settings could not be closed");
}

void rules(Screen& s) {
    s.app.set_scene(AppScene::HomeLobby); s.settle();
    s.click("##lobby_ruleset_picker");
    const auto& ov = ui::ui_state_for(s.app).overlays;
    s.require(ov.ruleset_picker_open, "rules entry did not open picker");
    s.inspect("##ruleset_options");
    const auto first = s.item("##rs_card_sichuan"), second = s.item("##rs_card_general");
    if (s.phone()) s.expect(second.rect.Min.y >= first.rect.Max.y, "phone rules cards not in single column");
    s.click("##rs_card_general", "##ruleset_options");
    s.require(!ov.ruleset_picker_open && s.app.active_ruleset()->id() == "general", "tapping a rule did not switch and dismiss");
    s.click("##lobby_ruleset_picker"); s.settle(); s.click("##rs_card_sichuan", "##ruleset_options");
    s.require(s.app.active_ruleset()->id() == "sichuan", "could not return to Sichuan rules");
}

void dojo(Screen& s) {
    ui::open_beginner_course_view(s.app);
    s.inspect("##theory");
    touch_box(s, "##dojo_back"); touch_box(s, "##dojo_cfg");
    s.require(s.window("##theory")->ContentSize.y > 0 && s.find_window("##flashcard_surface") == nullptr, "study guide is empty or mixed with flashcards");
    const auto cards = s.app.deck_repo().due_cards("deck_builtin_beginner");
    s.require(!cards.empty(), "study deck has no due cards");
    s.click("###mode_srs", "##dojo_card");
    s.inspect("##flashcard_surface");
    s.require(!s.find_window("##theory"), "study content still occupies flashcard layout");
    const auto before = s.app.deck_repo().get_progress(cards.front().uuid);
    const char* flip = s.touch() ? "显示答案" : "显示答案 (Space)";
    s.click(flip, "##flashcard_surface");
    s.inspect("##flashcard_surface");
    const std::string grade = std::string(s.touch() ? "" : "3 ") + "记住 (" +
        SrsScheduler::preview_interval_label(before, ReviewGrade::Good) + ")";
    s.click(grade, "##flashcard_surface");
    s.require(s.app.deck_repo().get_progress(cards.front().uuid).revision > before.revision, "flashcard grade did not reach SRS repository");
}

void puzzle_bank(Screen& s) {
    s.app.set_scene(AppScene::PuzzleBank);
    s.inspect("##puzzle_grid_scroll");
    const auto listed = s.app.puzzle_repo().list_visible();
    s.require(listed.size() >= 5, "fixture missing populated scoped puzzle bank");
    touch_box(s, "##puzzle_back_lobby"); touch_box(s, "##puzzle_settings");
    auto* grid = s.window("##puzzle_grid_scroll");
    s.require(grid->ScrollMax.y > 0, "populated puzzle grid has no vertical scroll extent");
    const auto first_key = "##puzzle_lvl_" + listed[0]->id;
    const auto first = s.item(first_key, "##puzzle_grid_scroll");
    if (s.phone() || s.tablet_portrait()) {
        const std::size_t next_row = s.phone() ? 1 : 2;
        const auto next = s.item("##puzzle_lvl_" + listed[next_row]->id, "##puzzle_grid_scroll");
        s.expect(next.rect.Min.y >= first.rect.Max.y, "puzzle grid exceeds allowed columns");
    }
    if (s.touch()) {
        const auto start = s.reach(first_key, "##puzzle_grid_scroll").rect.GetCenter();
        const float before = grid->Scroll.y;
        s.drag(start, {start.x, start.y - 25}, {start.x, start.y - 65});
        s.require(s.app.scene() == AppScene::PuzzleBank && grid->Scroll.y > before + 10, "touch drag did not scroll or accidentally opened a level");
    }
    s.click(first_key, "##puzzle_grid_scroll");
    s.require(s.app.is_curated_puzzle_active() && s.app.current_scenario().curated_puzzle_id == listed[0]->id,
              "level card did not start the selected puzzle");
    s.inspect("##puzzle_stage_card");
    s.click("##puzzle_focus_toggle", "##puzzle_stage_card");
    s.require(s.app.puzzle_focus_hint, "focus hint did not toggle");
    const auto tiles = s.app.current_scenario().self_hand.to_sorted_tiles();
    s.require(tiles.size() == 14 && !listed[0]->best_tiles.empty(), "curated hand missing its 14 tiles or answer");
    const auto i = std::find(tiles.begin(), tiles.end(), listed[0]->best_tiles.front());
    s.require(i != tiles.end(), "best discard not present in curated hand");
    const auto tile_key = "hand_" + std::to_string(i - tiles.begin());
    s.click(tile_key, "##table_stage");
    if (s.touch()) {
        s.require(!s.app.has_revealed() && s.app.selected_hand_tile == *i, "first touch did not merely select curated tile");
        s.click(tile_key, "##table_stage");
    }
    s.require(s.app.has_revealed() && s.app.puzzle_repo().get_progress(listed[0]->id).passed, "correct on-screen solution did not pass the level");
    s.inspect("##coach_drawer", 12);
    s.require(s.find_window("##puzzle_note_card") != nullptr, "curated answer missing explanation panel");
}

void custom_builder(Screen& s) {
    s.app.set_scene(AppScene::CustomBuilder);
    s.inspect("##custom_card");
    touch_box(s, "##back_custom"); touch_box(s, "##cfg_custom");
    s.click("###custom_clear", "##custom_card");
    s.require(!s.find("cust_prev_0"), "clear left a preview tile");
    s.click("###custom_add", "##custom_card");
    std::vector<ImRect> tiles;
    for (int i = 0; i < 27; ++i) {
        const auto k = "cb_pick_" + std::to_string(i);
        touch_box(s, k, "##custom_card");
        const auto rect = s.item(k, "##custom_card").rect;
        for (const auto other : tiles) s.expect(!other.Overlaps(rect), k + " overlaps another picker tile", describe(rect));
        tiles.push_back(rect);
    }
    for (int i : {0, 1, 2, 3, 8, 8, 17}) s.click("cb_pick_" + std::to_string(i), "##custom_card");
    s.require(s.find("cust_prev_6") && !s.find("cust_prev_7"), "seven taps did not create exactly seven tiles");
    s.click("###custom_remove", "##custom_card"); s.click("cb_pick_8", "##custom_card");
    s.require(s.find("cust_prev_5") && !s.find("cust_prev_6"), "delete mode did not remove one duplicate");
    s.click("cust_prev_0", "##custom_card");
    s.require(s.find("cust_prev_4") && !s.find("cust_prev_5"), "tap on preview tile did not delete one tile");
    s.click("载入牌桌开始复盘", "##custom_card");
    const auto& sc = s.app.current_scenario();
    s.require(s.app.scene() == AppScene::MatchTable && sc.mode == DrillMode::CustomReview && sc.self_hand.total_concealed() == 5 &&
              sc.self_hand.counts[0] == 0 && sc.self_hand.counts[8] == 1 && sc.self_hand.counts[17] == 1, "imported hand differs from tapped edits");
}

void audit(Screen& s) {
    s.app.set_scene(AppScene::TableAudit);
    s.inspect("##audit_card");
    s.require(!s.app.audit_rows().empty(), "empty audit fixture");
    touch_box(s, "##back_audit"); touch_box(s, "##cfg_audit");
    if (s.view.kind != ViewportClass::ExpandedDesktop) {
        const auto row = s.item("##audit_row_0"), next = s.item("##audit_row_1");
        s.expect(next.rect.Min.y >= row.rect.Max.y, "compact audit is not a single stream of cards");
        s.click("##audit_row_0", "##audit_card"); s.inspect("##audit_detail_0");
        const auto text = s.frame(true);
        s.expect(text.find(s.app.audit_rows().front().source_file) != text.npos, "expanded evidence is not from selected row");
        s.settle(); s.click("##audit_row_0", "##audit_card");
        s.require(!s.find_window("##audit_detail_0"), "audit row did not collapse");
    } else {
        const ImGuiID id = ImHashStr("##audit_tbl", 0, s.window("##audit_card")->ID);
        const auto* table = ImGui::GetCurrentContext()->Tables.GetByKey(id);
        s.require(table && table->LastFrameActive == ImGui::GetFrameCount() && table->ColumnsCount == 6 &&
                  table->CurrentRow >= 1, "expanded audit missing populated six-column table");
    }
}

// Geometry is sampled from submitted widgets, not from duplicating the layout's formulas.
void hand_geometry(Screen& s) {
    const auto stage = s.window("##table_stage")->InnerRect;
    std::array<ImRect, 14> slots;
    for (int i = 0; i < 14; ++i) {
        const auto key = i == 13 ? std::string("hand_drawn") : "hand_" + std::to_string(i);
        const auto w = s.item(key, "##table_stage");
        slots[i] = w.rect;
        s.expect(w.rect.Min.x >= stage.Min.x && w.rect.Max.x <= stage.Max.x + tolerance &&
                 w.rect.Min.y >= stage.Min.y && w.rect.Max.y <= stage.Max.y + tolerance && w.clip.Contains(w.rect.GetCenter()),
                 key + " clipped hand tile", describe(w.rect) + " stage " + describe(stage));
        if (s.phone() || s.tablet_portrait() || s.view.kind == ViewportClass::ExpandedDesktop) touch_box(s, key);
        for (int j = 0; j < i; ++j) s.expect(!slots[j].Overlaps(slots[i]), key + " hand hit boxes overlap", describe(w.rect));
        const int first_in_row = s.phone() && i >= 7 ? 7 : 0;
        s.expect(near(w.rect.Min.y, slots[first_in_row].Min.y), key + " in unexpected hand row", describe(w.rect));
        if (i > first_in_row) s.expect(w.rect.Min.x >= slots[i-1].Max.x, key + " hand order reversed");
    }
    if (s.phone()) s.expect(slots[7].Min.y >= slots[0].Max.y, "no independent second row of seven");
    if (s.tablet_portrait()) {
        std::vector<ImRect> panels;
        for (const char* id : {"##opp_left", "##opp_across", "##opp_right", "##self_river", "##compass"}) {
            const auto r = s.window(id)->Rect();
            for (const auto previous : panels) s.expect(!r.Overlaps(previous), std::string(id) + " overlaps another river/compass", describe(r));
            for (const auto hand : slots) s.expect(!r.Overlaps(hand), std::string(id) + " overlaps hand", describe(r));
            panels.push_back(r);
        }
    }
}

void drawer_geometry(Screen& s) {
    const auto stage = s.window("##table_stage")->Rect();
    const auto panel = s.window("##review_panel")->Rect();
    const auto body = s.window("##coach_drawer")->Rect();
    const auto safe = s.safe_rect();
    const auto back = s.item("###review_back_to_question", "##review_panel");
    s.expect(back.clip.Contains(back.rect.GetCenter()) && back.rect.Max.y <= body.Min.y,
             "return control must stay above the scrollable body");
    touch_box(s, "###review_back_to_question", "##review_panel");
    if (s.phone() || s.tablet_portrait()) {
        const float fraction = s.tablet_portrait() ? 0.46f : 0.58f;
        s.expect(near(panel.GetHeight(), safe.GetHeight() * fraction, 3) && near(panel.Max.y, safe.Max.y) &&
                 near(panel.GetWidth(), safe.GetWidth()) && near(stage.GetWidth(), safe.GetWidth()),
                 "bottom review does not preserve stage width / requested height", describe(stage) + " sheet " + describe(panel));
    } else if (s.landscape_phone()) {
        s.expect(near(stage.GetWidth(), safe.GetWidth()) && panel.GetWidth() >= 340.0f &&
                 near(panel.GetWidth(), safe.GetWidth() * 0.52f, 3) && near(panel.Max.x, safe.Max.x) && stage.Overlaps(panel),
                 "landscape coach should cover, not squeeze, table", describe(stage) + " overlay " + describe(panel));
    } else {
        s.expect(near(stage.Max.x, panel.Min.x, 2) && near(panel.Max.x, safe.Max.x) && near(panel.GetHeight(), safe.GetHeight(), 2) &&
                 stage.GetWidth() > panel.GetWidth() && panel.GetWidth() > safe.GetWidth() * 0.25f,
                 "expanded table/coach are not usable adjacent columns", describe(stage) + " panel " + describe(panel));
    }
    s.expect(body.Min.y >= panel.Min.y && body.Max.y <= panel.Max.y + tolerance, "coach body is outside panel", describe(body));
}

// No palette or screenshot golden: the vector range between two hand widgets is actual
// painted tile geometry. Holding a mouse over the first must lift it without moving its hit box.
float painted_top(Screen& s) {
    const auto first = s.item("hand_0", "##table_stage"), second = s.item("hand_1", "##table_stage");
    const auto& vertices = first.window->DrawList->VtxBuffer;
    s.require(first.first_vertex >= 0 && second.first_vertex > first.first_vertex && second.first_vertex <= vertices.Size,
              "cannot identify painted first tile");
    float top = std::numeric_limits<float>::max();
    for (int i = first.first_vertex; i < second.first_vertex; ++i) top = std::min(top, vertices[i].pos.y);
    return top;
}

void answer(Screen& s, DrillMode mode) {
    constexpr auto stage = "##table_stage";
    const auto tiles = s.app.current_scenario().self_hand.to_sorted_tiles();
    if (mode == DrillMode::Dingque) {
        s.click(s.label_containing("缺万", stage), stage);
        s.require(s.app.current_review().user_void_choice == Suit::Wan, "dingque button submitted wrong suit");
    } else if (mode == DrillMode::SwapThree) {
        const auto suit = std::find_if(tiles.begin(), tiles.end(), [&](TileId t) { return s.app.current_scenario().self_hand.count_suit(tile_suit(t)) >= 3; });
        s.require(suit != tiles.end(), "swap fixture has no three of one suit");
        std::vector<TileId> chosen;
        for (std::size_t i = 0; i < tiles.size() && chosen.size() < 3; ++i) {
            if (tile_suit(tiles[i]) != tile_suit(*suit)) continue;
            s.click("sw3_t_" + std::to_string(i), stage);
            chosen.push_back(tiles[i]);
        }
        s.require(s.app.swap_selected_indices.size() == 3, "could not tap three same-suit tiles");
        s.click(s.label_containing("确认换出", stage), stage);
        s.require(std::equal(chosen.begin(), chosen.end(), s.app.current_review().user_swap_tiles.begin()), "swap confirmation lost selected tiles");
    } else if (mode == DrillMode::TenpaiSpeed) {
        for (int t = 0; t < 27; ++t) touch_box(s, "tp_p_" + std::to_string(t), stage);
        s.click("tp_p_8", stage);
        s.require(s.app.tenpai_selected_waits == std::vector<TileId>{8}, "wait picker did not select ninth rank");
        s.click("###tenpai_submit", stage);
    } else if (mode == DrillMode::PengGangDecision) {
        s.click("###meld_" + std::to_string(static_cast<int>(MeldAction::Pass)), stage);
        s.require(s.app.current_review().user_meld_action == MeldAction::Pass, "wrong meld decision submitted");
    } else {
        auto remaining = tiles;
        if (const auto drawn = s.app.current_scenario().self_hand.drawn_tile; is_valid_tile(drawn)) {
            const auto it = std::find(remaining.begin(), remaining.end(), drawn);
            if (it != remaining.end()) remaining.erase(it);
        }
        s.require(!remaining.empty(), "no discardable main tiles");
        auto target = s.reach("hand_0", stage);
        if (mode == DrillMode::RandomMatch) {
            if (s.touch()) {
                const auto center = target.rect.GetCenter();
                // Return inside the very same tile before release. An endpoint-only drag
                // check or a mouse-on-down handler would erroneously select/submit here.
                s.drag(center, {center.x + 17.0f, center.y}, center);
                s.require(!s.app.has_revealed() && s.app.selected_hand_tile == kInvalidTile, "drag-return was treated as a discard tap");
            } else {
                const float before = painted_top(s);
                s.move(target.rect.GetCenter()); s.settle(4);
                s.expect(ImGui::GetCurrentContext()->HoveredId == target.id && painted_top(s) < before - 2.0f,
                         "mouse hover no longer lifts painted hand tile");
            }
        }
        s.click("hand_0", stage);
        if (s.touch()) {
            s.require(!s.app.has_revealed() && s.app.selected_hand_tile == remaining.front(), "first touch did not select only");
            s.click("hand_0", stage);
        }
        s.require(s.app.current_review().user_discard == remaining.front(), "wrong hand tile submitted");
    }
    s.require(s.app.has_revealed(), "action did not reveal review");
}

void start_mode(Screen& s, DrillMode mode) {
    if (mode == DrillMode::CustomReview) {
        ScenarioGenerator generator(284u);
        GenerateOptions opts;
        opts.phase_filter = PhaseFilter::Middle;
        auto sc = generator.generate(*s.app.active_ruleset(), opts);
        s.app.load_custom_scenario(std::move(sc)); // start_drill(CustomReview) would just generate RandomMatch.
    } else {
        s.app.start_drill(mode, PhaseFilter::Middle);
    }
    s.require(s.app.scene() == AppScene::MatchTable && s.app.current_scenario().mode == mode && !s.app.has_revealed(),
              "wrong actual drill or initial state");
}

void drill(Screen& s, DrillMode mode) {
    const auto title = "MatchTable/" + drill_mode_to_zh(mode);
    s.phase(title + "/thinking");
    start_mode(s, mode);
    s.inspect("##table_stage");
    s.expect(s.find_window("##coach_drawer") == nullptr, "review visible before answer");
    if (mode == DrillMode::RandomMatch) hand_geometry(s);
    const int answered = s.app.stats().total_answered;
    answer(s, mode);
    s.phase(title + "/revealed");
    s.inspect("##coach_drawer", 14);
    s.expect(s.app.stats().total_answered == answered + 1, "answer submitted more than once");
    drawer_geometry(s);
    s.require(s.find_window("##verdict_card") != nullptr && !s.app.current_review().verdict_title.empty(), "review has no verdict");
}

void rivers_and_pause(Screen& s) {
    start_mode(s, DrillMode::RandomMatch);
    s.inspect("##table_stage");
    touch_box(s, "##hud_back"); touch_box(s, "##hud_menu");
    s.click("##hud_menu", "##table_stage");
    const auto& ov = ui::ui_state_for(s.app).overlays;
    s.require(ov.pause_menu_open, "table menu did not pause");
    s.inspect("##pause_card"); s.click("###resume_training", "##pause_card");
    s.require(!ov.pause_menu_open && !s.app.has_revealed(), "resume changed current round");
    if (s.touch()) {
        s.phase("MatchTable/river history");
        const auto& river = s.app.current_scenario().opponents[0].discards;
        s.require(!river.empty(), "fixture requires a river with previous turns");
        s.click("##river_open", "##opp_right");
        s.inspect("##river_turns");
        const auto log = s.frame(true);
        for (const auto& turn : river) {
            s.expect(log.find(tile_to_zh(turn.tile)) != log.npos && log.find(turn.is_tsumogiri ? "摸切" : "手切") != log.npos,
                     "opened river missing turn detail " + std::to_string(turn.turn));
        }
        s.settle(); s.click("###river_close", "##river_detail");
        s.require(!s.find_window("##river_detail") && !s.app.has_revealed(), "river detail did not close safely");
    }
}

void review_actions(Screen& s) {
    // Deliberately varied, full hand; no shuffled hand need happen to have two specific
    // candidates, a populated ukeire list, or enough rows for the expand/collapse check.
    TableScenario sample;
    const auto parsed = parse_hand("123456789m 22468p");
    s.require(parsed && parsed->total_concealed() == 14, "invalid fixed candidate fixture");
    sample.self_hand = *parsed;
    sample.self_hand.drawn_tile = make_tile(Suit::Tong, 8);
    sample.self_void_suit = Suit::Tiao;
    sample.id = "candidate_link";
    sample.title = "手牌复盘";
    for (std::size_t i = 0; i < sample.opponents.size(); ++i) {
        auto& opp = sample.opponents[i];
        opp.seat = static_cast<int>(i) + 1;
        opp.name = std::array{"下家", "对家", "上家"}[i];
        opp.discards = {{make_tile(Suit::Tiao, opp.seat), 1, false}, {make_tile(Suit::Tong, opp.seat + 5), 2, true}};
    }
    s.app.load_custom_scenario(std::move(sample)); s.settle(); answer(s, DrillMode::CustomReview);
    s.inspect("##coach_drawer", 14); drawer_geometry(s);
    const auto generation = s.app.round_generation();
    const auto check_background_tap = [&](ImVec2 backdrop, bool should_close) {
        const auto over_panel = s.item("###review_back_to_question", "##review_panel").rect.GetCenter();
        s.drag(backdrop, {backdrop.x + 20.0f, backdrop.y}, backdrop);
        s.require(s.find_window("##coach_drawer") != nullptr, "dragging across the table closed the review");
        s.drag(backdrop, {backdrop.x + 14.0f, backdrop.y}, over_panel);
        s.require(s.find_window("##coach_drawer") != nullptr, "releasing a table press on the review activated its return button");
        s.click_at(backdrop);
        s.require((s.find_window("##coach_drawer") == nullptr) == should_close && s.app.has_revealed(),
                  "table backdrop behavior did not match the presentation");
        if (should_close) {
            s.click("###reopen_review", "##table_stage");
            s.inspect("##coach_drawer");
        }
    };
    if (s.phone() || s.tablet_portrait()) {
        const float half_h = s.window("##review_panel")->Size.y;
        s.click("###sheet_expand", "##review_panel"); s.inspect("##coach_drawer");
        s.expect(s.window("##review_panel")->Size.y > half_h + 20.0f, "expanding sheet did not increase reading space");
        if (s.phone()) s.expect(near(s.window("##review_panel")->Size.y, s.safe_rect().GetHeight() * 0.88f, 3), "full review not 88 percent");
        s.click("###review_back_to_question", "##review_panel"); s.inspect("##table_stage");
        s.require(!s.find_window("##review_panel"), "collapse should remove the bottom panel completely");
        s.expect(near(s.window("##table_stage")->Size.y, s.safe_rect().GetHeight()), "collapse did not return full height to the question");
        s.click("###reopen_review", "##table_stage"); s.inspect("##coach_drawer");
        s.expect(near(s.window("##review_panel")->Size.y, half_h, 3), "reopen did not restore half sheet");
        if (s.touch()) {
            const auto handle = s.reach("###review_back_to_question", "##review_panel").rect.GetCenter();
            s.drag(handle, {handle.x, handle.y - 25}, {handle.x, handle.y - 60});
            s.inspect("##coach_drawer");
            s.expect(s.window("##review_panel")->Size.y > half_h + 20, "upward drag on sheet handle did not expand");
            s.click("###sheet_expand", "##review_panel");
            s.inspect("##coach_drawer");
        }
        const auto stage = s.window("##table_stage")->InnerRect;
        check_background_tap({stage.Min.x + 3.0f, stage.GetCenter().y}, true);
    } else {
        const auto stage = s.window("##table_stage")->InnerRect;
        check_background_tap({stage.Min.x + 3.0f, stage.GetCenter().y}, s.landscape_phone());
    }
    const auto& report = s.app.current_review().analysis;
    s.require(report.candidates.size() > 4 && is_valid_tile(report.best_combined_tile), "need an expandable populated review");
    const std::string drawer = "##coach_drawer";
    auto row = [](TileId t) { return "##row_" + std::to_string(t); };
    const auto hidden = std::find_if(report.candidates.begin() + 4, report.candidates.end(), [&](const auto& c) {
        return c.tile != s.app.current_review().user_discard;
    });
    s.require(hidden != report.candidates.end() && !s.find(row(hidden->tile), drawer), "collapsed candidate list still submits every row");
    s.click("###candidate_list_toggle", drawer); s.settle();
    s.require(s.find(row(hidden->tile), drawer) != nullptr, "expand did not expose the remaining candidates");
    s.click("###candidate_list_toggle", drawer); s.settle();
    s.require(!s.find(row(hidden->tile), drawer), "collapse did not remove expanded-only candidate");
    const auto pinned = std::find_if(report.candidates.begin(), report.candidates.begin() + 4, [&](const auto& c) {
        return c.tile != report.best_combined_tile && !c.ukeire.tiles.empty();
    });
    s.require(pinned != report.candidates.begin() + 4, "fixture lacks a non-default, inspectable candidate");
    const auto& chosen = *pinned;
    const TileId tile = chosen.tile, best = report.best_combined_tile;
    s.require(tile != best, "pin test must not merely pin default best");
    if (s.touch()) touch_box(s, row(tile), drawer);
    s.click(row(tile), drawer);
    s.move({-10.0f, -10.0f}); s.settle(3);
    s.require(s.app.selected_candidate_tile == tile && s.app.hovered_candidate_tile == kInvalidTile && s.app.preview_candidate_tile() == tile,
              "tapped candidate did not stay pinned independently of hover");
    const bool desktop_split_hover = !s.touch() && near(s.window("##table_stage")->Rect().Max.x, s.window("##review_panel")->Rect().Min.x, 2.0f);
    if (desktop_split_hover) {
        s.require(!s.find_window("##candidate_detail"), "desktop split must omit bottom candidate detail card");
        const auto pinned_row = s.reach(row(tile), drawer);
        s.move(pinned_row.rect.GetCenter());
        const auto tip_log = s.frame(true);
        s.expect(tip_log.find("打 " + tile_to_zh(tile)) != tip_log.npos, "desktop hover missing candidate tooltip");
        s.expect(tip_log.find("打 " + tile_to_zh(best)) == tip_log.npos, "desktop hover stacked two candidate tooltips");
        if (!chosen.value_detail.empty()) s.expect(tip_log.find(chosen.value_detail) != tip_log.npos, "tooltip missing valuation");
        if (!chosen.safety_note.empty()) s.expect(tip_log.find(chosen.safety_note) != tip_log.npos, "tooltip missing safety evidence");
        s.move({-10.0f, -10.0f}); s.settle(3);
    } else {
        auto* detail = s.window("##candidate_detail");
        ImGui::ScrollToRectEx(detail->ParentWindow, detail->Rect(), ImGuiScrollFlags_KeepVisibleEdgeY);
        s.inspect("##candidate_detail");
        const auto log = s.frame(true);
        const auto count = std::to_string(chosen.ukeire.ukeire_kinds) + "门/" + std::to_string(chosen.ukeire.remaining_count) + "张";
        s.expect(log.find("打 " + tile_to_zh(tile) + " · 有效进张 " + count) != log.npos, "pinned row did not render its engine-calculated ukeire");
        if (!chosen.value_detail.empty()) s.expect(log.find(chosen.value_detail) != log.npos, "missing in-line valuation of the pinned candidate");
        if (!chosen.safety_note.empty()) s.expect(log.find(chosen.safety_note) != log.npos, "missing in-line safety evidence of the pinned candidate");
        s.settle(3);
    }
    if (!s.touch()) {
        const auto other = s.reach(row(best), drawer);
        s.move(other.rect.GetCenter()); s.settle(2);
        s.require(s.app.hovered_candidate_tile == best && s.app.preview_candidate_tile() == best && s.app.selected_candidate_tile == tile,
                  "desktop hover did not override pin temporarily");
        s.move({-10.0f, -10.0f}); s.settle(2);
        s.require(s.app.preview_candidate_tile() == tile, "mouse leaving row lost pin");
    }
    auto* reader = s.window(drawer);
    const float reading_scroll = std::floor(std::min(120.0f, reader->ScrollMax.y));
    s.require(reading_scroll > 0.0f, "fixture cannot verify reading position");
    ImGui::SetScrollY(reader, reading_scroll);
    s.settle();
    const auto fixed_back = s.item("###review_back_to_question", "##review_panel");
    s.require(fixed_back.clip.Contains(fixed_back.rect.GetCenter()) && fixed_back.rect.Max.y <= reader->Pos.y,
              "the return button scrolled out with the review");
    const int attempts = s.app.stats().total_answered;
    const auto user_discard = s.app.current_review().user_discard;
    s.click_at(fixed_back.rect.GetCenter());
    s.inspect("##table_stage");
    s.require(!s.find_window("##review_panel") && !s.find_window(drawer), "return left a review panel active");
    s.expect(near(s.window("##table_stage")->Size.x, s.safe_rect().GetWidth()) &&
             near(s.window("##table_stage")->Size.y, s.safe_rect().GetHeight()), "question did not regain the whole stage");
    s.require(!s.find("hand_0"), "answered hand tile is still interactive");
    s.click_at({s.safe_rect().GetCenter().x, s.safe_rect().Max.y - 105.0f});
    s.require(!s.find_window("##review_panel") && s.app.has_revealed() && s.app.round_generation() == generation &&
              s.app.current_review().user_discard == user_discard && s.app.stats().total_answered == attempts &&
              s.app.selected_candidate_tile == tile && s.app.preview_candidate_tile() == tile,
              "returning or tapping the reviewed hand changed the active round");
    const auto table_text = s.frame(true);
    s.expect(table_text.find("切 " + tile_to_zh(tile) + " · 进张") != table_text.npos, "returning hid the pinned wait preview");
    s.click("###reopen_review", "##table_stage"); s.inspect(drawer, 14);
    s.expect(near(s.window(drawer)->Scroll.y, reading_scroll, 2), "reopening lost its reading position");
    s.require(s.app.selected_candidate_tile == tile, "reopening lost the pinned candidate");
    s.require(ui::close_table_review(s.app), "Escape did not handle the visible review");
    s.settle();
    s.require(!s.find_window(drawer) && !ui::close_table_review(s.app), "Escape should fall through when the review is already closed");
    s.click("###reopen_review", "##table_stage");
    s.inspect(drawer);
    s.expect(near(s.window(drawer)->Scroll.y, reading_scroll, 2), "closing with Escape lost its reading position");
    s.click(row(tile), drawer); s.move({-10.0f, -10.0f}); s.settle(3);
    s.require(s.app.selected_candidate_tile == kInvalidTile && s.app.preview_candidate_tile() == best && !s.find_window("##candidate_detail"),
              "a second tap did not restore default preview");
    s.click(row(tile), drawer); // A pin MUST be cleared by the next question even if IDs/tiles repeat.
    if (s.view.kind == ViewportClass::ExpandedDesktop) s.click("###table_next", "##table_stage");
    else s.click("###sheet_next", "##review_panel");
    s.settle();
    s.require(s.app.round_generation() > generation && !s.app.has_revealed() && s.app.selected_hand_tile == kInvalidTile &&
              s.app.selected_candidate_tile == kInvalidTile && s.app.hovered_candidate_tile == kInvalidTile && s.app.preview_candidate_tile() == kInvalidTile,
              "next question carried review or input state forward");
}

void rotation(Screen& s) {
    start_mode(s, DrillMode::CustomReview); s.settle();
    const auto gen = s.app.round_generation();
    const ui::SafeInsets insets{24, 20, 8, 10};
    for (int i = 0; i < 5; ++i) {
        s.resize(i % 2 == 0 ? views[2] : views[0], insets);
        s.inspect("##table_stage"); hand_geometry(s);
        s.expect(s.app.round_generation() == gen && !s.app.has_revealed(), "rotation reset or submitted round");
    }
    answer(s, DrillMode::CustomReview);
    s.inspect("##coach_drawer", 14); drawer_geometry(s);
    for (const auto target : {views[0], views[5], views[2]}) {
        s.resize(target, insets);
        s.inspect("##coach_drawer", 14); drawer_geometry(s);
        s.expect(s.app.round_generation() == gen && s.app.has_revealed(), "changing viewport/input lost review");
    }
    auto* reader = s.window("##coach_drawer");
    const float reading_scroll = std::floor(std::min(120.0f, reader->ScrollMax.y));
    s.require(reading_scroll > 0.0f, "rotation fixture cannot verify reading position");
    ImGui::SetScrollY(reader, reading_scroll);
    s.settle();
    s.click("###review_back_to_question", "##review_panel");
    const auto& candidates = s.app.current_review().analysis.candidates;
    s.require(!candidates.empty(), "rotation fixture missing candidates");
    const auto pinned = candidates.front().tile;
    s.app.selected_candidate_tile = pinned;
    for (const auto target : {views[0], views[4], views[2], views[5]}) {
        s.resize(target, insets);
        s.inspect("##table_stage");
        s.require(!s.find_window("##review_panel") && s.find("###reopen_review", "##table_stage") &&
                  s.app.selected_candidate_tile == pinned && s.app.round_generation() == gen,
                  "rotating or resizing reopened the review or lost the pin");
    }
    s.click("###reopen_review", "##table_stage"); s.inspect("##coach_drawer", 14);
    reader = s.window("##coach_drawer");
    s.expect(near(reader->Scroll.y, std::min(reading_scroll, reader->ScrollMax.y), 2), "resizing while closed lost its reading position");
    s.require(s.app.selected_candidate_tile == pinned, "pin did not survive reopening in another layout");
    s.app.next_puzzle(); s.inspect("##table_stage");
    s.require(s.app.selected_candidate_tile == kInvalidTile && !s.app.has_revealed() && !s.find_window("##review_panel"),
              "next question did not reset the review state");
    answer(s, DrillMode::RandomMatch); s.inspect("##coach_drawer", 14);
}

void matrix(View view, ui::FontProfile profile = ui::FontProfile::Desktop) {
    Screen screen(view, profile);
    screen.run("HomeLobby", [&] { lobby(screen); });
    screen.run("Settings", [&] { settings(screen); });
    screen.run("Ruleset", [&] { rules(screen); });
    screen.run("MemoryDojo/guide and flashcards", [&] { dojo(screen); });
    screen.run("PuzzleBank/curated level", [&] { puzzle_bank(screen); });
    screen.run("CustomBuilder", [&] { custom_builder(screen); });
    screen.run("TableAudit", [&] { audit(screen); });
    screen.run("Pause menu", [&] { rivers_and_pause(screen); });
    // The rules catalog enumerates all eight actual speciality modes, so newly registered
    // drills cannot silently disappear from the matrix; add the regular match and real custom entry path.
    if (screen.app.active_ruleset()->id() != "sichuan") screen.app.switch_ruleset("sichuan");
    auto drills = screen.app.active_ruleset()->supported_drills();
    drills.push_back({DrillMode::RandomMatch, {}, {}}); drills.push_back({DrillMode::CustomReview, {}, {}});
    for (const auto& d : drills) screen.run("MatchTable", [&] { drill(screen, d.mode); });
    screen.run("MatchTable/review actions and candidate link", [&] { review_actions(screen); });
    if (view.width == views[0].width) screen.run("Rotate with safe insets", [&] { rotation(screen); });
    screen.finish();
}

} // namespace

MT_TEST(mobile_ui_phone_portrait_standard) {
    const auto safe = LayoutContext::from_viewport({120, 80}, {1170, 1278}, 3.0f, {24, 20, 8, 10}, PointerMode::Touch);
    MT_ASSERT(safe.viewport == ViewportClass::CompactPortrait);
    MT_ASSERT_EQ(safe.safe_origin().x, 144.0f);
    MT_ASSERT_EQ(safe.safe_origin().y, 152.0f);
    MT_ASSERT_EQ(safe.safe_size().x, 1116.0f);
    MT_ASSERT_EQ(safe.safe_size().y, 1146.0f);
    MT_ASSERT_EQ(safe.min_tap_target(), 132.0f);
    matrix(views[0]);
}
MT_TEST(mobile_ui_phone_portrait_high_zoom) { matrix(views[1]); }
MT_TEST(mobile_ui_phone_portrait_high_zoom_bundled_fonts) { matrix(views[1], ui::FontProfile::Mobile4096); }
MT_TEST(mobile_ui_phone_landscape) { matrix(views[2]); }
MT_TEST(mobile_ui_tablet_portrait) { matrix(views[3]); }
MT_TEST(mobile_ui_tablet_landscape) { matrix(views[4]); }
MT_TEST(narrow_fullscreen_review_has_fixed_return_to_question_for_mouse_and_touch) {
    for (const auto pointer : {PointerMode::Mouse, PointerMode::Touch}) {
        Screen s({"ShortNarrowReview", 590, 418, 1.25f, pointer, ViewportClass::CompactPortrait});
        s.phase(pointer == PointerMode::Mouse ? "review via mouse" : "review via touch");
        s.app.start_puzzle_level("");
        const auto hand = s.app.current_scenario().self_hand.to_sorted_tiles();
        s.require(s.app.scene() == AppScene::MatchTable && s.app.is_curated_puzzle_active() && !hand.empty(),
                  "failed to start the curated puzzle fixture");
        const auto answer = hand.front();
        s.app.submit_discard(answer);
        s.require(s.app.has_revealed(), "failed to reveal the puzzle fixture");
        const auto round = s.app.round_generation();
        const auto attempts = s.app.stats().total_answered;
        const auto puzzle = s.app.current_scenario().curated_puzzle_id;
        s.inspect("##coach_drawer");
        const auto overlay = s.window("##review_panel")->Rect();
        const auto safe = s.safe_rect();
        s.require(near(overlay.Min.x, safe.Min.x) && near(overlay.Max.x, safe.Max.x) && !s.find_window("##table_stage"),
                  "the review-only view must not leave a truncated question pane");
        auto* drawer = s.window("##coach_drawer");
        ImGui::SetScrollY(drawer, drawer->ScrollMax.y);
        s.settle();
        const float reading_scroll = drawer->Scroll.y;
        s.require(reading_scroll > 100.0f, "fixture did not scroll the review");
        const auto back = s.item("###review_back_to_question", "##review_panel");
        s.require(back.clip.Contains(back.rect.GetCenter()) && back.rect.Max.y <= drawer->Pos.y,
                  "return action must remain visible above the scrolled body");
        s.click_at(back.rect.GetCenter());
        s.require(!s.find_window("##coach_drawer"), "return action left the review on screen");
        s.require(s.app.has_revealed() && s.app.round_generation() == round && s.app.current_scenario().curated_puzzle_id == puzzle &&
                  s.app.stats().total_answered == attempts && s.app.current_review().user_discard == answer,
                  "returning changed the answer or moved to a different question");
        const auto reopen = s.item("###reopen_review", "##table_stage");
        s.require(reopen.clip.Contains(reopen.rect.GetCenter()), "reopen action isn't visible on the question");
        s.click("###reopen_review", "##table_stage");
        s.inspect("##coach_drawer");
        const float restored_scroll = s.window("##coach_drawer")->Scroll.y;
        s.expect(near(restored_scroll, reading_scroll), "review did not keep its reading position",
                 std::to_string(restored_scroll) + " vs " + std::to_string(reading_scroll));
        s.require(ui::close_table_review(s.app), "Escape should close the active review");
        s.settle();
        s.require(!s.find_window("##coach_drawer") && !ui::close_table_review(s.app), "closing twice should leave normal shortcuts available");
        s.finish();
    }
}

MT_TEST(mobile_ui_desktop_mouse_regression) { matrix(views[5]); }

MT_TEST(stealth_theme_layout_and_tiles_without_overflow) {
    for (const auto& view : {views[1], views[5]}) {
        for (const auto tile_style : {StealthTileStyle::MinimalGraphic, StealthTileStyle::PlainChinese}) {
            Screen s(view);
            s.app.config().theme_id = "stealth";
            s.app.config().stealth.tone_mode = StealthToneMode::Auto;
            s.app.config().stealth.tile_style = tile_style;
            ui::set_system_dark_mode(tile_style == StealthTileStyle::MinimalGraphic);
            ui::apply_stealth_config(s.app.config().stealth);
            ui::set_theme("stealth");

            s.run("StealthLobby", [&] {
                s.app.set_scene(AppScene::HomeLobby);
                s.inspect("##lobby_scroll");
            });
            s.run("StealthMatchTable", [&] {
                s.app.start_drill(DrillMode::RandomMatch, PhaseFilter::Any, false);
                s.inspect("##table_stage");
            });
            s.run("StealthSettings", [&] {
                s.app.set_scene(AppScene::HomeLobby);
                s.settle();
                s.click("##lobby_settings");
                s.require(ui::ui_state_for(s.app).overlays.settings_open, "settings did not open in stealth theme");
                s.inspect("##settings_content");
                s.item("##stealth_window_title", "##settings_content");
            });
            s.finish();
        }
    }
    ui::set_theme("indigo_night");
}

MT_TEST(review_layout_shows_candidates_and_balanced_proportions) {
    auto reveal_curated_discard = [](Screen& s, bool check_curated = true) {
        s.app.start_puzzle_level("");
        const auto hand = s.app.current_scenario().self_hand.to_sorted_tiles();
        s.require(s.app.scene() == AppScene::MatchTable && (!check_curated || s.app.is_curated_puzzle_active()) && !hand.empty(),
                  "failed to start curated puzzle");
        s.app.submit_discard(hand.front());
        s.require(s.app.has_revealed(), "failed to reveal curated review");
        s.inspect("##coach_drawer", 14);
    };
    auto reveal_drill_discard = [](Screen& s, DrillMode mode, PhaseFilter phase) {
        s.app.start_drill(mode, phase, false);
        auto tiles = s.app.current_scenario().self_hand.to_sorted_tiles();
        if (const auto drawn = s.app.current_scenario().self_hand.drawn_tile; is_valid_tile(drawn)) {
            const auto it = std::find(tiles.begin(), tiles.end(), drawn);
            if (it != tiles.end()) tiles.erase(it);
        }
        s.require(s.app.scene() == AppScene::MatchTable && !tiles.empty(), "failed to start discard drill");
        s.app.submit_discard(tiles.front());
        s.require(s.app.has_revealed(), "failed to reveal drill review");
        s.inspect("##coach_drawer", 14);
    };
    auto expect_visual_ukeire_tray = [](Screen& s, float min_h, const std::string& ctx, bool check_within_stage = false) {
        auto* tray = s.window("##ukeire_tray");
        s.require(tray->DrawList && !tray->DrawList->VtxBuffer.empty(), ctx + ": ukeire tray missing painted tiles");
        s.expect(tray->Size.y >= min_h, ctx + ": ukeire tray collapsed", std::to_string(tray->Size.y));
        if (check_within_stage) {
            const auto stage = s.window("##table_stage")->Rect();
            s.expect(tray->Rect().Max.x <= stage.Max.x + 1.0f, ctx + ": ukeire tray clipped",
                     describe(tray->Rect()) + " stage " + describe(stage));
        }
    };
    auto expect_first_candidate_visible = [](Screen& s, const std::string& ctx) {
        const auto& cands = s.app.current_review().analysis.candidates;
        s.require(!cands.empty(), ctx + ": review missing candidates");
        auto* drawer = s.window("##coach_drawer");
        const auto first_cand = s.item("##row_" + std::to_string(cands.front().tile), "##coach_drawer");
        s.expect(first_cand.rect.Max.y <= drawer->InnerRect.Max.y + 1.0f,
                 ctx + ": first candidate row pushed below fold",
                 describe(first_cand.rect) + " drawer " + describe(drawer->InnerRect));
    };

    // 1. Compact windowed review (524x711, Mouse, CompactPortrait, curated puzzle)
    {
        Screen s({"WindowedCompact", 524, 711, 1.00f, PointerMode::Mouse, ViewportClass::CompactPortrait});
        s.phase("WindowedCompact/curated review");
        reveal_curated_discard(s);
        expect_visual_ukeire_tray(s, 70.0f, "524x711");
        const auto log = s.frame(true);
        s.expect(log.find("切 ") != log.npos && log.find("进张") != log.npos, "ukeire tray missing summary text");
        s.settle();
        expect_first_candidate_visible(s, "compact drawer 524x711");
        s.require(s.find_window("##puzzle_note_card") != nullptr, "curated puzzle note card missing");
        s.finish();
    }

    // 2. Medium desktop window (960x720, Mouse, MediumTablet, curated puzzle)
    {
        Screen s({"DesktopMediumWindow", 960, 720, 1.00f, PointerMode::Mouse, ViewportClass::MediumTablet});
        s.phase("DesktopMediumWindow/curated review");
        reveal_curated_discard(s, false);
        const auto stage = s.window("##table_stage")->Rect();
        const auto panel = s.window("##review_panel")->Rect();
        const auto safe = s.safe_rect();
        s.expect(near(stage.Max.x, panel.Min.x, 2.0f) && near(panel.GetHeight(), safe.GetHeight(), 2.0f),
                 "medium desktop window did not use side-by-side split review",
                 describe(stage) + " vs " + describe(panel));
        s.require(s.find_window("##ukeire_tray") != nullptr, "missing ukeire tray in medium split");
        s.finish();
    }

    // 3. Wide fullscreen desktop (1920x1009, Mouse, ExpandedDesktop, curated puzzle)
    {
        Screen s({"DesktopWideFullscreen", 1920, 1009, 1.00f, PointerMode::Mouse, ViewportClass::ExpandedDesktop});
        s.phase("DesktopWideFullscreen/curated review");
        reveal_curated_discard(s, false);
        const auto stage = s.window("##table_stage")->Rect();
        const auto panel = s.window("##review_panel")->Rect();
        s.expect(panel.GetWidth() >= 700.0f && stage.GetWidth() > panel.GetWidth(),
                 "wide fullscreen split proportions unbalanced",
                 describe(stage) + " vs " + describe(panel));
        const auto card = s.window("##puzzle_stage_card")->Rect();
        const auto tray = s.window("##ukeire_tray")->Rect();
        const auto next_btn = s.item("###table_next", "##table_stage");
        s.expect(near(card.GetWidth(), tray.GetWidth(), 2.0f) && tray.GetWidth() >= 820.0f,
                 "wide fullscreen card and ukeire tray should align cleanly with wide hand",
                 describe(card) + " vs " + describe(tray));
        const float card_gap = tray.Min.y - card.Max.y;
        s.expect(card_gap >= 20.0f && card_gap < 65.0f,
                 "unbalanced vertical gap between puzzle card and ukeire tray",
                 std::to_string(card_gap));
        const float next_gap = next_btn.rect.Min.y - tray.Max.y;
        s.expect(next_gap >= 130.0f && next_gap < 180.0f,
                 "unbalanced vertical gap between ukeire tray, hand tiles, and actions",
                 std::to_string(next_gap));
        s.finish();
    }

    // 4. Short landscape desktop window (800x460, Mouse, CompactLandscape, curated puzzle)
    {
        Screen s({"DesktopShortLandscape", 800, 460, 1.00f, PointerMode::Mouse, ViewportClass::CompactLandscape});
        s.phase("DesktopShortLandscape/curated review");
        reveal_curated_discard(s);
        auto* stage_win = s.window("##table_stage");
        const auto stage = stage_win->Rect();
        const auto panel = s.window("##review_panel")->Rect();
        const auto safe = s.safe_rect();
        s.expect(near(stage.Max.x, panel.Min.x, 2.0f) && near(panel.GetHeight(), safe.GetHeight(), 2.0f),
                 "short desktop window must split side-by-side without covering hand",
                 describe(stage) + " vs " + describe(panel));
        s.expect(std::abs(stage_win->ScrollMax.x) < 1.0f,
                 "short split table stage overflowed horizontally",
                 std::to_string(stage_win->ScrollMax.x));
        expect_visual_ukeire_tray(s, 70.0f, "short split 800x460", true);
        expect_first_candidate_visible(s, "short split 800x460");
        s.finish();
    }

    // 5. Compact windowed specialty drill (540x720, Mouse, CompactPortrait, KoujueChaidada)
    {
        Screen s({"WindowedCompactDrill", 540, 720, 1.00f, PointerMode::Mouse, ViewportClass::CompactPortrait});
        s.phase("WindowedCompactDrill/specialty review");
        reveal_drill_discard(s, DrillMode::KoujueChaidada, PhaseFilter::Opening);
        s.expect(s.window("##table_stage")->ScrollMax.y <= 2.0f,
                 "compact drill hand tiles overflowed stage height behind bottom sheet",
                 std::to_string(s.window("##table_stage")->ScrollMax.y));
        expect_visual_ukeire_tray(s, 70.0f, "compact drill 540x720");
        expect_first_candidate_visible(s, "compact drill 540x720");
        s.finish();
    }

    // 6. Medium landscape desktop window (760x560, Mouse, MediumTablet, RandomMatch)
    {
        Screen s({"DesktopMediumLandscape", 760, 560, 1.00f, PointerMode::Mouse, ViewportClass::MediumTablet});
        s.phase("DesktopMediumLandscape/random match review");
        reveal_drill_discard(s, DrillMode::RandomMatch, PhaseFilter::Middle);
        auto* stage_win = s.window("##table_stage");
        const auto stage = stage_win->Rect();
        const auto panel = s.window("##review_panel")->Rect();
        const auto safe = s.safe_rect();
        s.expect(near(stage.Max.x, panel.Min.x, 2.0f) && near(panel.GetHeight(), safe.GetHeight(), 2.0f),
                 "medium landscape desktop window must split side-by-side",
                 describe(stage) + " vs " + describe(panel));
        s.expect(std::abs(stage_win->ScrollMax.x) < 1.0f && stage_win->ScrollMax.y <= 2.0f,
                 "medium landscape split stage overflowed",
                 std::to_string(stage_win->ScrollMax.x) + "," + std::to_string(stage_win->ScrollMax.y));
        expect_visual_ukeire_tray(s, 70.0f, "medium split 760x560", true);
        expect_first_candidate_visible(s, "medium split 760x560");
        s.finish();
    }

    // 7. Compact windowed non-discard specialty drills (540x720, TenpaiSpeed & SwapThree)
    {
        Screen s({"WindowedCompactSpecialDrills", 540, 720, 1.00f, PointerMode::Mouse, ViewportClass::CompactPortrait});
        s.phase("WindowedCompactSpecialDrills/TenpaiSpeed");
        s.app.start_drill(DrillMode::TenpaiSpeed, PhaseFilter::Opening, false);
        s.app.submit_tenpai_waits({make_tile(Suit::Wan, 1)});
        s.require(s.app.has_revealed(), "failed to reveal TenpaiSpeed review");
        s.inspect("##coach_drawer", 14);
        s.expect(s.window("##table_stage")->ScrollMax.y <= 2.0f,
                 "TenpaiSpeed compact review stage overflowed vertically",
                 std::to_string(s.window("##table_stage")->ScrollMax.y));

        s.phase("WindowedCompactSpecialDrills/SwapThree");
        s.app.start_drill(DrillMode::SwapThree, PhaseFilter::Opening, false);
        const auto tiles = s.app.current_scenario().self_hand.to_sorted_tiles();
        const auto suit_it = std::find_if(tiles.begin(), tiles.end(), [&](TileId t) {
            return s.app.current_scenario().self_hand.count_suit(tile_suit(t)) >= 3;
        });
        s.require(suit_it != tiles.end(), "SwapThree fixture lacks three of a suit");
        std::vector<TileId> chosen;
        for (TileId t : tiles) {
            if (tile_suit(t) == tile_suit(*suit_it)) chosen.push_back(t);
            if (chosen.size() == 3) break;
        }
        s.app.submit_swap_three(chosen);
        s.require(s.app.has_revealed(), "failed to reveal SwapThree review");
        s.inspect("##coach_drawer", 14);
        s.expect(s.window("##table_stage")->ScrollMax.y <= 2.0f,
                 "SwapThree compact review stage overflowed vertically",
                 std::to_string(s.window("##table_stage")->ScrollMax.y));
        s.finish();
    }

    // 8. Short narrow desktop window (640x460, Mouse, CompactLandscape) -> FullPage without covering hand
    {
        Screen s({"DesktopShortNarrowFullPage", 640, 460, 1.00f, PointerMode::Mouse, ViewportClass::CompactLandscape});
        s.phase("DesktopShortNarrowFullPage/no overlap");
        reveal_curated_discard(s, false);
        const auto panel = s.window("##review_panel")->Rect();
        const auto safe = s.safe_rect();
        s.require(!s.find_window("##table_stage"), "narrow short desktop window should use full-page review instead of overlapping hand");
        s.expect(near(panel.Min.x, safe.Min.x) && near(panel.Max.x, safe.Max.x),
                 "full-page desktop review did not use full safe width",
                 describe(panel));
        s.require(s.find("###review_back_to_question", "##review_panel") != nullptr, "missing return button on full-page review");
        s.finish();
    }

    // 9. Very small portrait window (480x600, Mouse, CompactPortrait, KoujueChaidada)
    {
        Screen s({"SmallPortraitNoHandClip", 480, 600, 1.00f, PointerMode::Mouse, ViewportClass::CompactPortrait});
        s.phase("SmallPortraitNoHandClip/compact drill");
        reveal_drill_discard(s, DrillMode::KoujueChaidada, PhaseFilter::Opening);
        s.expect(s.window("##table_stage")->ScrollMax.y <= 2.0f,
                 "small portrait drill stage clipped second row of hand tiles",
                 std::to_string(s.window("##table_stage")->ScrollMax.y));
        expect_first_candidate_visible(s, "small portrait 480x600");
        s.finish();
    }

    // 10. Medium narrow desktop splits cleanly at 640x540 (w > h) and fits BottomSheet cleanly at 620x640 (w <= h)
    {
        Screen s({"MediumCompactSplit640", 640, 540, 1.00f, PointerMode::Mouse, ViewportClass::MediumTablet});
        s.phase("MediumCompactSplit640/drill review");
        reveal_drill_discard(s, DrillMode::KoujueChaidada, PhaseFilter::Opening);
        const auto stage = s.window("##table_stage")->Rect();
        const auto panel = s.window("##review_panel")->Rect();
        s.expect(near(stage.Max.x, panel.Min.x, 2.0f), "640x540 medium landscape desktop should split side-by-side",
                 describe(stage) + " vs " + describe(panel));
        s.expect(s.window("##table_stage")->ScrollMax.y <= 2.0f,
                 "640x540 medium split stage clipped hand tiles",
                 std::to_string(s.window("##table_stage")->ScrollMax.y));
        expect_visual_ukeire_tray(s, 70.0f, "medium split 640x540");
        expect_first_candidate_visible(s, "medium split 640x540");
        s.finish();
    }
    {
        Screen s({"MediumNarrowBottomSheet620", 620, 640, 1.00f, PointerMode::Mouse, ViewportClass::MediumTablet});
        s.phase("MediumNarrowBottomSheet620/drill review");
        reveal_drill_discard(s, DrillMode::KoujueChaidada, PhaseFilter::Opening);
        s.expect(s.window("##table_stage")->ScrollMax.y <= 2.0f,
                 "medium narrow bottom sheet stage clipped hand tiles",
                 std::to_string(s.window("##table_stage")->ScrollMax.y));
        expect_visual_ukeire_tray(s, 70.0f, "medium bottom sheet 620x640");
        expect_first_candidate_visible(s, "medium bottom sheet 620x640");
        s.finish();
    }

    // 11. Short landscape desktop window with review closed (800x440, Mouse, CompactLandscape, curated puzzle)
    {
        Screen s({"DesktopShortReviewClosed", 800, 440, 1.00f, PointerMode::Mouse, ViewportClass::CompactLandscape});
        s.phase("DesktopShortReviewClosed/closed drawer visual ukeire");
        reveal_curated_discard(s, false);
        s.click("###review_back_to_question", "##review_panel");
        s.inspect("##table_stage");
        auto* stage_win = s.window("##table_stage");
        s.expect(stage_win->ScrollMax.y <= 2.0f,
                 "short closed-review pure-hand stage overflowed vertically",
                 std::to_string(stage_win->ScrollMax.y));
        expect_visual_ukeire_tray(s, 70.0f, "short closed-review 800x440");
        s.finish();
    }

    // 12. Very short split desktop window (853x303, Mouse, CompactLandscape, curated puzzle)
    {
        Screen s({"DesktopVeryShortSplit853x303", 853, 303, 1.00f, PointerMode::Mouse, ViewportClass::CompactLandscape});
        s.phase("DesktopVeryShortSplit853x303/visual ukeire");
        reveal_curated_discard(s, false);
        auto* stage_win = s.window("##table_stage");
        const auto stage = stage_win->Rect();
        const auto panel = s.window("##review_panel")->Rect();
        s.expect(near(stage.Max.x, panel.Min.x, 2.0f),
                 "853x303 window should use non-overlapping split",
                 describe(stage) + " vs " + describe(panel));
        s.expect(stage_win->ScrollMax.y <= 2.0f,
                 "853x303 split stage overflowed vertically",
                 std::to_string(stage_win->ScrollMax.y));
        expect_visual_ukeire_tray(s, 70.0f, "very short split 853x303");
        s.finish();
    }

    // 13. Compact short-square desktop window (524x501, Mouse, CompactPortrait, curated puzzle)
    {
        Screen s({"CompactShortSquare524x501", 524, 501, 1.00f, PointerMode::Mouse, ViewportClass::CompactPortrait});
        s.phase("CompactShortSquare524x501/inline visual ukeire");
        reveal_curated_discard(s, false);
        s.expect(s.window("##table_stage")->ScrollMax.y <= 2.0f,
                 "524x501 compact bottom-sheet stage overflowed vertically",
                 std::to_string(s.window("##table_stage")->ScrollMax.y));
        expect_visual_ukeire_tray(s, 46.0f, "short square 524x501");
        expect_first_candidate_visible(s, "short square 524x501");
        s.finish();
    }
}

MT_TEST(bottom_sheet_deduplicates_candidate_wait_tiles_until_expanded) {
    Screen s({"PhoneDedupeWaits", 390, 844, 1.00f, PointerMode::Touch, ViewportClass::CompactPortrait});
    s.app.start_puzzle_level("");
    const auto hand = s.app.current_scenario().self_hand.to_sorted_tiles();
    s.require(s.app.scene() == AppScene::MatchTable && s.app.is_curated_puzzle_active() && !hand.empty(),
              "failed to start curated puzzle");
    s.app.submit_discard(hand.front());
    s.require(s.app.has_revealed(), "failed to reveal curated review");
    s.inspect("##coach_drawer", 14);
    const auto& cands = s.app.current_review().analysis.candidates;
    const TileId best = s.app.current_review().analysis.best_combined_tile;
    const auto it = std::find_if(cands.begin(), cands.end(), [best](const auto& c) { return c.tile == best; });
    s.require(it != cands.end() && !it->ukeire.tiles.empty(), "curated puzzle best candidate lacks ukeire waits");
    const std::string wait_count_token = "x" + std::to_string(it->ukeire.tiles.front().remaining);

    s.click("##row_" + std::to_string(best), "##coach_drawer");
    s.settle();
    auto* tray = s.window("##ukeire_tray");
    s.require(tray->DrawList && !tray->DrawList->VtxBuffer.empty() && tray->Size.y >= 46.0f,
              "stage ukeire tray did not render visual waits");
    auto* detail = s.window("##candidate_detail");
    ImGui::ScrollToRectEx(detail->ParentWindow, detail->Rect(), ImGuiScrollFlags_KeepVisibleEdgeY);
    s.inspect("##candidate_detail");
    const float half_detail_h = detail->Size.y;
    const auto detail_log = s.frame(true);
    s.expect(detail_log.find(wait_count_token) == detail_log.npos,
             "candidate_detail duplicated wait mini-tiles while stage tray already shows them",
             detail_log);
    s.expect(detail_log.find("打 " + tile_to_zh(best) + " · 有效进张") != detail_log.npos,
             "candidate_detail missing summary heading when deduplicating mini-tiles");

    s.click("###sheet_expand", "##review_panel");
    s.settle();
    detail = s.window("##candidate_detail");
    ImGui::ScrollToRectEx(detail->ParentWindow, detail->Rect(), ImGuiScrollFlags_KeepVisibleEdgeY);
    s.inspect("##candidate_detail");
    const float expanded_detail_h = detail->Size.y;
    const auto expanded_log = s.frame(true);
    s.expect(expanded_log.find(wait_count_token) != expanded_log.npos && expanded_detail_h > half_detail_h + 30.0f,
             "candidate_detail did not restore wait mini-tiles when bottom sheet expanded",
             std::to_string(half_detail_h) + " -> " + std::to_string(expanded_detail_h));
    s.finish();
}

MT_TEST(desktop_split_tooltip_no_overlap_and_ukeire_tray_overflow) {
    auto make_many_waits_scenario = []() {
        TableScenario sc;
        sc.mode = DrillMode::CustomReview;
        sc.ruleset_id = "sichuan_blood_battle";
        sc.id = "many_waits";
        sc.title = "多进张测试";
        sc.self_void_suit = Suit::Wan;
        sc.visible_pool.wall_remaining = 46;
        const auto parsed = parse_hand("345799p 12234558s");
        MT_ASSERT(parsed && parsed->total_concealed() == 14);
        sc.self_hand = *parsed;
        sc.self_hand.drawn_tile = make_tile(Suit::Tong, 9);
        return sc;
    };

    // 1. Desktop wide split (1920x1009): non-overlapping table rows, single-row tooltip, and >= 14 wait tiles without cap.
    {
        Screen s({"Desktop15Waits", 1920, 1009, 1.00f, PointerMode::Mouse, ViewportClass::ExpandedDesktop});
        s.app.load_custom_scenario(make_many_waits_scenario());
        s.settle();
        s.app.submit_discard(make_tile(Suit::Tong, 9));
        s.require(s.app.has_revealed(), "failed to reveal 15-wait desktop scenario");
        s.inspect("##coach_drawer", 14);
        const auto& cands = s.app.current_review().analysis.candidates;
        const auto many_it = std::find_if(cands.begin(), cands.end(), [](const auto& c) { return c.ukeire.tiles.size() >= 14; });
        s.require(cands.size() >= 3 && many_it != cands.end(), "fixture did not produce >= 14 ukeire wait kinds");

        const auto row0 = s.reach("##row_" + std::to_string(cands[0].tile), "##coach_drawer");
        const auto row1 = s.reach("##row_" + std::to_string(cands[1].tile), "##coach_drawer");
        s.expect(row0.rect.Max.y <= row1.rect.Min.y + 0.5f,
                 "adjacent desktop table rows overlapped vertically",
                 describe(row0.rect) + " vs " + describe(row1.rect));

        s.move(row0.rect.GetCenter());
        const auto tip0 = s.frame(true);
        s.expect(tip0.find("打 " + tile_to_zh(cands[0].tile)) != tip0.npos &&
                     tip0.find("打 " + tile_to_zh(cands[1].tile)) == tip0.npos,
                 "hovering row 0 showed wrong or stacked candidate tooltip");

        s.move(row1.rect.GetCenter());
        const auto tip1 = s.frame(true);
        s.expect(tip1.find("打 " + tile_to_zh(cands[1].tile)) != tip1.npos &&
                     tip1.find("打 " + tile_to_zh(cands[0].tile)) == tip1.npos,
                 "hovering row 1 showed wrong or stacked candidate tooltip");
        s.move({-10.0f, -10.0f});

        if (!s.find("##row_" + std::to_string(many_it->tile), "##coach_drawer")) {
            s.click("###candidate_list_toggle", "##coach_drawer");
            s.settle();
        }
        s.click("##row_" + std::to_string(many_it->tile), "##coach_drawer");
        s.move({-10.0f, -10.0f});
        s.settle();
        s.require(!s.find_window("##candidate_detail"), "desktop split rendered bottom candidate_detail card");
        auto* tray = s.window("##ukeire_tray");
        s.expect(tray->Size.y >= 70.0f && tray->Rect().GetWidth() >= 760.0f,
                 "wide desktop ukeire tray did not expand to show all 14+ wait tiles");
        s.finish();
    }

    // 2. Narrow phone portrait (390x844, pure-hand stage): truncates wait tiles cleanly with a +N pill inside stage width.
    {
        Screen s({"Phone15WaitsOverflow", 390, 844, 1.00f, PointerMode::Touch, ViewportClass::CompactPortrait});
        auto phone_sc = make_many_waits_scenario();
        phone_sc.pure_hand_mode = true;
        s.app.load_custom_scenario(std::move(phone_sc));
        s.settle();
        s.app.submit_discard(make_tile(Suit::Tong, 9));
        s.require(s.app.has_revealed(), "failed to reveal 15-wait phone scenario");
        s.inspect("##coach_drawer", 14);
        const auto& cands = s.app.current_review().analysis.candidates;
        const auto many_it = std::find_if(cands.begin(), cands.end(), [](const auto& c) { return c.ukeire.tiles.size() >= 14; });
        s.require(many_it != cands.end(), "phone fixture lacked 14+ wait kinds");
        if (!s.find("##row_" + std::to_string(many_it->tile), "##coach_drawer")) {
            s.click("###candidate_list_toggle", "##coach_drawer");
            s.settle();
        }
        s.click("##row_" + std::to_string(many_it->tile), "##coach_drawer");
        s.settle();
        auto* tray = s.window("##ukeire_tray");
        auto* stage = s.window("##table_stage");
        s.expect(tray->Rect().Max.x <= stage->Rect().Max.x + 1.0f && stage->ScrollMax.x == 0.0f,
                 "phone ukeire tray overflowed stage horizontally");
        const auto frame_log = s.frame(true);
        bool saw_plus_badge = false;
        for (int hidden = 1; hidden < static_cast<int>(many_it->ukeire.tiles.size()); ++hidden) {
            if (frame_log.find("+" + std::to_string(hidden)) != frame_log.npos) {
                saw_plus_badge = true;
                break;
            }
        }
        s.expect(saw_plus_badge, "narrow phone ukeire tray did not render +N overflow badge", frame_log);
        s.finish();
    }
}
