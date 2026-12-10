#include "coach/beginner_course.hpp"

#include "coach/knowledge_base.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>
#include <string_view>
#include <utility>

namespace mt {

namespace {

std::string_view trim(std::string_view text) {
    constexpr std::string_view whitespace = " \t\r";
    const auto first = text.find_first_not_of(whitespace);
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(whitespace) - first + 1);
}

std::string normalize_line_breaks(std::string_view markdown) {
    std::string out;
    out.reserve(markdown.size());
    size_t i = 0;
    while (i < markdown.size()) {
        if (markdown[i] == '<' && i + 3 < markdown.size() &&
            std::tolower(static_cast<unsigned char>(markdown[i + 1])) == 'b' &&
            std::tolower(static_cast<unsigned char>(markdown[i + 2])) == 'r') {
            size_t j = i + 3;
            while (j < markdown.size() && (markdown[j] == ' ' || markdown[j] == '\t' || markdown[j] == '/')) ++j;
            if (j < markdown.size() && markdown[j] == '>') {
                out.push_back('\n');
                i = j + 1;
                continue;
            }
        }
        out.push_back(markdown[i]);
        ++i;
    }
    return out;
}

std::string plain_text(std::string_view markdown) {
    std::string text = normalize_line_breaks(markdown);
    for (const std::string_view marker : {"**", "`"}) {
        for (auto pos = text.find(marker); pos != std::string::npos; pos = text.find(marker, pos)) {
            text.erase(pos, marker.size());
        }
    }
    return text;
}

std::vector<BeginnerTextSpan> parse_spans(std::string_view raw_markdown) {
    const std::string normalized = normalize_line_breaks(raw_markdown);
    const std::string_view markdown = normalized;
    std::vector<BeginnerTextSpan> spans;
    auto append = [&](std::string_view chunk, bool strong, bool code) {
        if (chunk.empty()) return;
        if (!spans.empty() && spans.back().strong == strong && spans.back().code == code) {
            spans.back().text.append(chunk);
        } else {
            spans.push_back({std::string(chunk), strong, code});
        }
    };

    size_t i = 0;
    while (i < markdown.size()) {
        if (markdown.substr(i).starts_with("**")) {
            const size_t close = markdown.find("**", i + 2);
            if (close != std::string_view::npos) {
                append(markdown.substr(i + 2, close - (i + 2)), true, false);
                i = close + 2;
                continue;
            }
            i += 2;
            continue;
        }
        if (markdown[i] == '`') {
            const size_t close = markdown.find('`', i + 1);
            if (close != std::string_view::npos) {
                append(markdown.substr(i + 1, close - (i + 1)), false, true);
                i = close + 1;
                continue;
            }
            ++i;
            continue;
        }
        const size_t next_strong = markdown.find("**", i);
        const size_t next_code = markdown.find('`', i);
        const size_t next = std::min(next_strong, next_code);
        if (next == std::string_view::npos) {
            append(markdown.substr(i), false, false);
            break;
        }
        append(markdown.substr(i, next - i), false, false);
        i = next;
    }
    return spans;
}

std::vector<std::string> raw_table_row(std::string_view line) {
    line.remove_prefix(1);
    if (line.ends_with('|')) line.remove_suffix(1);

    std::vector<std::string> cells;
    for (auto separator = line.find('|'); separator != std::string_view::npos; separator = line.find('|')) {
        cells.emplace_back(trim(line.substr(0, separator)));
        line.remove_prefix(separator + 1);
    }
    cells.emplace_back(trim(line));
    return cells;
}

bool is_table_separator(const std::vector<std::string>& cells) {
    return std::ranges::all_of(cells, [](const std::string& cell) {
        return cell.find_first_not_of("-: \t") == std::string::npos;
    });
}

bool is_numbered_item(std::string_view line) {
    const auto end = line.find_first_not_of("0123456789");
    return end != 0 && end != std::string_view::npos && line.substr(end).starts_with(". ");
}

std::vector<BeginnerTileSample> extract_cell_tile_samples(std::string_view raw_cell) {
    const std::string stripped = plain_text(trim(raw_cell));
    if (auto whole = parse_strict_tile_code(stripped); !whole.empty()) {
        return {{stripped, std::move(whole)}};
    }
    return extract_tile_samples(raw_cell, false);
}

struct RawBlock {
    BeginnerBlockKind kind;
    std::string raw_text;
    std::vector<std::vector<std::string>> raw_rows;
    bool nested = false;
};

std::vector<BeginnerBlock> theory_blocks(const std::string& markdown) {
    using Kind = BeginnerBlockKind;
    std::vector<RawBlock> raw_blocks;
    std::istringstream input(markdown);
    std::string raw_line;
    bool skip_flashcards = false;
    bool separated = true;

    while (std::getline(input, raw_line)) {
        bool indented = false;
        int leading_spaces = 0;
        for (char ch : raw_line) {
            if (ch == '\t') {
                indented = true;
                break;
            }
            if (ch == ' ') {
                ++leading_spaces;
            } else {
                break;
            }
        }
        if (leading_spaces >= 2) indented = true;

        const auto line = trim(raw_line);
        if (line.empty()) {
            separated = true;
            continue;
        }
        if (line.starts_with("### ")) {
            const auto heading = trim(line.substr(4));
            skip_flashcards = heading == "记忆闪卡";
            if (!skip_flashcards) raw_blocks.push_back({Kind::Subheading, std::string(heading), {}, false});
            continue;
        }
        if (skip_flashcards) continue;

        if (line.starts_with('|')) {
            auto cells = raw_table_row(line);
            if (is_table_separator(cells)) continue;
            const bool all_empty = std::ranges::all_of(cells, [](const std::string& c) { return c.empty(); });
            if (all_empty) continue;
            if (separated || raw_blocks.empty() || raw_blocks.back().kind != Kind::Table) {
                raw_blocks.push_back({Kind::Table, {}, {}, false});
            }
            raw_blocks.back().raw_rows.push_back(std::move(cells));
        } else if (line.starts_with("- ")) {
            raw_blocks.push_back({Kind::Bullet, std::string(line.substr(2)), {}, indented});
        } else if (is_numbered_item(line)) {
            raw_blocks.push_back({Kind::NumberedItem, std::string(line), {}, false});
        } else if (!separated && !raw_blocks.empty() && raw_blocks.back().kind == Kind::Paragraph) {
            raw_blocks.back().raw_text += ' ';
            raw_blocks.back().raw_text += line;
        } else {
            raw_blocks.push_back({Kind::Paragraph, std::string(line), {}, false});
        }
        separated = false;
    }

    std::vector<BeginnerBlock> blocks;
    blocks.reserve(raw_blocks.size());
    for (auto& rb : raw_blocks) {
        BeginnerBlock b{};
        b.kind = rb.kind;
        b.nested = rb.nested;
        if (rb.kind == Kind::Table) {
            b.rows.reserve(rb.raw_rows.size());
            b.table_cell_samples.reserve(rb.raw_rows.size());
            for (size_t r = 0; r < rb.raw_rows.size(); ++r) {
                std::vector<std::string> plain_row;
                std::vector<std::vector<BeginnerTileSample>> row_samples;
                plain_row.reserve(rb.raw_rows[r].size());
                row_samples.reserve(rb.raw_rows[r].size());
                for (const auto& cell : rb.raw_rows[r]) {
                    plain_row.push_back(plain_text(cell));
                    if (r == 0) {
                        row_samples.emplace_back();
                    } else {
                        row_samples.push_back(extract_cell_tile_samples(cell));
                    }
                }
                b.rows.push_back(std::move(plain_row));
                b.table_cell_samples.push_back(std::move(row_samples));
            }
        } else {
            b.text = plain_text(rb.raw_text);
            b.spans = parse_spans(rb.raw_text);
            if (rb.kind != Kind::Subheading) {
                b.tile_samples = extract_tile_samples(rb.raw_text, false);
            }
        }
        blocks.push_back(std::move(b));
    }
    return blocks;
}

std::string lesson_title(std::string_view source_file) {
    constexpr std::pair<std::string_view, std::string_view> titles[] = {
        {"00a_入门认牌与行牌.md", "认牌与行牌"},
        {"00b_入门胡牌与听牌.md", "胡牌与听牌"},
        {"00c_入门拆搭与攻守.md", "拆搭与攻守"},
        {"00a_入门换三张定缺与血战.md", "川麻开局与血战"},
        {"00b_入门番型杠分与流局.md", "川麻番型与结算"},
    };
    for (const auto& [filename, title] : titles) {
        if (source_file == filename) return std::string(title);
    }
    if (source_file.ends_with(".md")) source_file.remove_suffix(3);
    size_t i = 0;
    while (i < source_file.size() && source_file[i] >= '0' && source_file[i] <= '9') ++i;
    if (i > 0) {
        if (i < source_file.size() && source_file[i] >= 'a' && source_file[i] <= 'z') ++i;
        if (i < source_file.size() && (source_file[i] == '_' || source_file[i] == ' ')) {
            source_file.remove_prefix(i + 1);
        }
    }
    return std::string(trim(source_file));
}

bool entry_matches_deck(const KbEntry& entry, std::string_view deck_id) {
    if (deck_id == "deck_builtin_beginner") {
        return entry.layer == KbLayer::GeneralBuiltin && entry.category == "beginner";
    }
    if (deck_id == "deck_builtin_advanced") {
        return entry.layer == KbLayer::GeneralBuiltin && entry.category != "beginner";
    }
    if (deck_id == "deck_personal_tenpai") {
        return entry.layer != KbLayer::GeneralBuiltin &&
               (entry.source_file.find("听牌") != std::string::npos ||
                entry.source_file.find("必须记") != std::string::npos);
    }
    if (deck_id == "deck_personal_koujue") {
        return entry.layer != KbLayer::GeneralBuiltin &&
               entry.source_file.find("听牌") == std::string::npos &&
               entry.source_file.find("必须记") == std::string::npos;
    }
    return false;
}

Suit parse_strict_suit_suffix(std::string_view suffix) {
    if (suffix == "m" || suffix == "M" || suffix == "万" || suffix == "萬") return Suit::Wan;
    if (suffix == "p" || suffix == "P" || suffix == "筒" || suffix == "饼") return Suit::Tong;
    if (suffix == "s" || suffix == "S" || suffix == "条" || suffix == "索") return Suit::Tiao;
    return Suit::None;
}

int lesson_sort_rank(std::string_view deck_id, std::string_view source_file) {
    if (deck_id == "deck_builtin_advanced") {
        constexpr std::string_view kAdvOrder[] = {
            "01_孤立牌与五搭六搭进阶.md",
            "02_复合形与多面听速查.md",
            "03_一向听结构与改良策略.md",
            "04_换三张博弈与情报反推.md",
            "01_定缺决策树.md",
            "08_川麻局势把握与缺门格局.md",
            "05_碰杠收益与刮风下雨风控.md",
            "03_川麻大番与转章策略.md",
            "02_读牌河与筋壁防守.md",
            "07_牌河进阶读牌与粗算精算.md",
            "06_残局查大叫退税与海底防炮.md",
        };
        for (size_t i = 0; i < std::size(kAdvOrder); ++i) {
            if (source_file == kAdvOrder[i]) return static_cast<int>(i);
        }
    } else if (deck_id == "deck_personal_koujue") {
        constexpr std::string_view kKoujueOrder[] = {
            "麻将口诀.md",
            "麻将选叫.md",
            "盯防对象.md",
        };
        for (size_t i = 0; i < std::size(kKoujueOrder); ++i) {
            if (source_file == kKoujueOrder[i]) return static_cast<int>(i);
        }
    }
    return 100;
}

} // namespace

std::vector<TileId> parse_strict_tile_code(std::string_view code) {
    code = trim(code);
    if (code.empty()) return {};

    std::vector<TileId> tiles;
    std::array<uint8_t, kMaxTileTypes> counts{};

    size_t i = 0;
    while (i < code.size()) {
        while (i < code.size() && (code[i] == ' ' || code[i] == '\t' || code[i] == '+')) ++i;
        if (i >= code.size()) break;

        size_t end = i;
        while (end < code.size() && code[end] != ' ' && code[end] != '\t' && code[end] != '+') ++end;
        const std::string_view token = code.substr(i, end - i);

        size_t d = 0;
        while (d < token.size() && token[d] >= '1' && token[d] <= '9') ++d;
        if (d == 0 || d >= token.size()) return {};

        const Suit suit = parse_strict_suit_suffix(token.substr(d));
        if (suit == Suit::None) return {};

        for (size_t k = 0; k < d; ++k) {
            const TileId tid = make_tile(suit, token[k] - '0');
            if (!is_valid_tile(tid) || counts[tid] >= 4) return {};
            ++counts[tid];
            tiles.push_back(tid);
            if (tiles.size() > 18) return {};
        }
        i = end;
    }
    return tiles;
}

std::vector<BeginnerTileSample> extract_tile_samples(std::string_view markdown, bool allow_single_tile) {
    const size_t min_tiles = allow_single_tile ? 1 : 2;
    std::vector<BeginnerTileSample> raw_samples;

    size_t pos = 0;
    while (pos < markdown.size()) {
        const size_t open = markdown.find('`', pos);
        if (open == std::string_view::npos) break;
        const size_t close = markdown.find('`', open + 1);
        if (close == std::string_view::npos) break;

        const std::string_view code = trim(markdown.substr(open + 1, close - open - 1));
        if (auto tiles = parse_strict_tile_code(code); tiles.size() >= min_tiles) {
            const std::string label(code);
            const bool dup = std::ranges::any_of(raw_samples, [&](const BeginnerTileSample& s) {
                return s.label == label;
            });
            if (!dup) raw_samples.push_back({label, std::move(tiles)});
        }
        pos = close + 1;
    }

    if (raw_samples.empty()) return raw_samples;

    // When a block explains a complete hand (8+ tiles) alongside its individual melds,
    // surface the complete hand(s) cleanly so the visual strip stays focused and uncluttered.
    const bool has_full_hand = std::ranges::any_of(raw_samples, [](const BeginnerTileSample& s) {
        return s.tiles.size() >= 8;
    });
    if (has_full_hand) {
        std::vector<BeginnerTileSample> full_only;
        for (auto& s : raw_samples) {
            if (s.tiles.size() >= 8) full_only.push_back(std::move(s));
        }
        return full_only;
    }

    if (raw_samples.size() > 5) raw_samples.resize(5);
    return raw_samples;
}

bool deck_has_study_guide(std::string_view deck_id) {
    return deck_id == "deck_builtin_beginner" ||
           deck_id == "deck_builtin_advanced" ||
           deck_id == "deck_personal_tenpai" ||
           deck_id == "deck_personal_koujue";
}

std::vector<BeginnerLesson> build_deck_lessons(const KnowledgeBase& kb, std::string_view deck_id) {
    if (!deck_has_study_guide(deck_id)) return {};

    std::vector<BeginnerLesson> lessons;
    for (const auto& entry : kb.all_entries()) {
        if (!entry_matches_deck(entry, deck_id)) continue;
        auto blocks = theory_blocks(entry.body);
        if (blocks.empty()) continue;

        auto lesson = std::ranges::find(lessons, entry.source_file, &BeginnerLesson::source_file);
        if (lesson == lessons.end()) {
            lessons.push_back({entry.source_file, lesson_title(entry.source_file), {}, {}, {}});
            lesson = lessons.end() - 1;
        }
        lesson->topics.push_back({entry.heading, std::move(blocks)});
    }

    if (lessons.empty()) return lessons;
    std::stable_sort(lessons.begin(), lessons.end(), [&](const BeginnerLesson& a, const BeginnerLesson& b) {
        return lesson_sort_rank(deck_id, a.source_file) < lesson_sort_rank(deck_id, b.source_file);
    });
    for (auto& card : kb.extract_seed_flashcards()) {
        if (card.deck_id != deck_id) continue;
        auto lesson = std::ranges::find(lessons, card.source_doc, &BeginnerLesson::source_file);
        if (lesson != lessons.end()) {
            auto q_samples = extract_tile_samples(card.question, false);
            card.question = plain_text(card.question);
            card.answer_text = plain_text(card.answer_text);
            lesson->flashcards.push_back(std::move(card));
            lesson->flashcard_tile_samples.push_back(std::move(q_samples));
        }
    }
    return lessons;
}

std::vector<BeginnerLesson> build_beginner_lessons(const KnowledgeBase& kb) {
    return build_deck_lessons(kb, "deck_builtin_beginner");
}

void BeginnerQuiz::start(std::size_t total) {
    total_ = total;
    answered_ = 0;
    correct_ = 0;
    revealed_ = false;
}

void BeginnerQuiz::reveal() {
    if (answered_ < total_) revealed_ = true;
}

void BeginnerQuiz::answer(bool recalled) {
    if (!revealed_) return;
    ++answered_;
    if (recalled) ++correct_;
    revealed_ = false;
}

} // namespace mt
