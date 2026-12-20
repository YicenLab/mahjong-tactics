#include "coach/knowledge_base.hpp"
#include "ui/beginner_course_internal.hpp"
#include "ui/layout_context.hpp"
#include "ui/theme.hpp"
#include "ui/tile_renderer.hpp"
#include "ui/ui_widgets.hpp"

#include <algorithm>
#include <cfloat>
#include <string_view>

namespace mt::ui::course_detail {

ImFont* safe_font(ImFont* f) { return widgets::font_or_default(f); }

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

bool primary_action(const char* label, ImVec2 size) {
    const auto& pal = palette();
    return styled_button(label, size, pal.accent_primary, pal.accent_hover, pal.accent_active, pal.accent_ink);
}

bool secondary_action(const char* label, ImVec2 size) {
    const auto& pal = palette();
    return styled_button(label, size, pal.card_bg, pal.card_hover, pal.card_active, pal.ink_primary);
}

namespace {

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

bool strip_quick_note_prefix(const BeginnerBlock& src, BeginnerBlock& out) {
    constexpr std::string_view kPrefixZh = "速记：";
    constexpr std::string_view kPrefixAscii = "速记:";
    std::string_view prefix;
    if (src.text.starts_with(kPrefixZh)) prefix = kPrefixZh;
    else if (src.text.starts_with(kPrefixAscii)) prefix = kPrefixAscii;
    else return false;

    out = src;
    out.text.erase(0, prefix.size());
    while (!out.text.empty() && out.text.front() == ' ') out.text.erase(0, 1);

    size_t to_strip = prefix.size();
    for (auto& span : out.spans) {
        if (to_strip == 0) break;
        if (span.text.empty()) continue;
        const size_t n = std::min(to_strip, span.text.size());
        span.text.erase(0, n);
        to_strip -= n;
    }
    for (auto& span : out.spans) {
        if (span.text.empty()) continue;
        while (!span.text.empty() && span.text.front() == ' ') span.text.erase(0, 1);
        break;
    }
    return !out.text.empty();
}

void draw_callout_box(const char* badge_label,
                      const std::vector<const BeginnerBlock*>& blocks,
                      float avail_w,
                      float gap,
                      bool compact) {
    if (blocks.empty()) return;
    const auto& pal = palette();
    const float pad_x = compact ? 14.0f : 18.0f;
    const float pad_y = compact ? 10.0f : 14.0f;
    const float inner_w = std::max(40.0f, avail_w - pad_x * 2.0f);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImDrawListSplitter splitter;
    splitter.Split(dl, 2);
    splitter.SetCurrentChannel(dl, 1);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos(ImVec2(p0.x + pad_x, p0.y + pad_y));
    ImGui::BeginGroup();
    draw_pill_badge(badge_label, pal.accent_primary, 0.16f);
    ImGui::Dummy(ImVec2(0.0f, gap * (compact ? 0.45f : 0.7f)));
    for (size_t k = 0; k < blocks.size(); ++k) {
        const std::string pfx = "callout_tiles_" + std::to_string(k);
        ImGui::PushID(static_cast<int>(k));
        draw_text_block(*blocks[k], inner_w, gap * 0.85f, pfx.c_str());
        ImGui::PopID();
    }
    ImGui::EndGroup();

    const ImVec2 item_max = ImGui::GetItemRectMax();
    const ImVec2 p1(p0.x + avail_w, item_max.y + pad_y);

    splitter.SetCurrentChannel(dl, 0);
    dl->AddRectFilled(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.card_bg), compact ? 10.0f : 12.0f);
    dl->AddRect(p0, p1, ImGui::ColorConvertFloat4ToU32(pal.hairline), compact ? 10.0f : 12.0f, 0, 1.0f);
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
        ImGui::BeginGroup();
        draw_tile_strip(uid.c_str(), tiles, tw, th, Suit::None, max_per_row);
        ImGui::EndGroup();
        if (LayoutContext::current().pointer == PointerMode::Mouse && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", cell_text.c_str());
        }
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

} // namespace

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
        const float group_w = std::min(inner_w, strip_w);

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
        ImGui::EndGroup();
        if (LayoutContext::current().pointer == PointerMode::Mouse && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", sample.label.c_str());
        }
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

void draw_topic(const BeginnerTopic& topic, float gap) {
    const auto& pal = palette();

    heading(topic.heading, fonts().bold, pal.ink_primary);
    ImGui::Dummy(ImVec2(0.0f, gap * 0.7f));

    for (size_t i = 0; i < topic.blocks.size(); ++i) {
        const auto& block = topic.blocks[i];
        ImGui::PushID(static_cast<int>(i));

        if (block.kind == BeginnerBlockKind::Subheading && is_core_takeaway_heading(block.text)) {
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
                draw_callout_box("核心结论", takeaway, ImGui::GetContentRegionAvail().x, gap, false);
                ImGui::Dummy(ImVec2(0.0f, gap * 0.6f));
                ImGui::PopID();
                i = j - 1;
                continue;
            }
        }

        switch (block.kind) {
            case BeginnerBlockKind::Subheading:
                if (i != 0) ImGui::Dummy(ImVec2(0.0f, gap * (block.nested ? 0.75f : 1.1f)));
                heading(block.text, fonts().bold, block.nested ? pal.ink_primary : pal.accent_primary);
                ImGui::Dummy(ImVec2(0.0f, gap * (block.nested ? 0.25f : 0.35f)));
                break;
            case BeginnerBlockKind::Bullet:
                draw_text_block(block, ImGui::GetContentRegionAvail().x, gap, "bul_tiles");
                break;
            case BeginnerBlockKind::NumberedItem:
                draw_text_block(block, ImGui::GetContentRegionAvail().x, gap, "num_tiles");
                break;
            case BeginnerBlockKind::Paragraph: {
                BeginnerBlock quick_note;
                if (strip_quick_note_prefix(block, quick_note)) {
                    draw_callout_box("速记", {&quick_note}, ImGui::GetContentRegionAvail().x, gap, true);
                    ImGui::Dummy(ImVec2(0.0f, gap * 0.55f));
                } else {
                    draw_text_block(block, ImGui::GetContentRegionAvail().x, gap, "para_tiles");
                }
                break;
            }
            case BeginnerBlockKind::Table:
                ImGui::Dummy(ImVec2(0.0f, gap * 0.3f));
                draw_table(block, gap);
                ImGui::Dummy(ImVec2(0.0f, gap * 0.7f));
                break;
        }
        ImGui::PopID();
    }
}

} // namespace mt::ui::course_detail
