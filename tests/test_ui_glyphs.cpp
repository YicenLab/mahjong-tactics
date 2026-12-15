#include "test_framework.hpp"
#include "ui/theme.hpp"

#include <imgui.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool next_utf8_cp(const std::string& s, size_t& i, uint32_t& cp) {
    if (i >= s.size()) return false;
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) {
        cp = c;
        i += 1;
        return true;
    } else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
        cp = ((c & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
        i += 2;
        return true;
    } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
        cp = ((c & 0x0F) << 12) |
             ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6) |
             (static_cast<unsigned char>(s[i + 2]) & 0x3F);
        i += 3;
        return true;
    } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
        cp = ((c & 0x07) << 18) |
             ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12) |
             ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6) |
             (static_cast<unsigned char>(s[i + 3]) & 0x3F);
        i += 4;
        return true;
    }
    i += 1;
    cp = '?';
    return true;
}

std::set<uint32_t> collect_non_ascii_codepoints(
    const std::filesystem::path& dir,
    const std::vector<std::string>& exts) {
    std::set<uint32_t> out;
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) return out;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(dir, ec)) {
        if (ec || !entry.is_regular_file(ec)) continue;
        std::string ext = entry.path().extension().string();
        bool match = false;
        for (const auto& e : exts) {
            if (ext == e) { match = true; break; }
        }
        if (!match) continue;

        auto u8fn = entry.path().filename().u8string();
        std::string fn(reinterpret_cast<const char*>(u8fn.data()), u8fn.size());
        size_t idx = 0;
        uint32_t cp = 0;
        while (next_utf8_cp(fn, idx, cp)) {
            if (cp >= 0x80 && cp != 0xFEFF) out.insert(cp);
        }

        std::ifstream ifs(entry.path(), std::ios::binary);
        if (!ifs.is_open()) continue;
        std::ostringstream oss;
        oss << ifs.rdbuf();
        std::string content = oss.str();
        idx = 0;
        while (next_utf8_cp(content, idx, cp)) {
            if (cp >= 0x80 && cp != 0xFEFF) out.insert(cp);
        }
    }
    return out;
}

void assert_utf8_covered(ImFont* font, const char* font_name, const std::string& text) {
    MT_ASSERT(font != nullptr);
    MT_ASSERT(font->IsLoaded());
    size_t i = 0;
    uint32_t cp = 0;
    while (next_utf8_cp(text, i, cp)) {
        if (cp < 0x20 || cp == 0x7F || cp == 0xFEFF) continue;
        if (font->FindGlyphNoFallback(static_cast<ImWchar>(cp)) == nullptr) {
            std::ostringstream oss;
            oss << "Missing glyph in font [" << font_name << "] U+" << std::hex << cp;
            throw std::runtime_error(oss.str());
        }
    }
}

} // namespace

MT_TEST(ui_font_atlas_zero_missing_glyphs_across_all_sources_and_kb) {
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx);

    const std::filesystem::path src_root = std::filesystem::path(MT_SOURCE_DIR) / "src";
    const std::filesystem::path data_root = std::filesystem::path(MT_SOURCE_DIR) / "data";
    const std::vector<std::filesystem::path> kb_dirs = {
        data_root / "personal_kb",
        data_root / "builtin_kb"
    };

    auto t0 = std::chrono::steady_clock::now();
    // Pass empty scan dirs first to verify CWD-independent built-in coverage of ALL src/ + data/ chars!
    const auto loaded_paths = mt::ui::load_chinese_fonts(1.0f, {}, data_root / "fonts");
    MT_ASSERT(!loaded_paths.regular.empty());
    bool built = ImGui::GetIO().Fonts->Build();
    auto t1 = std::chrono::steady_clock::now();
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

    MT_ASSERT(built);
    MT_ASSERT(ImGui::GetIO().Fonts->TexWidth <= 16384);
    MT_ASSERT(ImGui::GetIO().Fonts->TexHeight <= 16384);
    std::cout << "  [FontAtlas @1.0x] " << ImGui::GetIO().Fonts->TexWidth << "x"
              << ImGui::GetIO().Fonts->TexHeight << " built in " << ms << "ms\n";

    auto& f = mt::ui::fonts();
    MT_ASSERT(f.body && f.bold && f.heading && f.display && f.small && f.tile_large && f.tile_mini);

    // Verify display & tile fonts cover every glyph they render
    assert_utf8_covered(f.display, "display", "雀 理 破 局");
    assert_utf8_covered(f.tile_large, "tile_large", "一二三四五六七八九万筒条缺");
    assert_utf8_covered(f.tile_mini, "tile_mini", "一二三四五六七八九万筒条缺");

    // Verify ZERO missing glyphs across ALL src/**/*.{cpp,hpp,mm}, data/**/*.md, and data/puzzles/**/*.json on ALL 4 UI text fonts!
    auto src_cps = collect_non_ascii_codepoints(src_root, {".cpp", ".hpp", ".mm"});
    auto data_cps = collect_non_ascii_codepoints(data_root, {".md"});
    auto puzzle_cps = collect_non_ascii_codepoints(data_root / "puzzles", {".json"});
    MT_ASSERT(!puzzle_cps.empty());
    std::set<uint32_t> all_cps = src_cps;
    all_cps.insert(data_cps.begin(), data_cps.end());
    all_cps.insert(puzzle_cps.begin(), puzzle_cps.end());
    MT_ASSERT(all_cps.size() > 700);

    ImFont* text_fonts[4] = {f.body, f.bold, f.heading, f.small};
    const char* text_names[4] = {"body", "bold", "heading", "small"};
    for (int k = 0; k < 4; ++k) {
        for (uint32_t cp : all_cps) {
            if (cp > 0xFFFF) continue;
            if (text_fonts[k]->FindGlyphNoFallback(static_cast<ImWchar>(cp)) == nullptr) {
                std::ostringstream oss;
                oss << "Missing glyph in [" << text_names[k] << "] for repo char U+" << std::hex << cp;
                throw std::runtime_error(oss.str());
            }
        }
    }

    // Verify KB & puzzle directories glyph check reports zero missing glyphs
    const std::vector<std::filesystem::path> scan_dirs = {
        data_root / "personal_kb",
        data_root / "builtin_kb",
        data_root / "puzzles"
    };
    MT_ASSERT(!mt::ui::fonts_missing_glyphs_in_dirs(scan_dirs));

    // Verify AI-common GB2312 L1 + L2 vocabulary renders cleanly in body font
    assert_utf8_covered(f.body, "body",
                        "口诀拆搭抽屉模拟综合频率逻辑清晰引擎契约弈瑕疵窘诡啰赌筹≤≥±×÷→←↑↓★");

    ImGui::DestroyContext(ctx);
}

MT_TEST(ui_font_atlas_stays_within_dx11_limit_at_high_dpi_and_max_zoom) {
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx);

    const std::filesystem::path data_root = std::filesystem::path(MT_SOURCE_DIR) / "data";
    const std::vector<std::filesystem::path> kb_dirs = {
        data_root / "personal_kb",
        data_root / "builtin_kb"
    };

    for (float scale : {1.25f, 1.50f, 1.85f, 2.20f}) {
        auto t0 = std::chrono::steady_clock::now();
        const auto loaded_paths = mt::ui::load_chinese_fonts(scale, kb_dirs, data_root / "fonts");
        MT_ASSERT(!loaded_paths.regular.empty());
        bool built = ImGui::GetIO().Fonts->Build();
        auto t1 = std::chrono::steady_clock::now();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

        int tw = ImGui::GetIO().Fonts->TexWidth;
        int th = ImGui::GetIO().Fonts->TexHeight;
        std::cout << "  [FontAtlas @" << scale << "x] " << tw << "x" << th << " built in " << ms << "ms\n";
        MT_ASSERT(built);
        MT_ASSERT(tw <= 16384);
        MT_ASSERT(th <= 16384);
    }

    ImGui::DestroyContext(ctx);
}

MT_TEST(ui_mobile_bundled_chinese_faces_fit_4096_texture_budget) {
    namespace fs = std::filesystem;
    using namespace mt::ui;
    const std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> ctx(ImGui::CreateContext(), ImGui::DestroyContext);
    const fs::path root(MT_SOURCE_DIR);
    const auto font_dir = root / "data/fonts";
    auto chars = collect_non_ascii_codepoints(root / "src", {".cpp", ".hpp"});
    for (const auto& dir : {root / "data/personal_kb", root / "data/builtin_kb", root / "data/puzzles"}) {
        auto from_data = collect_non_ascii_codepoints(dir, {".md", ".json"});
        chars.insert(from_data.begin(), from_data.end());
    }
    for (float scale : {1.0f, 1.25f, 1.45f, 2.20f}) {
        const auto paths = load_chinese_fonts(scale, {}, font_dir, FontProfile::Mobile4096);
        MT_ASSERT(paths.regular == font_dir / "TacticsSansSC-Regular.otf");
        MT_ASSERT(paths.bold == font_dir / "TacticsSansSC-Bold.otf");
        auto* atlas = ImGui::GetIO().Fonts;
        MT_ASSERT(atlas->Build());
        std::cout << "  [MobileFontAtlas @" << scale << "x] " << atlas->TexWidth << "x" << atlas->TexHeight << '\n';
        MT_ASSERT(atlas->TexWidth > 0 && atlas->TexWidth <= 4096);
        MT_ASSERT(atlas->TexHeight > 0 && atlas->TexHeight <= 4096);
        const auto& f = fonts();
        for (const auto& [face, name] : {std::pair{f.body, "mobile body"}, std::pair{f.bold, "mobile bold"},
                                         std::pair{f.heading, "mobile heading"}, std::pair{f.small, "mobile small"}}) {
            MT_ASSERT(face != nullptr && face->IsLoaded());
            for (auto cp : chars) {
                if (cp > 0xFFFF) continue;
                if (!face->FindGlyphNoFallback(static_cast<ImWchar>(cp))) {
                    std::ostringstream out;
                    out << "Missing glyph in [" << name << "] U+" << std::hex << cp;
                    throw std::runtime_error(out.str());
                }
            }
        }
        assert_utf8_covered(f.display, "mobile display", "雀 理 破 局");
        assert_utf8_covered(f.tile_mini, "mobile tiles", "一二三四五六七八九万筒条缺");
    }
}

MT_TEST(ui_mobile_retina_bundled_faces_fit_metal_budget) {
    namespace fs = std::filesystem;
    using namespace mt::ui;
    const std::unique_ptr<ImGuiContext, decltype(&ImGui::DestroyContext)> ctx(ImGui::CreateContext(), ImGui::DestroyContext);
    const fs::path root(MT_SOURCE_DIR);
    const auto font_dir = root / "data/fonts";
    for (float density : {2.0f, 3.0f}) {
        for (float scale : {1.0f, 1.25f, 1.45f}) {
            const auto paths = load_chinese_fonts(scale, {}, font_dir, FontProfile::MobileRetina, density);
            MT_ASSERT(paths.regular == font_dir / "TacticsSansSC-Regular.otf");
            MT_ASSERT(paths.bold == font_dir / "TacticsSansSC-Bold.otf");
            auto* atlas = ImGui::GetIO().Fonts;
            MT_ASSERT(atlas->Build());
            std::cout << "  [MobileRetinaFontAtlas @" << scale << "x d=" << density << "] "
                      << atlas->TexWidth << "x" << atlas->TexHeight << '\n';
            MT_ASSERT(atlas->TexWidth > 0 && atlas->TexWidth <= 8192);
            MT_ASSERT(atlas->TexHeight > 0 && atlas->TexHeight <= 8192);
            unsigned char* alpha8_pixels = nullptr;
            int alpha8_w = 0;
            int alpha8_h = 0;
            atlas->GetTexDataAsAlpha8(&alpha8_pixels, &alpha8_w, &alpha8_h);
            MT_ASSERT(alpha8_pixels != nullptr);
            MT_ASSERT_EQ(alpha8_w, atlas->TexWidth);
            MT_ASSERT_EQ(alpha8_h, atlas->TexHeight);
            const auto& f = fonts();
            MT_ASSERT(f.body != nullptr && f.body->IsLoaded());
            MT_ASSERT(f.body->FontSize == std::round(19.0f * scale));
            if (scale == 1.0f && density == 3.0f) {
                MT_ASSERT(f.body->Sources != nullptr);
                MT_ASSERT(std::abs(f.body->Sources->RasterizerDensity - 3.0f) < 0.01f);
            }
        }
    }
}

MT_TEST(stealth_theme_adapts_dark_light_and_tile_styles) {
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx);

    mt::StealthConfig cfg;
    cfg.tone_mode = mt::StealthToneMode::Auto;
    cfg.tile_style = mt::StealthTileStyle::MinimalGraphic;

    mt::ui::set_system_dark_mode(true);
    mt::ui::apply_stealth_config(cfg);
    mt::ui::set_theme("stealth");
    MT_ASSERT_EQ(mt::ui::current_theme_id(), std::string("stealth"));
    MT_ASSERT(mt::ui::palette().stealth_mode);
    MT_ASSERT(mt::ui::palette().is_dark);
    MT_ASSERT_EQ(static_cast<int>(mt::ui::palette().tile_style), static_cast<int>(mt::ui::TileVisualStyle::StealthMinimal));

    // Switching OS dark mode updates stealth palette live under Auto mode
    mt::ui::set_system_dark_mode(false);
    MT_ASSERT(!mt::ui::palette().is_dark);

    // Explicit Dark/Light override ignores system dark mode
    cfg.tone_mode = mt::StealthToneMode::Dark;
    cfg.tile_style = mt::StealthTileStyle::PlainChinese;
    mt::ui::apply_stealth_config(cfg);
    MT_ASSERT(mt::ui::palette().is_dark);
    MT_ASSERT_EQ(static_cast<int>(mt::ui::palette().tile_style), static_cast<int>(mt::ui::TileVisualStyle::StealthChinese));

    cfg.tone_mode = mt::StealthToneMode::Light;
    mt::ui::apply_stealth_config(cfg);
    MT_ASSERT(!mt::ui::palette().is_dark);

    // Restore default theme for subsequent tests
    mt::ui::set_theme("indigo_night");
    MT_ASSERT(!mt::ui::palette().stealth_mode);
    ImGui::DestroyContext(ctx);
}
