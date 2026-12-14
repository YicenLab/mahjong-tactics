#include "ui/beginner_course_view.hpp"

#include "app/app_controller.hpp"
#include "coach/beginner_course.hpp"
#include "sync/srs_scheduler.hpp"
#include "ui/theme.hpp"
#include "ui/layout_context.hpp"
#include "ui/tile_renderer.hpp"
#include "ui/ui_widgets.hpp"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace mt::ui {

namespace {

struct StudyGuideState {
    const AppController* owner = nullptr;
    std::optional<uint64_t> generation;
    std::unordered_map<std::string, std::vector<BeginnerLesson>> lessons_by_deck;
    std::unordered_map<std::string, size_t> selected_by_deck;
    std::string active_deck_id;
    BeginnerQuiz quiz;
    bool reset_quiz_scroll = false;
};

StudyGuideState g_guide;

inline ImFont* safe_font(ImFont* f) { return widgets::font_or_default(f); }

void ensure_cache(const AppController& app) {
    if (g_guide.owner != &app) {
        g_guide = {};
        g_guide.owner = &app;
    }
    if (g_guide.generation != app.kb_generation()) {
        std::unordered_map<std::string, std::string> prev_files;
        for (const auto& [did, lessons] : g_guide.lessons_by_deck) {
            auto it = g_guide.selected_by_deck.find(did);
            if (it != g_guide.selected_by_deck.end() && it->second < lessons.size()) {
                prev_files[did] = lessons[it->second].source_file;
            }
        }
        g_guide.lessons_by_deck.clear();
        g_guide.selected_by_deck.clear();
        for (const auto& [did, file] : prev_files) {
            auto& rebuilt = g_guide.lessons_by_deck[did] = build_deck_lessons(app.knowledge_base(), did);
            size_t idx = 0;
            for (size_t i = 0; i < rebuilt.size(); ++i) {
                if (rebuilt[i].source_file == file) {
                    idx = i;
                    break;
                }
            }
            g_guide.selected_by_deck[did] = idx;
        }
        g_guide.quiz.start(0);
        g_guide.generation = app.kb_generation();
    }
}

const std::vector<BeginnerLesson>& get_deck_lessons(const AppController& app, const std::string& deck_id) {
    ensure_cache(app);
    auto it = g_guide.lessons_by_deck.find(deck_id);
    if (it == g_guide.lessons_by_deck.end()) {
        it = g_guide.lessons_by_deck.emplace(deck_id, build_deck_lessons(app.knowledge_base(), deck_id)).first;
    }
    size_t& sel = g_guide.selected_by_deck[deck_id];
    if (sel >= it->second.size()) sel = 0;
    return it->second;
}

size_t lesson_practiced_count(const AppController& app, const BeginnerLesson& lesson) {
    size_t practiced = 0;
    for (const auto& card : lesson.flashcards) {
        const auto prog = app.deck_repo().get_progress(card.uuid);
        if (prog.repetitions > 0) ++practiced;
    }
    return practiced;
}

void wrapped_text(const std::string& text, ImVec4 color) {
    ImGui::PushStyleColor(ImGuiCol_Text, color);
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

void heading(const std::string& text, ImFont* font, ImVec4 color) {
    ImGui::PushFont(safe_font(font));
    wrapped_text(text, color);
    ImGui::PopFont();
}

bool styled_button(const char* label, ImVec2 size, ImVec4 bg, ImVec4 hov, ImVec4 act, ImVec4 ink) {
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hov);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, act);
    ImGui::PushStyleColor(ImGuiCol_Text, ink);
    size.y = std::max(size.y, LayoutContext::current().min_tap_target());
    const bool pressed = accepted_tap(ImGui::Button(label, size));
    if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar();
    return pressed;
}

bool primary_action(const char* label, ImVec2 size = ImVec2(0.0f, 42.0f)) {
    const auto& pal = palette();
    return styled_button(label, size, pal.accent_primary, pal.accent_hover, pal.accent_active, pal.accent_ink);
}

bool secondary_action(const char* label, ImVec2 size = ImVec2(0.0f, 42.0f)) {
    const auto& pal = palette();
    return styled_button(label, size, pal.card_bg, pal.card_hover, pal.card_active, pal.ink_primary);
}

size_t utf8_char_len(unsigned char lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

float max_line_text_width(std::string_view text) {
    float max_w = 0.0f;
    size_t pos = 0;
    while (pos <= text.size()) {
        const size_t nl = text.find('\n', pos);
        const std::string line(nl == std::string_view::npos ? text.substr(pos) : text.substr(pos, nl - pos));
        max_w = std::max(max_w, ImGui::CalcTextSize(line.c_str()).x);
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return max_w;
}

// Renders markdown spans (**strong**, `code`, and \n line breaks) with clean CJK + ASCII token wrapping.
void draw_rich_spans(const std::vector<BeginnerTextSpan>& spans,
                     const std::string& fallback_plain,
                     float max_width,
                     ImVec4 base_color) {
    const auto& pal = palette();
    if (spans.empty()) {
        wrapped_text(fallback_plain, base_color);
        return;
    }

    ImFont* body_font = safe_font(fonts().body);
    ImFont* bold_font = safe_font(fonts().bold);
    const float wrap_w = std::max(1.0f, max_width);
    const float line_h = std::max(body_font->FontSize, bold_font->FontSize) * 1.42f;
    const float chip_pad_x = 5.0f;

    struct Token {
        std::string text;
        ImFont* font = nullptr;
        bool code = false;
        bool is_space = false;
        bool is_newline = false;
        float width = 0.0f;
    };
    std::vector<Token> tokens;

    auto push_token = [&](std::string_view sv, ImFont* font, bool code, bool is_space) {
        if (sv.empty()) return;
        std::string s(sv);
        float w = font->CalcTextSizeA(font->FontSize, FLT_MAX, 0.0f, s.c_str()).x;
        if (code) w += chip_pad_x * 2.0f;
        tokens.push_back({std::move(s), font, code, is_space, false, w});
    };

    for (const auto& span : spans) {
        ImFont* f = span.strong ? bold_font : body_font;
        if (span.code) {
            const float whole_w = f->CalcTextSizeA(f->FontSize, FLT_MAX, 0.0f, span.text.c_str()).x + chip_pad_x * 2.0f;
            if (whole_w <= wrap_w && span.text.find('\n') == std::string::npos) {
                push_token(span.text, f, true, false);
                continue;
            }
            size_t pos = 0;
            while (pos < span.text.size()) {
                if (span.text[pos] == '\n') {
                    tokens.push_back({"", f, false, false, true, 0.0f});
                    ++pos;
                    continue;
                }
                if (span.text[pos] == ' ') {
                    push_token(" ", body_font, false, true);
                    ++pos;
                    continue;
                }
                size_t end = span.text.find_first_of(" \n", pos);
                if (end == std::string::npos) end = span.text.size();
                push_token(std::string_view(span.text).substr(pos, end - pos), f, true, false);
                pos = end;
            }
            continue;
        }

        size_t i = 0;
        while (i < span.text.size()) {
            const unsigned char ch = static_cast<unsigned char>(span.text[i]);
            if (ch == '\n') {
                tokens.push_back({"", f, false, false, true, 0.0f});
                ++i;
            } else if (ch == ' ' || ch == '\t') {
                push_token(" ", f, false, true);
                ++i;
            } else if (ch < 0x80) {
                size_t end = i + 1;
                while (end < span.text.size()) {
                    const unsigned char c2 = static_cast<unsigned char>(span.text[end]);
                    if (c2 >= 0x80 || c2 == ' ' || c2 == '\t' || c2 == '\n') break;
                    ++end;
                }
                push_token(std::string_view(span.text).substr(i, end - i), f, false, false);
                i = end;
            } else {
                const size_t len = std::min(utf8_char_len(ch), span.text.size() - i);
                push_token(std::string_view(span.text).substr(i, len), f, false, false);
                i += len;
            }
        }
    }

    struct PlacedToken {
        const Token* tok = nullptr;
        float x = 0.0f;
        float y = 0.0f;
    };
    std::vector<PlacedToken> placed;
    placed.reserve(tokens.size());

    float cx = 0.0f;
    float cy = 0.0f;
    float max_line_x = 0.0f;
    for (const auto& tok : tokens) {
        if (tok.is_newline) {
            cx = 0.0f;
            cy += line_h;
            continue;
        }
        if (tok.is_space && cx == 0.0f) continue;
        if (cx > 0.0f && cx + tok.width > wrap_w) {
            cx = 0.0f;
            cy += line_h;
            if (tok.is_space) continue;
        }
        placed.push_back({&tok, cx, cy});
        cx += tok.width;
        max_line_x = std::max(max_line_x, cx);
    }

    const float total_h = cy + line_h;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(std::min(wrap_w, std::max(1.0f, max_line_x)), total_h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImU32 base_u32 = ImGui::ColorConvertFloat4ToU32(base_color);
    const ImU32 code_ink_u32 = ImGui::ColorConvertFloat4ToU32(pal.accent_primary);
    ImVec4 chip_bg = pal.accent_primary;
    chip_bg.w = pal.is_dark ? 0.14f : 0.11f;
    const ImU32 chip_bg_u32 = ImGui::ColorConvertFloat4ToU32(chip_bg);

    for (const auto& pt : placed) {
        const Token& tok = *pt.tok;
        const float text_y = origin.y + pt.y + (line_h - tok.font->FontSize) * 0.45f;
        if (tok.code) {
            const ImVec2 r0(origin.x + pt.x + 1.0f, text_y - 2.0f);
            const ImVec2 r1(origin.x + pt.x + tok.width - 1.0f, text_y + tok.font->FontSize + 2.0f);
            dl->AddRectFilled(r0, r1, chip_bg_u32, 5.0f);
            dl->AddText(tok.font, tok.font->FontSize, ImVec2(origin.x + pt.x + chip_pad_x, text_y),
                        code_ink_u32, tok.text.c_str());
        } else {
            dl->AddText(tok.font, tok.font->FontSize, ImVec2(origin.x + pt.x, text_y),
                        base_u32, tok.text.c_str());
        }
    }

    ImGui::LogText("%s\n", fallback_plain.c_str());
}

void draw_tile_samples_tray(const char* id_prefix,
                            const std::vector<BeginnerTileSample>& samples,
                            float avail_w,
                            float base_tile_w,
                            float base_tile_h) {
    if (samples.empty()) return;

    const auto& pal = palette();
    const float pad_x = 12.0f;
    const float pad_y = 9.0f;
    const float inner_w = std::max(28.0f, avail_w - pad_x * 2.0f);
    const float tw = std::min(base_tile_w, std::max(20.0f, inner_w - 6.0f));
    const float th = tw * (base_tile_h / base_tile_w);
    const int max_per_row = std::max(1, static_cast<int>((inner_w + 3.0f) / (tw + 3.0f)));
    ImFont* sf = safe_font(fonts().small);
    const float label_fs = sf->FontSize * 0.86f;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImDrawListSplitter splitter;
    splitter.Split(dl, 2);
    splitter.SetCurrentChannel(dl, 1);

    const ImVec2 box_p0 = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(box_p0.x + pad_x, box_p0.y + pad_y));
    ImGui::BeginGroup();

    float line_used = 0.0f;
    const float sample_gap = 16.0f;
    for (size_t i = 0; i < samples.size(); ++i) {
        const auto& sample = samples[i];
        const int cols = std::min(static_cast<int>(sample.tiles.size()), max_per_row);
        const float strip_w = cols * tw + std::max(0, cols - 1) * 3.0f;
        const float lbl_w = sf->CalcTextSizeA(label_fs, FLT_MAX, 0.0f, sample.label.c_str()).x;
        const float group_w = std::min(inner_w, std::max(strip_w, lbl_w));

        if (i > 0 && line_used + sample_gap + group_w <= inner_w) {
            ImGui::SameLine(0.0f, sample_gap);
            line_used += sample_gap + group_w;
        } else {
            if (i > 0) ImGui::Dummy(ImVec2(0.0f, 6.0f));
            line_used = group_w;
        }

        ImGui::BeginGroup();
        const std::string strip_id = std::string(id_prefix) + "_s" + std::to_string(i);
        draw_tile_strip(strip_id.c_str(), sample.tiles, tw, th, Suit::None, max_per_row);
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        ImGui::PushFont(sf);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + inner_w);
        ImGui::TextColored(pal.ink_secondary, "%s", sample.label.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
        ImGui::EndGroup();
    }

    ImGui::EndGroup();
    const ImVec2 group_max = ImGui::GetItemRectMax();
    const float box_w = std::min(avail_w, std::max(group_max.x - box_p0.x + pad_x, 80.0f));
    const ImVec2 box_p1(box_p0.x + box_w, group_max.y + pad_y);

    splitter.SetCurrentChannel(dl, 0);
    dl->AddRectFilled(box_p0, box_p1, ImGui::ColorConvertFloat4ToU32(pal.rail_bg), 10.0f);
    ImVec4 border = pal.hairline;
    border.w *= 0.72f;
    dl->AddRect(box_p0, box_p1, ImGui::ColorConvertFloat4ToU32(border), 10.0f, 0, 1.0f);
    splitter.Merge(dl);

    ImGui::SetCursorScreenPos(ImVec2(box_p0.x, box_p1.y));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

void draw_text_block(const BeginnerBlock& block, float avail_w, float gap, const char* tile_prefix) {
    const auto& pal = palette();
    const float s = std::clamp(ui_scale(), 1.0f, 1.30f);

    if (block.kind == BeginnerBlockKind::Bullet) {
        const float dot_indent = block.nested ? 32.0f : 16.0f;
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const float body_h = safe_font(fonts().body)->FontSize;
        const float dot_x = p.x + (block.nested ? 21.0f : 6.0f);
        const float dot_r = block.nested ? 2.2f : 3.0f;
        const ImVec4 dot_col = block.nested ? pal.ink_secondary : pal.accent_primary;
        ImGui::GetWindowDrawList()->AddCircleFilled(
            ImVec2(dot_x, p.y + body_h * 0.68f), dot_r,
            ImGui::ColorConvertFloat4ToU32(dot_col), 10);
        ImGui::Indent(dot_indent);
        draw_rich_spans(block.spans, block.text, std::max(1.0f, avail_w - dot_indent), pal.ink_primary);
        if (!block.tile_samples.empty()) {
            ImGui::Dummy(ImVec2(0.0f, gap * 0.45f));
            draw_tile_samples_tray(tile_prefix, block.tile_samples,
                                   std::max(1.0f, avail_w - dot_indent), 32.0f * s, 45.0f * s);
        }
        ImGui::Unindent(dot_indent);
        ImGui::Dummy(ImVec2(0.0f, gap * 0.4f));
    } else if (block.kind == BeginnerBlockKind::NumberedItem) {
        const float indent = 12.0f;
        ImGui::Indent(indent);
        draw_rich_spans(block.spans, block.text, std::max(1.0f, avail_w - indent), pal.ink_primary);
        if (!block.tile_samples.empty()) {
            ImGui::Dummy(ImVec2(0.0f, gap * 0.45f));
            draw_tile_samples_tray(tile_prefix, block.tile_samples,
                                   std::max(1.0f, avail_w - indent), 32.0f * s, 45.0f * s);
        }
        ImGui::Unindent(indent);
        ImGui::Dummy(ImVec2(0.0f, gap * 0.4f));
    } else {
        draw_rich_spans(block.spans, block.text, avail_w, pal.ink_primary);
        if (!block.tile_samples.empty()) {
            ImGui::Dummy(ImVec2(0.0f, gap * 0.5f));
            draw_tile_samples_tray(tile_prefix, block.tile_samples, avail_w, 32.0f * s, 45.0f * s);
        }
        ImGui::Dummy(ImVec2(0.0f, gap * 0.5f));
    }
}

void draw_key_takeaway_box(const std::vector<const BeginnerBlock*>& blocks, float avail_w, float gap) {
    if (blocks.empty()) return;
    const auto& pal = palette();
    const float pad_x = 18.0f;
    const float pad_y = 14.0f;
    const float inner_w = std::max(40.0f, avail_w - pad_x * 2.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImDrawListSplitter splitter;
    splitter.Split(dl, 2);
    splitter.SetCurrentChannel(dl, 1);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(p0.x + pad_x, p0.y + pad_y));
    ImGui::BeginGroup();
    draw_pill_badge("核心结论", pal.accent_primary, 0.16f);
    ImGui::Dummy(ImVec2(0.0f, gap * 0.7f));
    for (size_t k = 0; k < blocks.size(); ++k) {
        const std::string pfx = "takeaway_tiles_" + std::to_string(k);
        ImGui::PushID(static_cast<int>(k));
        draw_text_block(*blocks[k], inner_w, gap * 0.85f, pfx.c_str());
        ImGui::PopID();
    }
    ImGui::EndGroup();

    const ImVec2 item_max = ImGui::GetItemRectMax();
    const ImVec2 p1(p0.x + avail_w, item_max.y + pad_y);

    splitter.SetCurrentChannel(dl, 0);
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.card_bg), 12.0f);
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.hairline), 12.0f, 0, 1.0f);
    splitter.Merge(dl);

    ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

void draw_table_cell(const BeginnerBlock& block, size_t row_idx, size_t col_idx, float cell_avail) {
    const auto& pal = palette();
    const std::string& cell_text = block.rows[row_idx][col_idx];
    const bool has_samples = row_idx < block.table_cell_samples.size() &&
                             col_idx < block.table_cell_samples[row_idx].size() &&
                             !block.table_cell_samples[row_idx][col_idx].empty();
    if (!has_samples) {
        wrapped_text(cell_text, pal.ink_primary);
        return;
    }

    const auto& samples = block.table_cell_samples[row_idx][col_idx];
    const bool pure_tile_cell = samples.size() == 1 && samples.front().label == cell_text;
    const float s = std::clamp(ui_scale(), 1.0f, 1.30f);

    if (pure_tile_cell) {
        const auto& tiles = samples.front().tiles;
        const float ideal_tw = (tiles.size() >= 8) ? (24.0f * s) : (28.0f * s);
        const float tw = std::min(ideal_tw, std::max(18.0f, cell_avail - 4.0f));
        const float th = tw * 1.40f;
        const int max_per_row = std::max(1, static_cast<int>((cell_avail + 3.0f) / (tw + 3.0f)));
        const std::string uid = "tbl_r" + std::to_string(row_idx) + "_c" + std::to_string(col_idx);
        draw_tile_strip(uid.c_str(), tiles, tw, th, Suit::None, max_per_row);
        ImGui::Dummy(ImVec2(0.0f, 2.0f));
        ImGui::PushFont(safe_font(fonts().small));
        wrapped_text(cell_text, pal.ink_secondary);
        ImGui::PopFont();
    } else {
        wrapped_text(cell_text, pal.ink_primary);
        ImGui::Dummy(ImVec2(0.0f, 4.0f));
        const float tw = std::min(26.0f * s, std::max(18.0f, cell_avail - 4.0f));
        const float th = tw * 1.40f;
        const int max_per_row = std::max(1, static_cast<int>((cell_avail + 3.0f) / (tw + 3.0f)));
        for (size_t k = 0; k < samples.size(); ++k) {
            if (k > 0) ImGui::Dummy(ImVec2(0.0f, 3.0f));
            const std::string uid = "tbl_m_r" + std::to_string(row_idx) + "_c" + std::to_string(col_idx) + "_" + std::to_string(k);
            draw_tile_strip(uid.c_str(), samples[k].tiles, tw, th, Suit::None, max_per_row);
        }
    }
}

void draw_table(const BeginnerBlock& block, float gap) {
    if (block.rows.empty() || block.rows.front().empty()) return;

    const auto& pal = palette();
    const auto& headers = block.rows.front();
    const float font_size = ImGui::GetFontSize();
    const float s = std::clamp(ui_scale(), 1.0f, 1.30f);
    const float cell_pad_x = 10.0f;
    const float cell_padding = cell_pad_x * 2.0f;
    const float available = ImGui::GetContentRegionAvail().x;
    std::vector<float> column_minimums(headers.size());
    std::vector<float> column_weights(headers.size());
    float minimum_width = 0.0f;
    float total_weight = 0.0f;

    for (size_t column = 0; column < headers.size(); ++column) {
        const float header_width = max_line_text_width(headers[column]);
        float preferred_width = header_width;
        float tile_min_width = 0.0f;

        for (size_t r = 1; r < block.rows.size(); ++r) {
            if (column < block.rows[r].size()) {
                preferred_width = std::max(preferred_width, max_line_text_width(block.rows[r][column]));
            }
            if (r < block.table_cell_samples.size() && column < block.table_cell_samples[r].size()) {
                for (const auto& sample : block.table_cell_samples[r][column]) {
                    const float tw = (sample.tiles.size() >= 8) ? (24.0f * s) : (28.0f * s);
                    const float strip_w = static_cast<float>(sample.tiles.size()) * (tw + 3.0f);
                    preferred_width = std::max(preferred_width, strip_w);
                    if (sample.tiles.size() >= 8) {
                        tile_min_width = std::max(tile_min_width, std::min(strip_w, 240.0f * s));
                    }
                }
            }
        }

        column_minimums[column] = std::max({header_width, font_size * 3.8f, tile_min_width});
        minimum_width += column_minimums[column] + cell_padding;
        column_weights[column] = std::clamp(preferred_width, font_size * 4.0f, font_size * 24.0f);
        total_weight += column_weights[column];
    }

    // Narrow viewport fallback: stacked cards with zero horizontal overflow.
    if (available < minimum_width) {
        ImFont* sf = safe_font(fonts().small);
        for (size_t i = 1; i < block.rows.size(); ++i) {
            const auto& row = block.rows[i];
            if (row.empty()) continue;
            if (i > 1) {
                ImGui::Dummy(ImVec2(0.0f, gap * 0.5f));
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0.0f, gap * 0.5f));
            }
            const bool col0_tiles = i < block.table_cell_samples.size() &&
                                    !block.table_cell_samples[i].empty() &&
                                    !block.table_cell_samples[i][0].empty();
            if (col0_tiles) {
                draw_table_cell(block, i, 0, available);
            } else if (!row.front().empty()) {
                heading(row.front(), fonts().bold, pal.ink_primary);
            }
            for (size_t column = 1; column < std::min(row.size(), headers.size()); ++column) {
                if (row[column].empty()) continue;
                const bool has_cell_tiles = i < block.table_cell_samples.size() &&
                                            column < block.table_cell_samples[i].size() &&
                                            !block.table_cell_samples[i][column].empty();
                const float hdr_w = sf->CalcTextSizeA(sf->FontSize, FLT_MAX, 0.0f, headers[column].c_str()).x;
                const float val_w = max_line_text_width(row[column]);
                ImGui::PushFont(sf);
                ImGui::TextColored(pal.ink_secondary, "%s", headers[column].c_str());
                ImGui::PopFont();
                if (!has_cell_tiles && row[column].find('\n') == std::string::npos &&
                    hdr_w + 16.0f + val_w <= available) {
                    ImGui::SameLine(0.0f, 8.0f);
                    draw_table_cell(block, i, column, std::max(24.0f, ImGui::GetContentRegionAvail().x));
                } else {
                    ImGui::Indent(10.0f);
                    draw_table_cell(block, i, column, std::max(24.0f, available - 10.0f));
                    ImGui::Unindent(10.0f);
                }
            }
        }
        return;
    }

    ImVec4 row_alt = pal.card_bg;
    row_alt.w = 0.42f;
    ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, ImVec2(cell_pad_x, 9.0f));
    ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, pal.card_bg);
    ImGui::PushStyleColor(ImGuiCol_TableRowBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_TableRowBgAlt, row_alt);
    ImGui::PushStyleColor(ImGuiCol_TableBorderLight, pal.hairline);
    ImGui::PushStyleColor(ImGuiCol_TableBorderStrong, pal.hairline);

    if (ImGui::BeginTable("##theory_table", static_cast<int>(headers.size()),
                          ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH |
                          ImGuiTableFlags_NoPadOuterX | ImGuiTableFlags_SizingFixedFit)) {
        const float extra_width = available - minimum_width;
        for (size_t column = 0; column < headers.size(); ++column) {
            const float width = column_minimums[column] + extra_width * (column_weights[column] / total_weight);
            ImGui::TableSetupColumn(headers[column].c_str(), ImGuiTableColumnFlags_WidthFixed, width);
        }
        ImGui::PushFont(safe_font(fonts().bold));
        ImGui::TableHeadersRow();
        ImGui::PopFont();

        for (size_t i = 1; i < block.rows.size(); ++i) {
            ImGui::TableNextRow();
            const auto& row = block.rows[i];
            for (size_t column = 0; column < std::min(row.size(), headers.size()); ++column) {
                if (ImGui::TableSetColumnIndex(static_cast<int>(column))) {
                    draw_table_cell(block, i, column, std::max(24.0f, ImGui::GetContentRegionAvail().x));
                }
            }
        }
        ImGui::EndTable();
    }

    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar();
}

void draw_topic(const BeginnerTopic& topic, float gap) {
    const auto& pal = palette();

    heading(topic.heading, fonts().bold, pal.ink_primary);
    ImGui::Dummy(ImVec2(0.0f, gap * 0.7f));

    for (size_t i = 0; i < topic.blocks.size(); ++i) {
        const auto& block = topic.blocks[i];
        ImGui::PushID(static_cast<int>(i));

        if (block.kind == BeginnerBlockKind::Subheading && block.text == "核心结论") {
            std::vector<const BeginnerBlock*> takeaway;
            size_t j = i + 1;
            while (j < topic.blocks.size()) {
                const auto k = topic.blocks[j].kind;
                if (k == BeginnerBlockKind::Paragraph || k == BeginnerBlockKind::Bullet ||
                    k == BeginnerBlockKind::NumberedItem) {
                    takeaway.push_back(&topic.blocks[j]);
                    ++j;
                } else {
                    break;
                }
            }
            if (!takeaway.empty()) {
                draw_key_takeaway_box(takeaway, ImGui::GetContentRegionAvail().x, gap);
                ImGui::Dummy(ImVec2(0.0f, gap * 0.6f));
                ImGui::PopID();
                i = j - 1;
                continue;
            }
        }

        switch (block.kind) {
            case BeginnerBlockKind::Subheading:
                if (i != 0) ImGui::Dummy(ImVec2(0.0f, gap * 1.1f));
                heading(block.text, fonts().bold, pal.accent_primary);
                ImGui::Dummy(ImVec2(0.0f, gap * 0.35f));
                break;
            case BeginnerBlockKind::Bullet:
                draw_text_block(block, ImGui::GetContentRegionAvail().x, gap, "bul_tiles");
                break;
            case BeginnerBlockKind::NumberedItem:
                draw_text_block(block, ImGui::GetContentRegionAvail().x, gap, "num_tiles");
                break;
            case BeginnerBlockKind::Paragraph:
                draw_text_block(block, ImGui::GetContentRegionAvail().x, gap, "para_tiles");
                break;
            case BeginnerBlockKind::Table:
                ImGui::Dummy(ImVec2(0.0f, gap * 0.3f));
                draw_table(block, gap);
                ImGui::Dummy(ImVec2(0.0f, gap * 0.7f));
                break;
        }
        ImGui::PopID();
    }
}

void draw_lesson_step_bar(const AppController& app,
                          const std::string& deck_id,
                          const std::vector<BeginnerLesson>& lessons,
                          size_t& selected,
                          float avail_w) {
    const auto& pal = palette();
    ImFont* sf = safe_font(fonts().small);
    ImFont* bf = safe_font(fonts().bold);
    const auto& layout = LayoutContext::current();
    const float pill_h = std::max(layout.min_tap_target(), sf->FontSize + 10.0f);
    // Several decks have dozens of chapters. Don't spend the whole phone viewport on navigation.
    if (layout.compact() && (layout.pointer == PointerMode::Touch || lessons.size() > 6 ||
                             layout.viewport == ViewportClass::CompactLandscape)) {
        const auto& lesson = lessons[selected];
        const std::string label = std::to_string(selected + 1) + " / " + std::to_string(lessons.size()) + " · " + lesson.title;
        ImVec2 padding = ImGui::GetStyle().FramePadding;
        padding.y = std::max(padding.y, (pill_h - ImGui::GetFontSize()) * 0.5f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, padding);
        ImGui::SetNextItemWidth(avail_w);
        if (ImGui::BeginCombo("##lesson_picker", label.c_str())) {
            for (size_t i = 0; i < lessons.size(); ++i) {
                const std::string item = std::to_string(i + 1) + " · " + lessons[i].title;
                if (accepted_tap(ImGui::Selectable(item.c_str(), i == selected, 0, ImVec2(0, pill_h)))) selected = i;
                if (i == selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
        ImGui::PopStyleVar();
        return;
    }
    const float gap_x = 7.0f;
    const float gap_y = 6.0f;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    float line_x = 0.0f;
    size_t total_cards = 0;
    size_t total_practiced = 0;

    for (size_t i = 0; i < lessons.size(); ++i) {
        const auto& lesson = lessons[i];
        const size_t practiced = lesson_practiced_count(app, lesson);
        const bool completed = !lesson.flashcards.empty() && practiced >= lesson.flashcards.size();
        total_cards += lesson.flashcards.size();
        total_practiced += practiced;

        const bool active = (i == selected);
        const std::string label = std::to_string(i + 1) + " " + lesson.title;
        ImFont* lf = active ? bf : sf;
        const float font_sz = sf->FontSize;
        const float text_w = lf->CalcTextSizeA(font_sz, FLT_MAX, 0.0f, label.c_str()).x;
        const float check_extra = completed ? 18.0f : 0.0f;
        const float pill_w = std::min(avail_w, text_w + 24.0f + check_extra);

        if (i > 0 && line_x + gap_x + pill_w <= avail_w) {
            ImGui::SameLine(0.0f, gap_x);
            line_x += gap_x + pill_w;
        } else {
            if (i > 0) ImGui::Dummy(ImVec2(0.0f, gap_y * 0.3f));
            line_x = pill_w;
        }

        const ImVec2 p = ImGui::GetCursorScreenPos();
        const std::string uid = "##lesson_pill_" + std::to_string(i);
        if (accepted_tap(ImGui::InvisibleButton(uid.c_str(), ImVec2(pill_w, pill_h), ImGuiButtonFlags_EnableNav))) {
            selected = i;
        }
        const bool hov = ImGui::IsItemHovered();
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        const ImVec4 bg = active ? pal.accent_primary : (hov ? pal.card_hover : pal.card_bg);
        dl->AddRectFilled(p, ImVec2(p.x + pill_w, p.y + pill_h), ImGui::ColorConvertFloat4ToU32(bg), pill_h * 0.5f);
        if (!active) {
            dl->AddRect(p, ImVec2(p.x + pill_w, p.y + pill_h), ImGui::ColorConvertFloat4ToU32(pal.hairline),
                        pill_h * 0.5f, 0, 1.0f);
        }

        const ImU32 text_col = ImGui::ColorConvertFloat4ToU32(
            active ? pal.accent_ink : (hov ? pal.ink_primary : pal.ink_secondary));
        dl->PushClipRect(p, ImVec2(p.x + pill_w - 6.0f, p.y + pill_h), true);
        dl->AddText(lf, font_sz, ImVec2(p.x + 12.0f, p.y + (pill_h - font_sz) * 0.5f), text_col, label.c_str());
        if (completed) {
            const ImU32 chk_col = ImGui::ColorConvertFloat4ToU32(active ? pal.accent_ink : pal.sem_optimal);
            draw_icon_check(dl, ImVec2(p.x + pill_w - 14.0f, p.y + pill_h * 0.5f), 5.2f, chk_col);
        }
        dl->PopClipRect();
    }

    if (total_cards > 0) {
        ImGui::Dummy(ImVec2(0.0f, 8.0f));
        const char* prog_label = (deck_id == "deck_builtin_beginner") ? "课程掌握进度" : "本组讲义掌握进度";
        ImGui::PushFont(sf);
        ImGui::TextColored(pal.ink_secondary, "%s %zu / %zu 题", prog_label, total_practiced, total_cards);
        ImGui::PopFont();
        const float ratio = static_cast<float>(total_practiced) / static_cast<float>(total_cards);
        const ImVec2 bar_p0 = ImGui::GetCursorScreenPos();
        const float bar_h = 4.0f;
        ImGui::Dummy(ImVec2(avail_w, bar_h));
        dl->AddRectFilled(bar_p0, ImVec2(bar_p0.x + avail_w, bar_p0.y + bar_h),
                          ImGui::ColorConvertFloat4ToU32(pal.card_bg), 2.0f);
        if (ratio > 0.0f) {
            const ImVec4 fill_col = (total_practiced >= total_cards) ? pal.sem_optimal : pal.accent_primary;
            dl->AddRectFilled(bar_p0, ImVec2(bar_p0.x + avail_w * std::clamp(ratio, 0.0f, 1.0f), bar_p0.y + bar_h),
                              ImGui::ColorConvertFloat4ToU32(fill_col), 2.0f);
        }
    }
}

// A separate scroll panel for each deck + chapter preserves its exact reading position across quiz & mode switches.
void draw_lesson(AppController& app,
                 const std::string& deck_id,
                 const std::vector<BeginnerLesson>& lessons,
                 size_t& selected,
                 float gap,
                 const std::function<void()>& on_switch_to_srs) {
    const auto& pal = palette();
    const auto& lesson = lessons[selected];
    const size_t practiced = lesson_practiced_count(app, lesson);
    const float s = std::clamp(ui_scale(), 1.0f, 1.35f);
    const std::string scroll_id = deck_id + "::" + lesson.source_file;
    const bool is_beginner = (deck_id == "deck_builtin_beginner");

    ImGui::PushID(scroll_id.c_str());
    const float pad_x = std::min(28.0f, ImGui::GetContentRegionAvail().x * 0.06f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, gap * 1.4f));
    if (ImGui::BeginChild("##theory", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        heading(lesson.title, fonts().heading, pal.ink_primary);
        if (!lesson.flashcards.empty()) {
            ImGui::PushFont(safe_font(fonts().small));
            ImGui::PushTextWrapPos(0.0f);
            ImGui::TextColored(practiced >= lesson.flashcards.size() ? pal.sem_optimal : pal.ink_secondary,
                               "第 %zu / %zu %s   ·   本篇自测已掌握 %zu / %zu 题",
                               selected + 1, lessons.size(), is_beginner ? "课" : "篇",
                               practiced, lesson.flashcards.size());
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(0.0f, gap * 1.1f));

        for (size_t i = 0; i < lesson.topics.size(); ++i) {
            if (i != 0) {
                ImGui::Dummy(ImVec2(0.0f, gap * 0.8f));
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0.0f, gap * 1.2f));
            }
            ImGui::PushID(static_cast<int>(i));
            draw_topic(lesson.topics[i], gap);
            ImGui::PopID();
        }

        ImGui::Dummy(ImVec2(0.0f, gap));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0.0f, gap * 1.2f));

        const float btn_h = std::max(42.0f, safe_font(fonts().body)->FontSize * 2.1f);
        const float avail = ImGui::GetContentRegionAvail().x;
        const bool stack_actions = avail < 340.0f * s;
        const float primary_w = stack_actions ? avail : std::min(180.0f * s, avail * 0.45f);
        const float secondary_w = stack_actions ? avail : std::min(196.0f * s, avail * 0.48f);

        ImGui::BeginDisabled(lesson.flashcards.empty());
        if (primary_action("本课自测", ImVec2(primary_w, btn_h))) {
            g_guide.quiz.start(lesson.flashcards.size());
            g_guide.reset_quiz_scroll = true;
        }
        ImGui::EndDisabled();

        if (!stack_actions) ImGui::SameLine(0.0f, 12.0f);
        else ImGui::Dummy(ImVec2(0.0f, 8.0f));

        if (selected + 1 < lessons.size()) {
            const char* next_lbl = is_beginner ? "下一课 →" : "下一篇 →";
            if (secondary_action(next_lbl, ImVec2(secondary_w, btn_h))) {
                ++selected;
            }
        } else if (is_beginner) {
            if (secondary_action("开始实战练习 →", ImVec2(secondary_w, btn_h))) {
                app.start_drill(DrillMode::RandomMatch, PhaseFilter::Any, false);
            }
        } else if (on_switch_to_srs) {
            if (secondary_action("进入整组闪卡复习 →", ImVec2(secondary_w, btn_h))) {
                on_switch_to_srs();
            }
        }

        if (lesson.flashcards.empty()) {
            ImGui::Dummy(ImVec2(0.0f, gap * 0.5f));
            wrapped_text("本篇暂无闪卡。", pal.ink_secondary);
        }
        ImGui::Dummy(ImVec2(0.0f, gap));
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopID();
}

void draw_quiz(AppController& app,
               const std::string& deck_id,
               const std::vector<BeginnerLesson>& lessons,
               size_t& selected,
               float gap,
               const std::function<void()>& on_switch_to_srs) {
    const auto& pal = palette();
    const auto& lesson = lessons[selected];
    const float s = std::clamp(ui_scale(), 1.0f, 1.35f);
    const bool is_beginner = (deck_id == "deck_builtin_beginner");
    if (std::exchange(g_guide.reset_quiz_scroll, false)) ImGui::SetNextWindowScroll(ImVec2(0.0f, 0.0f));

    const float pad_x = std::min(28.0f, ImGui::GetContentRegionAvail().x * 0.06f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad_x, gap * 1.4f));
    if (ImGui::BeginChild("##lesson_quiz", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding)) {
        const float avail = ImGui::GetContentRegionAvail().x;
        const float btn_h = std::max(44.0f, safe_font(fonts().body)->FontSize * 2.2f);

        if (g_guide.quiz.complete()) {
            const auto total = g_guide.quiz.total();
            const auto correct = g_guide.quiz.correct();
            const bool all_good = (correct == total && total > 0);

            ImGui::Dummy(ImVec2(0.0f, gap * 1.5f));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 icon_p = ImGui::GetCursorScreenPos();
            const float icon_r = 14.0f;
            ImGui::Dummy(ImVec2(icon_r * 2.0f, icon_r * 2.0f));
            const ImVec4 badge_col = all_good ? pal.sem_optimal : pal.accent_primary;
            ImVec4 circle_bg = badge_col;
            circle_bg.w = 0.18f;
            const ImVec2 center(icon_p.x + icon_r, icon_p.y + icon_r);
            dl->AddCircleFilled(center, icon_r, ImGui::ColorConvertFloat4ToU32(circle_bg), 24);
            draw_icon_check(dl, center, 7.5f, ImGui::ColorConvertFloat4ToU32(badge_col));

            ImGui::Dummy(ImVec2(0.0f, gap));
            heading("本课自测完成", fonts().heading, badge_col);
            ImGui::Dummy(ImVec2(0.0f, gap * 0.5f));

            char score_buf[128];
            std::snprintf(score_buf, sizeof(score_buf), "答对 %zu / %zu 题   ·   已同步至记忆牌组复习计划",
                          correct, total);
            wrapped_text(score_buf, pal.ink_secondary);

            ImGui::Dummy(ImVec2(0.0f, gap * 2.0f));
            const bool stack = avail < 380.0f * s;
            const float w1 = stack ? avail : std::min(200.0f * s, avail * 0.48f);
            const float w2 = stack ? avail : std::min(150.0f * s, avail * 0.35f);

            if (selected + 1 < lessons.size()) {
                const char* next_lbl = is_beginner ? "进入下一课 →" : "进入下一篇 →";
                if (primary_action(next_lbl, ImVec2(w1, btn_h))) {
                    ++selected;
                    g_guide.quiz.start(0);
                }
            } else if (is_beginner) {
                if (primary_action("开始实战练习 →", ImVec2(w1, btn_h))) {
                    g_guide.quiz.start(0);
                    app.start_drill(DrillMode::RandomMatch, PhaseFilter::Any, false);
                }
            } else if (on_switch_to_srs) {
                if (primary_action("进入整组闪卡复习 →", ImVec2(w1, btn_h))) {
                    g_guide.quiz.start(0);
                    on_switch_to_srs();
                }
            }

            if (!stack) ImGui::SameLine(0.0f, 12.0f);
            else ImGui::Dummy(ImVec2(0.0f, 8.0f));

            if (secondary_action("重测本课", ImVec2(w2, btn_h))) {
                g_guide.quiz.start(lesson.flashcards.size());
                g_guide.reset_quiz_scroll = true;
            }
        } else {
            const size_t idx = g_guide.quiz.answered();
            const auto& card = lesson.flashcards[idx];
            const auto prog = app.deck_repo().get_progress(card.uuid);

            heading(card.question, fonts().heading, pal.ink_primary);

            if (!card.hand_code.empty()) {
                if (auto parsed = parse_hand(card.hand_code); parsed.has_value()) {
                    ImGui::Dummy(ImVec2(0.0f, gap));
                    const float tw = std::min(40.0f * s, std::max(22.0f, (avail - 24.0f) / 14.0f));
                    const int max_row = std::max(1, static_cast<int>((avail + 3.0f) / (tw + 3.0f)));
                    draw_tile_strip("quiz_hand", parsed->to_sorted_tiles(), tw, tw * 1.40f, card.void_suit, max_row);
                }
            } else if (idx < lesson.flashcard_tile_samples.size() && !lesson.flashcard_tile_samples[idx].empty()) {
                ImGui::Dummy(ImVec2(0.0f, gap));
                draw_tile_samples_tray("quiz_samples", lesson.flashcard_tile_samples[idx], avail, 36.0f * s, 50.0f * s);
            }

            ImGui::Dummy(ImVec2(0.0f, gap * 1.6f));

            const bool shortcuts_allowed = !app.settings_open && !app.pause_menu_open && !app.ruleset_picker_open;

            if (g_guide.quiz.revealed()) {
                ImGui::Separator();
                ImGui::Dummy(ImVec2(0.0f, gap * 1.2f));

                if (!card.answer_tiles.empty()) {
                    auto ans_tiles = parse_tile_list(card.answer_tiles);
                    if (!ans_tiles.empty()) {
                        ImGui::PushFont(safe_font(fonts().bold));
                        ImGui::TextColored(pal.sem_optimal, "参考牌例：");
                        ImGui::PopFont();
                        ImGui::Dummy(ImVec2(0.0f, 4.0f));
                        const float tw = std::min(36.0f * s, std::max(22.0f, avail - 12.0f));
                        const int max_row = std::max(1, static_cast<int>((avail + 3.0f) / (tw + 3.0f)));
                        draw_tile_strip("quiz_ans", ans_tiles, tw, tw * 1.40f, Suit::None, max_row);
                        ImGui::Dummy(ImVec2(0.0f, gap));
                    }
                }

                wrapped_text(card.answer_text, pal.ink_primary);
                ImGui::Dummy(ImVec2(0.0f, gap * 1.8f));

                const bool keys = LayoutContext::current().show_shortcuts();
                const std::string again_lbl = std::string(keys ? "1 还不熟 (" : "还不熟 (") +
                    SrsScheduler::preview_interval_label(prog, ReviewGrade::Again) + ")###quiz_again";
                const std::string good_lbl = std::string(keys ? "2 已掌握 (" : "已掌握 (") +
                    SrsScheduler::preview_interval_label(prog, ReviewGrade::Good) + ")###quiz_good";

                const bool stack_btns = avail < 360.0f * s;
                const float bw = stack_btns ? avail : (avail - 12.0f) * 0.5f;

                bool chose_again = styled_button(again_lbl.c_str(), ImVec2(bw, btn_h),
                                                 pal.sem_flaw_bg, pal.card_hover, pal.card_active, pal.sem_flaw);
                if (!stack_btns) ImGui::SameLine(0.0f, 12.0f);
                else ImGui::Dummy(ImVec2(0.0f, 8.0f));
                bool chose_good = styled_button(good_lbl.c_str(), ImVec2(bw, btn_h),
                                                pal.sem_optimal_bg, pal.card_hover, pal.card_active, pal.sem_optimal);

                if (shortcuts_allowed) {
                    if (ImGui::IsKeyPressed(ImGuiKey_1, false)) chose_again = true;
                    else if (ImGui::IsKeyPressed(ImGuiKey_2, false)) chose_good = true;
                }

                if (chose_good || chose_again) {
                    app.grade_memory_card(card.uuid, chose_good ? ReviewGrade::Good : ReviewGrade::Again);
                    g_guide.quiz.answer(chose_good);
                    g_guide.reset_quiz_scroll = true;
                }
            } else {
                const float bw = std::min(avail, 220.0f * s);
                const bool clicked = primary_action(LayoutContext::current().show_shortcuts() ? "显示答案 (Space)" : "显示答案",
                                                    ImVec2(bw, btn_h));
                const bool space = shortcuts_allowed && ImGui::IsKeyPressed(ImGuiKey_Space, false);
                if (clicked || space) g_guide.quiz.reveal();
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();
}

} // namespace

void reset_study_guide_view(const AppController& app,
                            const std::string& deck_id,
                            const std::string& jump_to_source_doc) {
    g_guide.active_deck_id = deck_id;
    g_guide.quiz.start(0);
    const auto& lessons = get_deck_lessons(app, deck_id);
    if (!jump_to_source_doc.empty()) {
        for (size_t i = 0; i < lessons.size(); ++i) {
            if (lessons[i].source_file == jump_to_source_doc) {
                g_guide.selected_by_deck[deck_id] = i;
                break;
            }
        }
    }
}

std::size_t deck_lesson_count(const AppController& app, const std::string& deck_id) {
    return get_deck_lessons(app, deck_id).size();
}

std::size_t beginner_lesson_count(const AppController& app) {
    return deck_lesson_count(app, "deck_builtin_beginner");
}

void render_study_guide_content(AppController& app,
                                const std::string& deck_id,
                                const std::function<void()>& on_switch_to_srs) {
    if (g_guide.active_deck_id != deck_id) {
        g_guide.active_deck_id = deck_id;
        g_guide.quiz.start(0);
    }

    const auto& lessons = get_deck_lessons(app, deck_id);
    size_t& selected = g_guide.selected_by_deck[deck_id];
    if (selected >= lessons.size()) selected = 0;

    const auto& pal = palette();
    ImFont* small_font = safe_font(fonts().small);
    ImGui::PushFont(safe_font(fonts().body));
    const float gap = ImGui::GetFontSize() * 0.6f;

    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    if (ImGui::BeginChild("##beginner_course", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        const float region_w = ImGui::GetContentRegionAvail().x;
        const float chrome_pad_x = std::min(28.0f, region_w * 0.06f);
        const float chrome_w = std::max(1.0f, region_w - chrome_pad_x * 2.0f);

        if (lessons.empty()) {
            ImGui::SetCursorPos(ImVec2(chrome_pad_x, 20.0f));
            ImGui::BeginGroup();
            const char* empty_msg = (deck_id == "deck_builtin_beginner")
                ? "未找到入门课程。请检查程序目录中的内置知识库，再从设置重新加载。"
                : "未找到当前牌组的讲义文档。请检查知识库目录或从设置重新加载。";
            wrapped_text(empty_msg, pal.ink_secondary);
            ImGui::EndGroup();
        } else {
            bool exited_quiz = false;
            if (g_guide.quiz.total() != 0) {
                const auto& lesson = lessons[selected];
                ImGui::SetCursorPos(ImVec2(chrome_pad_x, 12.0f));
                ImGui::BeginGroup();

                const float back_h = std::max(30.0f, small_font->FontSize + 10.0f);
                if (secondary_action("返回本课", ImVec2(0.0f, back_h))) {
                    g_guide.quiz.start(0);
                    exited_quiz = true;
                }
                const std::string header_label = lesson.title + " · 本课自测";
                const float lbl_w = safe_font(fonts().bold)->CalcTextSizeA(
                    safe_font(fonts().bold)->FontSize, FLT_MAX, 0.0f, header_label.c_str()).x;
                if (ImGui::GetItemRectSize().x + 16.0f + lbl_w <= chrome_w) {
                    ImGui::SameLine(0.0f, 16.0f);
                    ImGui::AlignTextToFramePadding();
                } else {
                    ImGui::Dummy(ImVec2(0.0f, 4.0f));
                }
                ImGui::PushFont(safe_font(fonts().bold));
                ImGui::PushTextWrapPos(chrome_pad_x + chrome_w);
                ImGui::TextColored(pal.ink_primary, "%s", header_label.c_str());
                ImGui::PopTextWrapPos();
                ImGui::PopFont();

                ImGui::Dummy(ImVec2(0.0f, 8.0f));
                ImGui::PushFont(small_font);
                if (g_guide.quiz.complete()) {
                    ImGui::TextColored(pal.sem_optimal, "自测已完成   ·   答对 %zu / %zu 题",
                                       g_guide.quiz.correct(), g_guide.quiz.total());
                } else {
                    ImGui::TextColored(pal.ink_secondary, "第 %zu / %zu 题   ·   本轮已掌握 %zu 题",
                                       g_guide.quiz.answered() + 1, g_guide.quiz.total(), g_guide.quiz.correct());
                }
                ImGui::PopFont();

                const float ratio = g_guide.quiz.total() > 0
                                        ? static_cast<float>(g_guide.quiz.answered()) / static_cast<float>(g_guide.quiz.total())
                                        : 0.0f;
                const ImVec2 bp0 = ImGui::GetCursorScreenPos();
                const float bh = 4.0f;
                ImGui::Dummy(ImVec2(chrome_w, bh));
                ImDrawList* cdl = ImGui::GetWindowDrawList();
                cdl->AddRectFilled(bp0, ImVec2(bp0.x + chrome_w, bp0.y + bh),
                                   ImGui::ColorConvertFloat4ToU32(pal.card_bg), 2.0f);
                if (ratio > 0.0f) {
                    const ImVec4 col = g_guide.quiz.complete() ? pal.sem_optimal : pal.accent_primary;
                    cdl->AddRectFilled(bp0, ImVec2(bp0.x + chrome_w * std::clamp(ratio, 0.0f, 1.0f), bp0.y + bh),
                                       ImGui::ColorConvertFloat4ToU32(col), 2.0f);
                }
                ImGui::EndGroup();

                ImGui::Dummy(ImVec2(0.0f, 10.0f));
                ImGui::Separator();
            }

            if (g_guide.quiz.total() != 0) {
                draw_quiz(app, deck_id, lessons, selected, gap, on_switch_to_srs);
            } else {
                if (!exited_quiz) {
                    ImGui::SetCursorPos(ImVec2(chrome_pad_x, 12.0f));
                    ImGui::BeginGroup();
                    draw_lesson_step_bar(app, deck_id, lessons, selected, chrome_w);
                    ImGui::EndGroup();

                    ImGui::Dummy(ImVec2(0.0f, 10.0f));
                    ImGui::Separator();
                }
                draw_lesson(app, deck_id, lessons, selected, gap, on_switch_to_srs);
            }
        }
    }
    ImGui::EndChild();

    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

} // namespace mt::ui
