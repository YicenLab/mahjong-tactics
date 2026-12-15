#include "ui/theme.hpp"
#include "ui/theme_internal.hpp"
#include "ui/chinese_glyph_ranges.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace mt::ui {
namespace {

Fonts g_fonts;

std::string path_utf8(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

void add_utf8_text_from_dirs(ImFontGlyphRangesBuilder& builder, const std::vector<std::filesystem::path>& dirs) {
    std::error_code ec;
    for (const auto& dir : dirs) {
        if (dir.empty() || !std::filesystem::exists(dir, ec)) continue;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".md") continue;
            std::string fn = path_utf8(entry.path().filename());
            if (!fn.empty()) builder.AddText(fn.c_str());

            std::ifstream ifs(entry.path(), std::ios::binary);
            if (!ifs.is_open()) continue;
            std::ostringstream oss;
            oss << ifs.rdbuf();
            std::string txt = oss.str();
            if (!txt.empty()) builder.AddText(txt.c_str());
        }
    }
}

bool decode_utf8_next(const std::string& s, size_t& i, uint32_t& cp) {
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

bool font_missing_any_glyph(ImFont* f, const std::string& utf8_text) {
    if (!f || !f->IsLoaded()) return false;
    size_t i = 0;
    uint32_t cp = 0;
    while (decode_utf8_next(utf8_text, i, cp)) {
        if (cp < 0x20 || cp == 0x7F || cp == 0xFEFF) continue; // control / BOM
        if (cp > 0xFFFF) continue; // BMP ImWchar16 limit
        if (f->FindGlyphNoFallback(static_cast<ImWchar>(cp)) == nullptr) {
            return true;
        }
    }
    return false;
}

bool is_font_file(const std::filesystem::path& path) {
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

FontSources bundled_faces(const std::filesystem::path& dir) {
    if (dir.empty()) return {};
    auto regular = dir / "TacticsSansSC-Regular.otf";
    if (!is_font_file(regular)) return {};
    auto bold = dir / "TacticsSansSC-Bold.otf";
    return {regular, is_font_file(bold) ? bold : regular};
}

FontSources system_faces() {
#ifdef _WIN32
    const char* reg_candidates[] = {
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\Deng.ttf",
        "C:\\Windows\\Fonts\\simhei.ttf"
    };
    const char* bold_candidates[] = {
        "C:\\Windows\\Fonts\\msyhbd.ttc",
        "C:\\Windows\\Fonts\\Dengb.ttf",
        "C:\\Windows\\Fonts\\msyh.ttc",
        "C:\\Windows\\Fonts\\simhei.ttf"
    };
#elif defined(__APPLE__)
    const char* reg_candidates[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc"
    };
    const char* bold_candidates[] = {
        "/System/Library/Fonts/PingFang.ttc",
        "/System/Library/Fonts/STHeiti Medium.ttc",
        "/System/Library/Fonts/Hiragino Sans GB.ttc"
    };
#else
    const char* reg_candidates[] = {
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc"
    };
    const char* bold_candidates[] = {
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Bold.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc"
    };
#endif
    FontSources paths;
    for (const char* p : reg_candidates) {
        if (is_font_file(p)) { paths.regular = p; break; }
    }
    if (paths.regular.empty()) return {};
    paths.bold = paths.regular;
    for (const char* p : bold_candidates) {
        if (is_font_file(p)) { paths.bold = p; break; }
    }
    return paths;
}

bool is_mobile_profile(FontProfile profile) {
    return profile == FontProfile::Mobile4096 || profile == FontProfile::MobileRetina;
}

FontSources choose_faces(const std::filesystem::path& dir, FontProfile profile) {
    if (is_mobile_profile(profile)) {
        auto bundled = bundled_faces(dir);
        return bundled.regular.empty() ? system_faces() : bundled;
    }
    auto system = system_faces();
    return system.regular.empty() ? bundled_faces(dir) : system;
}

} // namespace

Fonts& fonts() { return g_fonts; }

bool fonts_missing_glyphs_in_dirs(const std::vector<std::filesystem::path>& dirs) {
    ImFont* check_fonts[4] = {g_fonts.body, g_fonts.bold, g_fonts.heading, g_fonts.small};
    std::error_code ec;
    for (const auto& dir : dirs) {
        if (dir.empty() || !std::filesystem::exists(dir, ec)) continue;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(dir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec) || entry.path().extension() != ".md") continue;
            std::string fn = path_utf8(entry.path().filename());
            std::ifstream ifs(entry.path(), std::ios::binary);
            std::string txt;
            if (ifs.is_open()) {
                std::ostringstream oss;
                oss << ifs.rdbuf();
                txt = oss.str();
            }
            for (ImFont* f : check_fonts) {
                if (font_missing_any_glyph(f, fn) || font_missing_any_glyph(f, txt)) {
                    return true;
                }
            }
        }
    }
    return false;
}

FontSources load_chinese_fonts(float total_scale, const std::vector<std::filesystem::path>& extra_scan_dirs,
                               const std::filesystem::path& bundled_font_dir, FontProfile profile,
                               float raster_density) {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->Clear();
    const bool mobile = is_mobile_profile(profile);
    // Use one capped size for native widgets and manual DrawList text, so their measurements agree.
    const float s = std::clamp(total_scale, 0.85f, mobile ? 1.45f : 2.20f);
    // Keep logical FontSize in points while rasterizing crisp pixels for Retina displays within the 8192x4096 budget.
    const float rd = (profile == FontProfile::MobileRetina) ? std::clamp(raster_density, 1.0f, 3.0f) : 1.0f;
    const float text_rd = (profile == FontProfile::MobileRetina) ? std::clamp(rd, 1.0f, 2.20f / s) : 1.0f;
    const float hi_rd = (profile == FontProfile::MobileRetina) ? rd : 1.0f;
    theme_detail::set_ui_scale(s);
    io.Fonts->TexDesiredWidth =
        ((profile == FontProfile::MobileRetina && s * text_rd > 1.45f) || (!mobile && s > 1.15f)) ? 8192 : 4096;
    const FontSources paths = choose_faces(bundled_font_dir, profile);
    if (paths.regular.empty()) {
        g_fonts.body = io.Fonts->AddFontDefault();
        g_fonts.bold = g_fonts.body;
        g_fonts.heading = g_fonts.body;
        g_fonts.display = g_fonts.body;
        g_fonts.small = g_fonts.body;
        g_fonts.tile_large = g_fonts.body;
        g_fonts.tile_mini = g_fonts.body;
        io.FontDefault = g_fonts.body;
        return paths;
    }

    static ImVector<ImWchar> s_body_ranges;
    static ImVector<ImWchar> s_common_ranges;
    static ImVector<ImWchar> s_display_ranges;
    static ImVector<ImWchar> s_tile_ranges;
    s_body_ranges.clear();
    s_common_ranges.clear();
    s_display_ranges.clear();
    s_tile_ranges.clear();

    // Verified symbols (100% present in msyh.ttc & msyhbd.ttc) + extra mahjong/theme/post-GB2312 colloquial chars
    static constexpr const char* kVerifiedExtras =
        "·•—…→←↑↓★☆×÷±≤≥≠≈°℃‰△▲●○√◆◇■□"
        "①②③④⑤⑥⑦⑧⑨⑩"
        "、，。！？；：（）【】《》“”‘’「」『』〔〕～￥"
        "単岚幺曜瑕翡耦萬騎黛弈阱浏铳尴尬癞阈"
        "啰懵怼哒喽呗飙靓炫囧咦嗨喔噢嘞咧咯呐嘛嗯啥咋咱"
        "口诀抽屉模拟综合频率逻辑清晰引擎契约鉴权令牌";

    {
        ImFontGlyphRangesBuilder b;
        b.AddRanges(io.Fonts->GetGlyphRangesChineseSimplifiedCommon());
        b.AddRanges(kGb2312Level1Ranges); // All 3,755 primary Simplified Chinese chars (99.9% UI & notes)
        b.AddText(kVerifiedExtras);
        // The fixed mobile atlas is for shipped text; arbitrary external note
        // directories cannot be allowed to grow its texture without bound.
        if (!mobile) add_utf8_text_from_dirs(b, extra_scan_dirs);
        b.BuildRanges(&s_common_ranges);

        // Body font (used for AI Coach streaming, Coach Drawer prose, Memory Dojo, Table Audit, inputs)
        // additionally includes all 3,008 GB2312 Level-2 chars -> full 6,763-character GB2312 coverage
        // while keeping the GPU texture atlas half the size!
        b.AddRanges(kGb2312Level2Ranges);
        b.BuildRanges(&s_body_ranges);
    }
    {
        ImFontGlyphRangesBuilder b;
        b.AddRanges(io.Fonts->GetGlyphRangesDefault());
        b.AddText("雀理破局·牌效精算与博弈进阶");
        b.BuildRanges(&s_display_ranges);
    }
    {
        ImFontGlyphRangesBuilder b;
        b.AddRanges(io.Fonts->GetGlyphRangesDefault());
        b.AddText("一二三四五六七八九万筒条缺摸最优你选高危");
        b.BuildRanges(&s_tile_ranges);
    }

    ImFontConfig cfg;
    cfg.OversampleH = 1;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;

    const std::string regular = path_utf8(paths.regular);
    const std::string bold = path_utf8(paths.bold);
    const auto add = [&](const std::string& path, float base_size, const ImVector<ImWchar>& ranges, float glyph_rd) {
        ImFontConfig font_cfg = cfg;
        font_cfg.RasterizerDensity = glyph_rd;
        return io.Fonts->AddFontFromFileTTF(path.c_str(), std::round(base_size * s), &font_cfg, ranges.Data);
    };
    g_fonts.body       = add(regular, 19.0f, s_body_ranges, text_rd);
    g_fonts.bold       = add(bold,    19.0f, s_common_ranges, text_rd);
    g_fonts.heading    = add(bold,    25.0f, s_common_ranges, text_rd);
    g_fonts.display    = add(bold,    40.0f, s_display_ranges, hi_rd);
    g_fonts.small      = add(regular, 16.0f, s_common_ranges, text_rd);
    g_fonts.tile_large = add(bold,    26.0f, s_tile_ranges, hi_rd);
    g_fonts.tile_mini  = add(bold,    15.0f, s_tile_ranges, hi_rd);
    io.FontDefault = g_fonts.body;
    return paths;
}

} // namespace mt::ui
