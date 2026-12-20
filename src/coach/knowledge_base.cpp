#include "coach/knowledge_base.hpp"

#include "core/shanten.hpp"
#include "core/ukeire.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <set>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace mt {

std::string kb_layer_badge(KbLayer layer, const std::string& scope) {
    switch (layer) {
        case KbLayer::PersonalLive:    return "[雀理手札 · 实时]";
        case KbLayer::PersonalBuiltin: return "[雀理手札 · 内置]";
        case KbLayer::GeneralBuiltin:
            if (scope == "sichuan") return "[通用进阶 · 川麻知识库]";
            return "[通用进阶 · 通用牌理]";
    }
    return "[知识库]";
}

namespace {

std::string path_to_utf8(const std::filesystem::path& p) {
    auto u8 = p.u8string();
    return std::string(reinterpret_cast<const char*>(u8.data()), u8.size());
}

std::string trim(std::string_view sv) {
    size_t s = 0;
    while (s < sv.size() && std::isspace(static_cast<unsigned char>(sv[s]))) ++s;
    size_t e = sv.size();
    while (e > s && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
    return std::string(sv.substr(s, e - s));
}

std::string to_ascii_lower(std::string_view sv) {
    std::string out(sv);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

std::string read_utf8_file(const std::filesystem::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs.is_open()) return "";
    std::ostringstream oss;
    oss << ifs.rdbuf();
    std::string content = oss.str();
    // Strip UTF-8 BOM if present
    if (content.size() >= 3 &&
        static_cast<unsigned char>(content[0]) == 0xEF &&
        static_cast<unsigned char>(content[1]) == 0xBB &&
        static_cast<unsigned char>(content[2]) == 0xBF) {
        content.erase(0, 3);
    }
    return content;
}

std::vector<std::string> split_lines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream iss(text);
    std::string line;
    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(line);
    }
    return lines;
}

std::vector<std::string> split_table_cells(const std::string& line) {
    std::vector<std::string> cells;
    std::string cur;
    std::string t = trim(line);
    if (t.empty() || t.front() != '|') return cells;
    size_t start = 1;
    size_t end = (t.back() == '|') ? t.size() - 1 : t.size();
    for (size_t i = start; i < end; ++i) {
        if (t[i] == '|') {
            cells.push_back(trim(cur));
            cur.clear();
        } else {
            cur.push_back(t[i]);
        }
    }
    cells.push_back(trim(cur));
    return cells;
}

bool is_separator_row(const std::vector<std::string>& cells) {
    if (cells.empty()) return false;
    for (const auto& c : cells) {
        if (c.empty()) continue;
        for (char ch : c) {
            if (ch != '-' && ch != ':' && ch != ' ') return false;
        }
    }
    return true;
}

bool contains(std::string_view haystack, std::string_view needle) {
    return !needle.empty() && haystack.find(needle) != std::string_view::npos;
}

int count_occurrences(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return 0;
    int count = 0;
    size_t pos = 0;
    while ((pos = haystack.find(needle, pos)) != std::string_view::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

int parse_first_int(const std::string& s) {
    std::string digits;
    for (char ch : s) {
        if (ch >= '0' && ch <= '9') digits.push_back(ch);
        else if (!digits.empty()) break;
    }
    if (digits.empty()) return -1;
    try { return std::stoi(digits); } catch (...) { return -1; }
}

std::string fnv1a_hex12(std::string_view text) {
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char ch : text) {
        h ^= static_cast<uint64_t>(ch);
        h *= 1099511628211ULL;
    }
    char buf[20];
    std::snprintf(buf, sizeof(buf), "%012llx", static_cast<unsigned long long>(h & 0xFFFFFFFFFFFFULL));
    return std::string(buf);
}

std::vector<std::string> split_multi_delims(std::string_view text, std::initializer_list<std::string_view> delims) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t best_pos = std::string_view::npos;
        size_t best_len = 0;
        for (const auto d : delims) {
            const size_t p = text.find(d, start);
            if (p != std::string_view::npos && (best_pos == std::string_view::npos || p < best_pos)) {
                best_pos = p;
                best_len = d.size();
            }
        }
        if (best_pos == std::string_view::npos) {
            std::string tok = trim(text.substr(start));
            if (!tok.empty()) out.push_back(std::move(tok));
            break;
        }
        std::string tok = trim(text.substr(start, best_pos - start));
        if (!tok.empty()) out.push_back(std::move(tok));
        start = best_pos + best_len;
    }
    return out;
}

enum class SectionAuditMode : uint8_t {
    Default = 0,
    TwoMeldsNoPair = 1,
    Off = 2
};

enum class SectionSplitMode : uint8_t {
    Auto = 0,
    H2 = 1,
    H3 = 2
};

struct SectionMeta {
    bool has_id = false;
    std::string id;
    bool has_lesson_title = false;
    std::string lesson_title;
    bool has_lesson_order = false;
    int lesson_order = 1000;
    bool has_category = false;
    std::string category;
    bool has_scope = false;
    std::string scope;
    bool has_split = false;
    SectionSplitMode split_mode = SectionSplitMode::Auto;
    bool has_deck = false;
    std::string deck_override;
    bool has_tags = false;
    std::vector<std::string> tags;
    bool has_priority = false;
    int priority = 90;
    bool has_flashcard = false;
    KbFlashcardMode flashcard_mode = KbFlashcardMode::Auto;
    bool has_audit = false;
    SectionAuditMode audit_mode = SectionAuditMode::Default;
};

bool is_html_comment_line(std::string_view trimmed_line) {
    return trimmed_line.starts_with("<!--") && trimmed_line.ends_with("-->");
}

bool extract_mt_comment_body(std::string_view trimmed_line, std::string& out_inner) {
    if (!is_html_comment_line(trimmed_line)) return false;
    std::string inner = trim(trimmed_line.substr(4, trimmed_line.size() - 7));
    if (inner.size() < 3) return false;
    std::string prefix = to_ascii_lower(std::string_view(inner).substr(0, 3));
    if (prefix != "mt:" && prefix != "mt ") {
        if (!(inner.size() >= 5 && to_ascii_lower(std::string_view(inner).substr(0, 2)) == "mt" &&
              std::string_view(inner).substr(2, 3) == "：")) {
            return false;
        }
        out_inner = trim(std::string_view(inner).substr(5));
        return true;
    }
    out_inner = trim(std::string_view(inner).substr(3));
    return true;
}

bool parse_mt_meta_comment(std::string_view trimmed_line, SectionMeta& out) {
    if (is_flashcard_block_marker(trimmed_line)) return false;
    std::string inner;
    if (!extract_mt_comment_body(trimmed_line, inner)) return false;

    const auto pairs = split_multi_delims(inner, {";", "；"});
    bool matched_any = false;
    for (const auto& pair : pairs) {
        size_t sep_pos = std::string_view::npos;
        size_t sep_len = 0;
        for (const std::string_view sep : {"=", ":", "："}) {
            const size_t p = pair.find(sep);
            if (p != std::string::npos && (sep_pos == std::string_view::npos || p < sep_pos)) {
                sep_pos = p;
                sep_len = sep.size();
            }
        }
        if (sep_pos == std::string_view::npos) continue;

        const std::string key_raw = trim(std::string_view(pair).substr(0, sep_pos));
        const std::string key = to_ascii_lower(key_raw);
        const std::string val = trim(std::string_view(pair).substr(sep_pos + sep_len));
        if (val.empty()) continue;
        matched_any = true;

        if (key == "id") {
            out.has_id = true;
            out.id = val;
        } else if (key == "lesson" || key == "course" || key_raw == "课程") {
            out.has_lesson_title = true;
            out.lesson_title = val;
        } else if (key == "order" || key_raw == "排序") {
            const int ord = parse_first_int(val);
            if (ord >= 0) {
                out.has_lesson_order = true;
                out.lesson_order = ord;
            }
        } else if (key == "category" || key_raw == "分类") {
            out.has_category = true;
            out.category = to_ascii_lower(val);
        } else if (key == "scope" || key_raw == "范围" || key_raw == "规则") {
            out.has_scope = true;
            out.scope = to_ascii_lower(val);
        } else if (key == "split" || key_raw == "切分" || key_raw == "粒度") {
            const std::string low = to_ascii_lower(val);
            if (low == "h2" || val == "章") {
                out.has_split = true;
                out.split_mode = SectionSplitMode::H2;
            } else if (low == "h3" || val == "节") {
                out.has_split = true;
                out.split_mode = SectionSplitMode::H3;
            } else if (low == "auto" || val == "自动") {
                out.has_split = true;
                out.split_mode = SectionSplitMode::Auto;
            }
        } else if (key == "deck" || key_raw == "牌组") {
            const std::string resolved = resolve_personal_deck_id(val);
            if (!resolved.empty()) {
                out.has_deck = true;
                out.deck_override = resolved;
            }
        } else if (key == "tags" || key == "tag" || key_raw == "标签") {
            const auto items = split_multi_delims(val, {",", "，", "、"});
            for (const auto& item : items) {
                const std::string canonical = resolve_canonical_tag_id(item);
                if (!canonical.empty() &&
                    std::find(out.tags.begin(), out.tags.end(), canonical) == out.tags.end()) {
                    out.tags.push_back(canonical);
                }
            }
            if (!out.tags.empty()) out.has_tags = true;
        } else if (key == "priority" || key_raw == "权重" || key_raw == "优先级") {
            const int prio = parse_first_int(val);
            if (prio > 0) {
                out.has_priority = true;
                out.priority = std::clamp(prio, 1, 200);
            }
        } else if (key == "flashcard" || key == "flashcards" || key_raw == "闪卡") {
            const std::string low = to_ascii_lower(val);
            if (low == "off" || low == "false" || low == "none" || val == "关闭" || val == "跳过") {
                out.has_flashcard = true;
                out.flashcard_mode = KbFlashcardMode::Off;
            } else if (low == "qa" || val == "问答") {
                out.has_flashcard = true;
                out.flashcard_mode = KbFlashcardMode::QaOnly;
            } else if (low == "table" || val == "表格") {
                out.has_flashcard = true;
                out.flashcard_mode = KbFlashcardMode::TableOnly;
            } else if (low == "summary" || val == "摘要") {
                out.has_flashcard = true;
                out.flashcard_mode = KbFlashcardMode::SummaryOnly;
            } else if (low == "auto" || low == "true" || low == "on" || val == "自动" || val == "开启") {
                out.has_flashcard = true;
                out.flashcard_mode = KbFlashcardMode::Auto;
            }
        } else if (key == "audit" || key_raw == "验算") {
            const std::string low = to_ascii_lower(val);
            if (low == "two_melds" || val == "两副面子" || val == "无将两副面子") {
                out.has_audit = true;
                out.audit_mode = SectionAuditMode::TwoMeldsNoPair;
            } else if (low == "off" || low == "none" || low == "false" || val == "关闭" || val == "跳过") {
                out.has_audit = true;
                out.audit_mode = SectionAuditMode::Off;
            } else if (low == "default" || val == "标准") {
                out.has_audit = true;
                out.audit_mode = SectionAuditMode::Default;
            }
        }
    }
    return matched_any;
}

void push_unique_tag(std::vector<std::string>& list, const std::string& tag) {
    if (!tag.empty() && std::find(list.begin(), list.end(), tag) == list.end()) {
        list.push_back(tag);
    }
}

struct PersonalTagRule {
    const char* tag_id;
    std::initializer_list<const char*> strong;
    std::initializer_list<const char*> weak;
};

void infer_personal_tags(
    const std::string& filename,
    const std::string& parent_heading,
    const std::string& heading,
    const std::string& body,
    std::vector<std::string>& out_tags,
    std::vector<std::string>& out_title_tags) {
    static const PersonalTagRule kRules[] = {
        {"dingque_decision", {"定缺决策", "开局定缺", "定缺原则", "定缺"}, {}},
        {"void_suit_choice", {"定缺选门", "开局定缺", "缺张数最少"}, {}},
        {"void_discard_order", {"缺牌出牌顺序", "缺门舍牌顺序", "先打缺门中张"}, {}},
        {"must_discard_void", {"有缺先打缺", "有缺先清缺", "残局花猪"}, {}},
        {"swap_three_strategy", {"换三张"}, {}},
        {"isolated_tile_value", {"孤立牌价值", "牌组结构分解", "四搭凑一搭", "孤张不计搭"}, {"孤张"}},
        {"six_blocks_keep_three", {"六搭不拆三", "五搭不拆搭", "对搭双用", "双搭多对平衡", "对搭"}, {"六搭", "五搭"}},
        {"overlap_ukeire", {"重复进张", "重叠进张", "强靠成牌"}, {}},
        {"edge_before_kanchan", {"先拆边后拆卡", "早拆中间晚拆边"}, {}},
        {"biandu_vs_dadu", {"边肚", "大肚"}, {}},
        {"pair_count_rule", {"一对定将", "三对拆对", "五对摸一", "四对碰牌"}, {"双连对", "间隔对"}},
        {"qidui_pivot", {"五对摸一", "六对单调", "七对转章", "龙七对"}, {"七对"}},
        {"duiduihu_pivot", {"对对胡转章", "四对碰牌"}, {"对对胡"}},
        {"suji_147_258_369", {"一四七打一", "二五八打五", "三六九打九", "筋线口诀"}, {}},
        {"siren_taijiao", {"四人抬轿"}, {}},
        {"qiren_taijiao", {"七人抬轿"}, {}},
        {"strong_kaodui", {"强靠对", "强靠成牌"}, {}},
        {"sequence_transfer", {"传递功能", "顺子传递"}, {}},
        {"wait_patterns", {"听牌牌型", "复合型听牌", "暗刻+单张", "四连牌型", "五连牌型", "七连牌型", "改听"}, {}},
        {"multi_wait_shapes", {"复合型听牌", "多面听", "暗刻+单张", "四连牌型", "七连牌型", "蝴蝶牌型"}, {}},
        {"yijinting_tier", {"一进听", "两对半", "二对半", "一对三单", "一对双搭", "无将一上听", "二进听", "弱进阶"}, {}},
        {"tanki_priority", {"单调将", "单吊将"}, {}},
        {"peng_discipline", {"碰后结构", "碰牌取舍", "贪碰失听", "碰牌原则"}, {}},
        {"gang_wind_rain", {"贪杠失听", "损失厌恶", "杠牌风控"}, {}},
        {"qingyise_pivot", {"做清一色", "清一色可行性", "清一色转章", "贪清失听", "非目标花色"}, {}},
        {"opponent_early_void", {"天缺", "开局异常", "盯防对象"}, {"缺门优势"}},
        {"qingyise_threat", {"清一色识别", "三阶段进程", "花色拆全区间", "大番型玩家", "盯防对象"}, {"清一色"}},
        {"duiduihu_threat", {"大番型玩家", "盯防对象"}, {}},
        {"live_hoarding", {"某花色多生张", "生张囤积", "盯防对象"}, {}},
        {"river_cut_reading", {"半断张", "假设法", "倒推法", "封闭四连", "筋线断张", "花色拆全区间", "三阶段进程"}, {"推演"}},
        {"wall_safety", {"半断张", "封闭四连", "三七断张", "双连双跳断张"}, {"断张"}},
        {"endgame_chajiao", {"尾盘算牌", "潜在胡牌推演", "查大叫"}, {"尾盘"}},
        {"defense_retreat", {"逃跑优先", "防守优先", "战略出牌方向", "盯防对象", "五种失听"}, {"防守", "逃跑"}},
        {"dangerous_live_tile", {"高危生张", "同门竞争者", "盯防对象", "逃跑优先"}, {"生张"}},
        {"exact_counting_ev", {"质效对比法", "拦截密度", "得失期望", "总体期望"}, {"期望"}},
    };

    const std::string title_ctx = filename + " " + parent_heading + " " + heading;
    for (const auto& rule : kRules) {
        bool hit_title = false;
        bool hit_body = false;
        for (const char* kw : rule.strong) {
            if (contains(title_ctx, kw)) hit_title = true;
            if (contains(body, kw)) hit_body = true;
        }
        int weak_body_hits = 0;
        for (const char* kw : rule.weak) {
            if (contains(title_ctx, kw)) hit_title = true;
            weak_body_hits += count_occurrences(body, kw);
        }
        if (hit_title || hit_body || weak_body_hits >= 2) {
            push_unique_tag(out_tags, rule.tag_id);
            if (hit_title) push_unique_tag(out_title_tags, rule.tag_id);
        }
    }
}

std::string clean_summary_line(std::string_view raw) {
    std::string s = trim(raw);
    for (const std::string_view br : {"<br/>", "<br />", "<br>"}) {
        size_t pos = 0;
        while ((pos = s.find(br, pos)) != std::string::npos) {
            s.replace(pos, br.size(), " / ");
            pos += 3;
        }
    }
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '`') continue;
        if (s[i] == '*' && i + 1 < s.size() && s[i + 1] == '*') {
            ++i;
            continue;
        }
        out.push_back(s[i]);
    }
    return trim(out);
}

std::string strip_table_intro_sentences(const std::string& line) {
    if (line.empty()) return {};
    if (line.rfind("速记：", 0) == 0 || line.rfind("速记:", 0) == 0) return line;

    auto is_dangling_intro = [](const std::string& seg) -> bool {
        if (seg.empty()) return true;
        static constexpr std::string_view kDropPatterns[] = {
            "下表", "见表", "如下表", "汇总如下", "整理如下",
            "归纳如下", "列举如下", "对照如下", "分列如下",
            "详见下表", "详见表", "如下：", "如下:",
        };
        for (const auto pat : kDropPatterns) {
            if (seg.find(pat) != std::string::npos) return true;
        }
        // Drop clauses ending with a dangling colon pointing to an omitted table or list
        if (seg.size() >= 3 && seg.compare(seg.size() - 3, 3, "：") == 0) return true;
        if (seg.back() == ':') return true;
        return false;
    };

    std::string out;
    size_t start = 0;
    while (start < line.size()) {
        const size_t pos = line.find("。", start);
        const size_t end = (pos == std::string::npos) ? line.size() : (pos + 3);
        const std::string seg = trim(line.substr(start, end - start));
        if (!is_dangling_intro(seg)) {
            out += seg;
        }
        start = end;
    }
    return trim(out);
}

std::string extract_core_takeaway_summary(const std::string& body) {
    auto lines = split_lines(body);
    std::string core_acc;
    bool in_core = false;
    bool in_fence = false;
    for (const auto& line : lines) {
        std::string t = trim(line);
        if (t.rfind("```", 0) == 0) {
            in_fence = !in_fence;
            continue;
        }
        if (in_fence) continue;
        if (is_flashcard_block_marker(t)) {
            in_core = false;
            continue;
        }
        if (t.rfind("### ", 0) == 0) {
            in_core = is_core_takeaway_heading(t.substr(4));
            continue;
        }
        if (t.rfind("## ", 0) == 0) {
            in_core = false;
            continue;
        }
        if (!in_core || t.empty() || t.front() == '|' || t.front() == '#' || is_html_comment_line(t)) {
            continue;
        }
        std::string cleaned = strip_table_intro_sentences(clean_summary_line(t));
        if (!cleaned.empty()) {
            if (!core_acc.empty()) core_acc += "\n";
            core_acc += cleaned;
        }
    }
    return core_acc;
}

std::string make_concise_summary(const std::string& body, size_t max_lines = 4) {
    auto lines = split_lines(body);
    std::vector<std::string> clean_lines;
    bool in_fence = false;
    bool in_flashcards = false;
    bool has_quick_note = false;

    for (size_t i = 0; i < lines.size(); ++i) {
        std::string t = trim(lines[i]);
        if (t.rfind("```", 0) == 0) {
            in_fence = !in_fence;
            continue;
        }
        if (in_fence) continue;
        if (is_flashcard_block_marker(t)) {
            in_flashcards = true;
            continue;
        }
        if (t.rfind("### ", 0) == 0) {
            in_flashcards = is_flashcards_heading(t.substr(4));
            continue;
        }
        if (in_flashcards || t.empty() || t.front() == '#' || t.front() == '|' || is_html_comment_line(t)) {
            continue;
        }
        if (t.rfind("- Q:", 0) == 0 || t.rfind("- Q：", 0) == 0 ||
            t.rfind("- A:", 0) == 0 || t.rfind("- A：", 0) == 0) {
            continue;
        }
        // Skip bullet items and numbered case entries once a self-contained 速记： line is already captured.
        const bool is_bullet = (t.rfind("- ", 0) == 0 || t.rfind("* ", 0) == 0);
        const bool is_numbered = (t.size() >= 3 && t[0] >= '1' && t[0] <= '9' && t[1] == '.' && t[2] == ' ');
        if (has_quick_note && (is_bullet || is_numbered)) {
            continue;
        }
        // Skip short numbered sub-captions immediately preceding a Markdown table (e.g. "1. 标准七人抬轿").
        if (is_numbered) {
            bool followed_by_table = false;
            for (size_t j = i + 1; j < lines.size(); ++j) {
                std::string nt = trim(lines[j]);
                if (nt.empty()) continue;
                followed_by_table = (!nt.empty() && nt.front() == '|');
                break;
            }
            if (followed_by_table) continue;
        }
        std::string cleaned = strip_table_intro_sentences(clean_summary_line(t));
        if (cleaned.empty()) continue;
        if (cleaned.rfind("速记：", 0) == 0 || cleaned.rfind("速记:", 0) == 0) {
            has_quick_note = true;
        }
        clean_lines.push_back(std::move(cleaned));
    }

    const size_t limit = has_quick_note ? std::min<size_t>(2, max_lines) : std::min<size_t>(3, max_lines);
    std::string out;
    for (size_t i = 0; i < clean_lines.size() && i < limit; ++i) {
        if (!out.empty()) out += "\n";
        out += clean_lines[i];
    }
    return out;
}

bool dir_has_markdown_files(const std::filesystem::path& dir) {
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) return false;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) break;
        if (entry.is_regular_file(ec) && entry.path().extension() == ".md") return true;
    }
    return false;
}

bool can_form_exact_melds(std::array<uint8_t, kMaxTileTypes>& counts, int melds_needed) {
    if (melds_needed == 0) {
        for (int t = 0; t < kSuitedTileCount; ++t) {
            if (counts[t] != 0) return false;
        }
        return true;
    }
    int first = -1;
    for (int t = 0; t < kSuitedTileCount; ++t) {
        if (counts[t] > 0) {
            first = t;
            break;
        }
    }
    if (first < 0) return false;

    if (counts[first] >= 3) {
        counts[first] = static_cast<uint8_t>(counts[first] - 3);
        if (can_form_exact_melds(counts, melds_needed - 1)) {
            counts[first] = static_cast<uint8_t>(counts[first] + 3);
            return true;
        }
        counts[first] = static_cast<uint8_t>(counts[first] + 3);
    }

    const int rank = first % 9;
    if (rank <= 6 && counts[first + 1] >= 1 && counts[first + 2] >= 1) {
        --counts[first];
        --counts[first + 1];
        --counts[first + 2];
        if (can_form_exact_melds(counts, melds_needed - 1)) {
            ++counts[first];
            ++counts[first + 1];
            ++counts[first + 2];
            return true;
        }
        ++counts[first];
        ++counts[first + 1];
        ++counts[first + 2];
    }
    return false;
}

bool is_counts_subset(const std::array<uint8_t, kMaxTileTypes>& sub, const std::array<uint8_t, kMaxTileTypes>& sup) {
    for (int t = 0; t < kSuitedTileCount; ++t) {
        if (sub[t] > sup[t]) return false;
    }
    return true;
}

struct TableColLayout {
    int col_hand = -1;
    int col_name = -1;
    int col_tiles = -1;
    int col_kinds = -1;
    int col_count = -1;
    int col_peng_count = -1;
    bool is_tenpai_table = false;
};

TableColLayout detect_table_columns(const std::vector<std::string>& header, SectionAuditMode mode, bool allow_loose_names) {
    TableColLayout layout;
    for (int c = 0; c < static_cast<int>(header.size()); ++c) {
        const std::string& h = header[c];
        if (contains(h, "名称") || (allow_loose_names && contains(h, "口诀"))) {
            if (layout.col_name < 0) layout.col_name = c;
        } else if (contains(h, "牌组结构") || contains(h, "典型牌例") ||
                   (mode == SectionAuditMode::TwoMeldsNoPair && contains(h, "局部手牌")) ||
                   (allow_loose_names && h == "牌型")) {
            if (layout.col_hand < 0) layout.col_hand = c;
        } else if (contains(h, "听牌集合") || (allow_loose_names && h == "听牌")) {
            layout.col_tiles = c;
            layout.is_tenpai_table = true;
        } else if (mode == SectionAuditMode::TwoMeldsNoPair && contains(h, "靠成牌进张")) {
            if (layout.col_tiles < 0) layout.col_tiles = c;
        } else if ((contains(h, "进牌集合") || contains(h, "进张集合") ||
                    (allow_loose_names && h == "进张")) &&
                   !contains(h, "优质") && !contains(h, "原局部") && !contains(h, "重组后")) {
            if (layout.col_tiles < 0) layout.col_tiles = c;
        } else if (contains(h, "门数") && !contains(h, "优质") && !contains(h, "丢张")) {
            if (layout.col_kinds < 0) layout.col_kinds = c;
        } else if (contains(h, "含碰") && contains(h, "机会数") && !contains(h, "丢张")) {
            if (layout.col_peng_count < 0) layout.col_peng_count = c;
        } else if (contains(h, "机会数") && !contains(h, "优质") && !contains(h, "含碰") && !contains(h, "丢张")) {
            if (layout.col_count < 0) layout.col_count = c;
        }
    }
    return layout;
}

} // namespace

std::string resolve_canonical_tag_id(std::string_view label) {
    const std::string t = trim(label);
    if (t.empty()) return "";

    static constexpr std::pair<std::string_view, std::string_view> kTagAliases[] = {
        {"定缺决策", "dingque_decision"},
        {"定缺", "dingque_decision"},
        {"定缺选门", "void_suit_choice"},
        {"缺门舍牌顺序", "void_discard_order"},
        {"缺牌顺序", "void_discard_order"},
        {"有缺先打缺", "must_discard_void"},
        {"换三张策略", "swap_three_strategy"},
        {"换三张", "swap_three_strategy"},
        {"换三张情报", "swap_three_intel"},
        {"孤立牌价值", "isolated_tile_value"},
        {"孤张价值", "isolated_tile_value"},
        {"序盘舍牌顺序", "early_discard_order"},
        {"六搭不拆三", "six_blocks_keep_three"},
        {"六搭拆搭", "six_blocks_keep_three"},
        {"重叠进张", "overlap_ukeire"},
        {"重复进张", "overlap_ukeire"},
        {"先拆边后拆卡", "edge_before_kanchan"},
        {"edge_before_kazhang", "edge_before_kanchan"},
        {"对子口诀", "pair_count_rule"},
        {"对子拆留", "pair_count_rule"},
        {"七对转章", "qidui_pivot"},
        {"七对路线", "qidui_pivot"},
        {"对对胡转章", "duiduihu_pivot"},
        {"对对胡路线", "duiduihu_pivot"},
        {"筋线口诀", "suji_147_258_369"},
        {"一四七打一", "suji_147_258_369"},
        {"jinxian_147_258_369", "suji_147_258_369"},
        {"边肚与大肚", "biandu_vs_dadu"},
        {"边肚大肚", "biandu_vs_dadu"},
        {"四人抬轿", "siren_taijiao"},
        {"七人抬轿", "qiren_taijiao"},
        {"强靠对", "strong_kaodui"},
        {"强靠对结构", "strong_kaodui"},
        {"顺子传递", "sequence_transfer"},
        {"顺子的传递功能", "sequence_transfer"},
        {"听牌牌型", "wait_patterns"},
        {"多面听形", "multi_wait_shapes"},
        {"多面听", "multi_wait_shapes"},
        {"复合型听牌", "multi_wait_shapes"},
        {"一进听分级", "yijinting_tier"},
        {"一进听结构", "yijinting_tier"},
        {"单调将", "tanki_priority"},
        {"单吊将", "tanki_priority"},
        {"dandiao_priority", "tanki_priority"},
        {"碰牌纪律", "peng_discipline"},
        {"碰牌取舍", "peng_discipline"},
        {"杠牌风控", "gang_wind_rain"},
        {"贪杠失听", "gang_wind_rain"},
        {"清一色转章", "qingyise_pivot"},
        {"做清一色", "qingyise_pivot"},
        {"对手天缺", "opponent_early_void"},
        {"开局异常", "opponent_early_void"},
        {"清一色警戒", "qingyise_threat"},
        {"防清一色", "qingyise_threat"},
        {"对对胡警戒", "duiduihu_threat"},
        {"防对对胡", "duiduihu_threat"},
        {"生张囤积", "live_hoarding"},
        {"多生张", "live_hoarding"},
        {"牌河读牌", "river_cut_reading"},
        {"尾盘推演", "river_cut_reading"},
        {"半断张推演", "river_cut_reading"},
        {"绝张壁牌防守", "wall_safety"},
        {"断张防守", "wall_safety"},
        {"残局查叫", "endgame_chajiao"},
        {"查大叫", "endgame_chajiao"},
        {"海底防炮", "endgame_last_four"},
        {"防守退避", "defense_retreat"},
        {"逃跑优先", "defense_retreat"},
        {"高危生张", "dangerous_live_tile"},
        {"精算与期望", "exact_counting_ev"},
        {"得失期望", "exact_counting_ev"},
        {"质效对比", "exact_counting_ev"},
        {"拦截密度", "exact_counting_ev"},
    };

    for (const auto& [alias, canonical] : kTagAliases) {
        if (t == alias) return std::string(canonical);
    }
    return t;
}

std::string resolve_personal_deck_id(std::string_view label) {
    const std::string t = trim(label);
    const std::string low = to_ascii_lower(t);
    if (t == "核心牌型" || t == "牌型" || t == "必记牌型" || low == "tenpai" || low == "deck_personal_tenpai") {
        return "deck_personal_tenpai";
    }
    if (t == "口诀策略" || t == "口诀" || t == "策略" || low == "koujue" || low == "deck_personal_koujue") {
        return "deck_personal_koujue";
    }
    if (t == "新手入门" || t == "麻将基础" || low == "beginner" || low == "deck_builtin_beginner") {
        return "deck_builtin_beginner";
    }
    if (t == "通用进阶" || t == "进阶" || low == "advanced" || low == "deck_builtin_advanced") {
        return "deck_builtin_advanced";
    }
    return "";
}

std::string_view strip_heading_numbering(std::string_view heading) {
    auto trim_sv = [](std::string_view sv) -> std::string_view {
        size_t s = 0;
        while (s < sv.size() && std::isspace(static_cast<unsigned char>(sv[s]))) ++s;
        size_t e = sv.size();
        while (e > s && std::isspace(static_cast<unsigned char>(sv[e - 1]))) --e;
        return sv.substr(s, e - s);
    };

    heading = trim_sv(heading);
    if (heading.empty()) return heading;

    // 1. ASCII numeric prefix: e.g. "1.1 核心结论", "2.3.1 标题", "1. 标题"
    if (heading.front() >= '0' && heading.front() <= '9') {
        size_t i = 0;
        bool has_dot_or_sep = false;
        while (i < heading.size() && ((heading[i] >= '0' && heading[i] <= '9') || heading[i] == '.')) {
            if (heading[i] == '.') has_dot_or_sep = true;
            ++i;
        }
        if (has_dot_or_sep && i < heading.size()) {
            if (heading[i] == ' ' || heading[i] == '\t') {
                return trim_sv(heading.substr(i + 1));
            }
            if (heading.substr(i).starts_with("、")) {
                return trim_sv(heading.substr(i + 3));
            }
        }
    }

    // 2. Chinese numeral prefix + "、": e.g. "一、认识万、筒、条", "十二、总览"
    static constexpr std::string_view kCnDigits[] = {
        "零", "一", "二", "三", "四", "五", "六", "七", "八", "九", "十", "百", "千"
    };
    size_t pos = 0;
    while (pos < heading.size()) {
        bool matched = false;
        for (const auto d : kCnDigits) {
            if (heading.substr(pos).starts_with(d)) {
                pos += d.size();
                matched = true;
                break;
            }
        }
        if (!matched) break;
    }
    if (pos > 0 && heading.substr(pos).starts_with("、")) {
        return trim_sv(heading.substr(pos + 3));
    }

    return heading;
}

bool is_core_takeaway_heading(std::string_view heading) {
    const std::string_view clean = strip_heading_numbering(heading);
    return clean == "核心结论" || clean.find("核心结论") != std::string_view::npos;
}

bool is_flashcards_heading(std::string_view heading) {
    const std::string_view clean = strip_heading_numbering(heading);
    return clean == "记忆闪卡";
}

bool is_flashcard_block_marker(std::string_view trimmed_line) {
    std::string inner;
    if (!extract_mt_comment_body(trimmed_line, inner)) return false;
    const std::string low = to_ascii_lower(inner);
    return inner == "闪卡区" || inner == "记忆闪卡" || low == "flashcards" || low == "qa";
}

void KnowledgeBase::reload(const KbConfig& cfg, const std::string& active_ruleset_id) {
    personal_entries_.clear();
    general_entries_.clear();
    loaded_files_.clear();
    diag_ = KbLoadDiagnostics{};

    // Tier 1 / Tier 2: Personal KB (external live folder if enabled, non-empty & distinct from builtin, else bundled snapshot)
    std::error_code ec;
    bool live_exists = cfg.enable_personal_live_override && dir_has_markdown_files(cfg.personal_live_dir);
    bool same_as_builtin = false;
    if (live_exists && !cfg.personal_builtin_dir.empty() &&
        std::filesystem::exists(cfg.personal_builtin_dir, ec)) {
        same_as_builtin = std::filesystem::equivalent(cfg.personal_live_dir, cfg.personal_builtin_dir, ec);
    }
    bool use_live = live_exists && !same_as_builtin;

    if (use_live) {
        diag_.personal_live_active = true;
        diag_.personal_source_path = path_to_utf8(cfg.personal_live_dir);
        load_personal_dir(cfg.personal_live_dir, KbLayer::PersonalLive);
    } else if (std::filesystem::exists(cfg.personal_builtin_dir, ec)) {
        diag_.personal_live_active = false;
        diag_.personal_source_path = path_to_utf8(cfg.personal_builtin_dir);
        load_personal_dir(cfg.personal_builtin_dir, KbLayer::PersonalBuiltin);
    }

    // Tier 3: Builtin General KB (common + active ruleset scope)
    auto common_dir = cfg.general_builtin_dir / "common";
    if (std::filesystem::exists(common_dir)) {
        load_builtin_dir(common_dir, "common");
    }
    auto ruleset_dir = cfg.general_builtin_dir / active_ruleset_id;
    if (std::filesystem::exists(ruleset_dir)) {
        load_builtin_dir(ruleset_dir, active_ruleset_id);
    }

    diag_.personal_entry_count = static_cast<int>(personal_entries_.size());
    diag_.general_entry_count = static_cast<int>(general_entries_.size());
}

void KnowledgeBase::load_personal_dir(const std::filesystem::path& dir, KbLayer layer) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".md") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        diag_.personal_file_count++;
        loaded_files_.push_back({layer, f});
        parse_markdown_document(f, layer, "personal");
    }
}

void KnowledgeBase::load_builtin_dir(const std::filesystem::path& dir, const std::string& scope) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".md") {
            files.push_back(entry.path());
        }
    }
    std::sort(files.begin(), files.end());
    for (const auto& f : files) {
        diag_.general_file_count++;
        loaded_files_.push_back({KbLayer::GeneralBuiltin, f});
        parse_markdown_document(f, KbLayer::GeneralBuiltin, scope);
    }
}

void KnowledgeBase::parse_markdown_document(
    const std::filesystem::path& file,
    KbLayer layer,
    const std::string& default_scope) {
    std::string content = read_utf8_file(file);
    if (content.empty()) return;
    std::string fname = path_to_utf8(file.filename());
    auto lines = split_lines(content);

    const bool is_builtin = (layer == KbLayer::GeneralBuiltin);
    bool file_has_h2 = false;
    for (const auto& line : lines) {
        if (line.rfind("## ", 0) == 0) {
            file_has_h2 = true;
            break;
        }
    }

    std::string doc_title = path_to_utf8(file.stem());
    std::string cur_h2;
    std::string cur_h3;
    std::string cur_body;
    SectionMeta file_meta;
    SectionMeta cur_meta;
    bool seen_h2 = false;
    bool preamble_had_body = false;
    int sec_idx = 0;

    auto effective_split_h3 = [&]() -> bool {
        if (file_meta.has_split) {
            if (file_meta.split_mode == SectionSplitMode::H2) return false;
            if (file_meta.split_mode == SectionSplitMode::H3) return true;
        }
        return !is_builtin;
    };

    auto flush = [&]() {
        std::string b = trim(cur_body);
        if (b.empty()) {
            cur_meta = SectionMeta{};
            return;
        }
        const bool is_doc_preamble = cur_h2.empty() && cur_h3.empty() && file_has_h2;
        if (is_doc_preamble) preamble_had_body = true;

        KbEntry e;
        e.layer = layer;
        e.source_file = fname;
        e.lesson_title = cur_meta.has_lesson_title
            ? cur_meta.lesson_title
            : (file_meta.has_lesson_title ? file_meta.lesson_title : "");
        e.lesson_order = cur_meta.has_lesson_order
            ? cur_meta.lesson_order
            : (file_meta.has_lesson_order ? file_meta.lesson_order : 1000);
        e.scope = cur_meta.has_scope
            ? cur_meta.scope
            : (file_meta.has_scope ? file_meta.scope : default_scope);
        e.category = cur_meta.has_category
            ? cur_meta.category
            : (file_meta.has_category ? file_meta.category : "");
        e.deck_override = cur_meta.has_deck
            ? cur_meta.deck_override
            : (file_meta.has_deck ? file_meta.deck_override : "");

        if (!cur_h3.empty()) {
            e.parent_heading = cur_h2;
            e.heading = cur_h3;
        } else if (!cur_h2.empty()) {
            e.heading = cur_h2;
        } else {
            e.heading = doc_title;
        }

        if (cur_meta.has_id) {
            e.id = cur_meta.id;
        } else {
            e.id = (is_builtin ? "builtin_" : "personal_") + fname + "_" + std::to_string(++sec_idx);
        }

        e.body = b;
        const std::string core_summary = extract_core_takeaway_summary(b);
        e.summary = core_summary.empty() ? make_concise_summary(b, is_builtin ? 5 : 6) : core_summary;

        if (cur_meta.has_tags) {
            e.tags = cur_meta.tags;
            e.title_matched_tags = cur_meta.tags;
        } else if (!is_doc_preamble && !is_builtin) {
            infer_personal_tags(fname, e.parent_heading, e.heading, b, e.tags, e.title_matched_tags);
        }

        if (cur_meta.has_priority) {
            e.priority = cur_meta.priority;
        } else if (!is_doc_preamble && !preamble_had_body && file_meta.has_priority) {
            e.priority = file_meta.priority;
        } else if (is_doc_preamble && file_meta.has_priority) {
            e.priority = file_meta.priority;
        } else {
            e.priority = is_doc_preamble ? 60 : (is_builtin ? 50 : 90);
        }

        if (cur_meta.has_flashcard) {
            e.flashcard_mode = cur_meta.flashcard_mode;
        } else if (!is_doc_preamble && !preamble_had_body && file_meta.has_flashcard) {
            e.flashcard_mode = file_meta.flashcard_mode;
        } else {
            e.flashcard_mode = is_doc_preamble ? KbFlashcardMode::Off : KbFlashcardMode::Auto;
        }
        e.flashcard_enabled = (e.flashcard_mode != KbFlashcardMode::Off);

        if (is_builtin) {
            general_entries_.push_back(std::move(e));
        } else {
            personal_entries_.push_back(std::move(e));
        }
        cur_body.clear();
        cur_meta = SectionMeta{};
    };

    for (const auto& line : lines) {
        std::string t = trim(line);
        if (is_flashcard_block_marker(t)) {
            cur_body += line + "\n";
            continue;
        }
        SectionMeta parsed_meta;
        if (parse_mt_meta_comment(t, parsed_meta)) {
            if (!seen_h2) {
                parse_mt_meta_comment(t, file_meta);
                parse_mt_meta_comment(t, cur_meta);
            } else {
                parse_mt_meta_comment(t, cur_meta);
            }
            continue;
        }
        if (line.rfind("# ", 0) == 0) {
            flush();
            doc_title = trim(line.substr(2));
            cur_h2.clear();
            cur_h3.clear();
        } else if (line.rfind("## ", 0) == 0) {
            flush();
            seen_h2 = true;
            cur_h2 = trim(line.substr(3));
            cur_h3.clear();
        } else if (line.rfind("### ", 0) == 0 && !cur_h2.empty() && effective_split_h3()) {
            flush();
            cur_h3 = trim(line.substr(4));
        } else {
            cur_body += line + "\n";
        }
    }
    flush();
}

KbQueryResult KnowledgeBase::query_by_tags(
    const std::vector<std::string>& tags,
    const std::string& active_ruleset_id,
    KbMountMode mode) const {
    KbQueryResult res;
    if (tags.empty()) return res;

    std::set<std::string> tag_set;
    std::unordered_map<std::string, int> tag_order_bonus;
    int order_rank = static_cast<int>(tags.size());
    for (const auto& raw_t : tags) {
        const std::string canonical = resolve_canonical_tag_id(raw_t);
        if (canonical.empty()) continue;
        tag_set.insert(canonical);
        if (tag_order_bonus.find(canonical) == tag_order_bonus.end()) {
            tag_order_bonus[canonical] = std::min(12, order_rank);
        }
        if (order_rank > 1) --order_rank;
    }
    if (tag_set.empty()) return res;

    std::set<std::string> covered_by_personal;
    std::set<std::string> seen_ids;

    struct ScoredEntry {
        KbEntry entry;
        int score = 0;
    };
    std::vector<ScoredEntry> primary_scored;
    std::vector<ScoredEntry> supp_scored;

    auto score_entry = [&](const KbEntry& e) -> int {
        int hits = 0;
        int title_hits = 0;
        int order_score = 0;
        for (const auto& t : e.tags) {
            if (tag_set.count(t)) {
                ++hits;
                order_score += tag_order_bonus[t];
                if (std::find(e.title_matched_tags.begin(), e.title_matched_tags.end(), t) != e.title_matched_tags.end()) {
                    ++title_hits;
                }
            }
        }
        const int focus_bonus = std::max(0, 8 - static_cast<int>(e.tags.size()));
        return title_hits * 32 + hits * 18 + order_score * 3 + focus_bonus * 2 + e.priority;
    };

    // 1. Query personal layer first
    if (mode != KbMountMode::BuiltinOnly) {
        for (const auto& e : personal_entries_) {
            std::vector<std::string> hits;
            for (const auto& t : e.tags) {
                if (tag_set.count(t)) hits.push_back(t);
            }
            if (!hits.empty() && !seen_ids.count(e.id)) {
                primary_scored.push_back({e, score_entry(e)});
                seen_ids.insert(e.id);
                for (const auto& h : hits) covered_by_personal.insert(h);
            }
        }
    }

    // 2. Query general builtin layer (respect scope: common or active_ruleset_id)
    if (mode != KbMountMode::PersonalOnly) {
        for (const auto& e : general_entries_) {
            if (e.scope != "common" && e.scope != active_ruleset_id) continue;
            bool any_hit = false;
            bool fills_gap = false;
            for (const auto& t : e.tags) {
                if (tag_set.count(t)) {
                    any_hit = true;
                    if (!covered_by_personal.count(t)) fills_gap = true;
                }
            }
            if (!any_hit || seen_ids.count(e.id)) continue;
            seen_ids.insert(e.id);

            const int sc = score_entry(e);
            if (fills_gap || mode == KbMountMode::BuiltinOnly) {
                primary_scored.push_back({e, sc});
            } else {
                supp_scored.push_back({e, sc});
            }
        }
    }

    auto sorter = [](const ScoredEntry& a, const ScoredEntry& b) {
        if (a.entry.layer != b.entry.layer) {
            return static_cast<int>(a.entry.layer) < static_cast<int>(b.entry.layer);
        }
        if (a.score != b.score) return a.score > b.score;
        return a.entry.priority > b.entry.priority;
    };
    std::stable_sort(primary_scored.begin(), primary_scored.end(), sorter);
    std::stable_sort(supp_scored.begin(), supp_scored.end(), sorter);

    res.primary.reserve(primary_scored.size());
    for (auto& s : primary_scored) res.primary.push_back(std::move(s.entry));
    res.supplementary.reserve(supp_scored.size());
    for (auto& s : supp_scored) res.supplementary.push_back(std::move(s.entry));
    return res;
}

std::vector<KbEntry> KnowledgeBase::all_entries() const {
    std::vector<KbEntry> out;
    out.reserve(personal_entries_.size() + general_entries_.size());
    out.insert(out.end(), personal_entries_.begin(), personal_entries_.end());
    out.insert(out.end(), general_entries_.begin(), general_entries_.end());
    return out;
}

std::vector<MemoryCard> KnowledgeBase::extract_seed_flashcards() const {
    std::vector<MemoryCard> cards;
    int64_t now = now_epoch_seconds();
    std::set<std::string> seen_uuids;

    auto make_unique_uuid = [&](const std::string& base) -> std::string {
        if (seen_uuids.insert(base).second) return base;
        for (int dup = 2;; ++dup) {
            std::string cand = base + "_" + std::to_string(dup);
            if (seen_uuids.insert(cand).second) return cand;
        }
    };

    auto resolve_entry_deck = [](const KbEntry& e) -> std::string {
        if (!e.deck_override.empty()) return e.deck_override;
        if (e.layer == KbLayer::GeneralBuiltin) {
            return e.category == "beginner" ? "deck_builtin_beginner" : "deck_builtin_advanced";
        }
        return (e.source_file.find("听牌") != std::string::npos ||
                e.source_file.find("必须记") != std::string::npos)
                   ? "deck_personal_tenpai"
                   : "deck_personal_koujue";
    };

    auto extract_for_entry = [&](const KbEntry& e) {
        if (!e.flashcard_enabled || e.flashcard_mode == KbFlashcardMode::Off) return;
        const bool is_builtin = (e.layer == KbLayer::GeneralBuiltin);
        const std::string resolved_deck = resolve_entry_deck(e);
        const CardSourceLayer src_layer = is_builtin ? CardSourceLayer::BuiltinKb : CardSourceLayer::PersonalKb;
        const std::string scope = is_builtin
            ? (e.scope.empty() ? "common" : e.scope)
            : ((e.scope.empty() || e.scope == "personal") ? "common" : e.scope);

        const auto lines = split_lines(e.body);
        bool extracted_any = false;

        // Tier 1: explicit (- Q: / - A:) question-answer pairs (supported by both Builtin & Personal KB)
        if (e.flashcard_mode == KbFlashcardMode::Auto || e.flashcard_mode == KbFlashcardMode::QaOnly) {
            int local_qa_idx = 0;
            std::string pending_q;
            for (const auto& l : lines) {
                std::string t = trim(l);
                if (t.rfind("- Q:", 0) == 0) {
                    pending_q = trim(t.substr(4));
                } else if (t.rfind("- Q：", 0) == 0) {
                    pending_q = trim(t.substr(6));
                } else if ((t.rfind("- A:", 0) == 0 || t.rfind("- A：", 0) == 0) && !pending_q.empty()) {
                    const size_t pfx_len = (t.rfind("- A:", 0) == 0) ? 4 : 6;
                    std::string ans = trim(t.substr(pfx_len));
                    ++local_qa_idx;
                    MemoryCard c;
                    if (is_builtin) {
                        c.uuid = make_unique_uuid("seed_b_" + e.id + "_" + std::to_string(local_qa_idx));
                    } else {
                        const std::string hash_key = e.source_file + "|" + e.parent_heading + "|" + e.heading + "|" + pending_q;
                        c.uuid = make_unique_uuid("seed_pq_" + fnv1a_hex12(hash_key));
                    }
                    c.deck_id = resolved_deck;
                    c.kind = CardKind::StaticPatternFlashcard;
                    c.source_layer = src_layer;
                    c.source_doc = e.source_file;
                    c.ruleset_scope = scope;
                    c.title = e.heading;
                    c.question = pending_q;
                    c.answer_text = ans;
                    c.tags = e.tags;
                    c.updated_at = now;
                    cards.push_back(std::move(c));
                    pending_q.clear();
                    extracted_any = true;
                }
            }
        }

        // Tier 2: 4+ column pattern/tenpai Markdown tables
        if (!extracted_any &&
            (e.flashcard_mode == KbFlashcardMode::Auto || e.flashcard_mode == KbFlashcardMode::TableOnly)) {
            std::vector<std::string> header;
            TableColLayout cols;
            for (const auto& l : lines) {
                auto cells = split_table_cells(l);
                if (cells.size() >= 4) {
                    if (is_separator_row(cells)) continue;
                    if (header.empty()) {
                        header = cells;
                        cols = detect_table_columns(header, SectionAuditMode::Default, true);
                        continue;
                    }
                    if (cols.col_hand < 0 || cols.col_tiles < 0) continue;
                    if (cols.col_hand >= static_cast<int>(cells.size()) ||
                        cols.col_tiles >= static_cast<int>(cells.size())) {
                        continue;
                    }
                    const std::string& raw_hand = cells[cols.col_hand];
                    if (raw_hand.empty() || raw_hand.find('?') != std::string::npos) continue;
                    auto parsed = parse_hand(raw_hand);
                    if (!parsed.has_value()) continue;

                    const std::string& tiles_col = cells[cols.col_tiles];
                    auto ans_tiles = parse_tile_list(tiles_col);
                    if (ans_tiles.empty()) continue;

                    const std::string hand_code = parsed->to_string_code();
                    const std::string struct_name =
                        (cols.col_name >= 0 && cols.col_name < static_cast<int>(cells.size()))
                            ? cells[cols.col_name]
                            : "";
                    const std::string hash_key = e.source_file + "|" + e.parent_heading + "|" + e.heading + "|" + hand_code;

                    MemoryCard c;
                    c.uuid = is_builtin
                        ? make_unique_uuid("seed_bt_" + e.id + "_" + hand_code)
                        : make_unique_uuid("seed_p_" + fnv1a_hex12(hash_key) + "_" + hand_code);
                    c.deck_id = resolved_deck;
                    c.kind = CardKind::StaticPatternFlashcard;
                    c.source_layer = src_layer;
                    c.source_doc = e.source_file;
                    c.ruleset_scope = scope;
                    c.title = struct_name.empty() ? e.heading : (e.heading + " · " + struct_name);
                    c.hand_code = hand_code;
                    const bool is_tenpai = cols.is_tenpai_table || e.source_file.find("听牌") != std::string::npos;
                    const std::string q_label = struct_name.empty() ? e.heading : struct_name;
                    c.question = is_tenpai ? ("判断该牌型【" + q_label + "】的全部听牌及门数/机会数：")
                                           : ("判断该牌型【" + q_label + "】的有效进张门数与结构特点：");
                    c.answer_tiles = tiles_to_compact_code(ans_tiles);
                    c.answer_text = "来源: " + e.source_file + " / " + e.heading + "\n集合: " + tiles_col;
                    if (cols.col_kinds >= 0 && cols.col_kinds < static_cast<int>(cells.size()) &&
                        cols.col_count >= 0 && cols.col_count < static_cast<int>(cells.size())) {
                        std::string metric = "（" + cells[cols.col_kinds] + "门 / 纯摸 " + cells[cols.col_count] + " 张";
                        if (cols.col_peng_count >= 0 && cols.col_peng_count < static_cast<int>(cells.size())) {
                            const int pure_n = parse_first_int(cells[cols.col_count]);
                            const int peng_n = parse_first_int(cells[cols.col_peng_count]);
                            if (peng_n > 0 && peng_n != pure_n) {
                                metric += " / 含碰 " + cells[cols.col_peng_count] + " 机会";
                            }
                        }
                        metric += "）";
                        c.answer_text += metric;
                    }
                    c.tags = e.tags;
                    c.updated_at = now;
                    cards.push_back(std::move(c));
                    extracted_any = true;
                } else {
                    header.clear();
                    cols = TableColLayout{};
                }
            }
        }

        // Tier 3: concise takeaway recall card (fallback)
        if (!extracted_any && !e.summary.empty() &&
            (e.flashcard_mode == KbFlashcardMode::Auto || e.flashcard_mode == KbFlashcardMode::SummaryOnly)) {
            const std::string hash_key = e.source_file + "|" + e.parent_heading + "|" + e.heading;
            MemoryCard c;
            c.uuid = is_builtin
                ? make_unique_uuid("seed_bs_" + e.id)
                : make_unique_uuid("seed_pt_" + fnv1a_hex12(hash_key));
            c.deck_id = resolved_deck;
            c.kind = CardKind::StaticPatternFlashcard;
            c.source_layer = src_layer;
            c.source_doc = e.source_file;
            c.ruleset_scope = scope;
            c.title = e.heading;
            c.question = "回忆《" + e.source_file + "》中关于【" + e.heading + "】的核心口诀与原则：";
            c.answer_text = e.summary;
            c.tags = e.tags;
            c.updated_at = now;
            cards.push_back(std::move(c));
        }
    };

    for (const auto& e : personal_entries_) extract_for_entry(e);
    for (const auto& e : general_entries_) extract_for_entry(e);
    return cards;
}

std::vector<TableAuditRow> KnowledgeBase::verify_all_tables(const IRuleset& ruleset) const {
    std::vector<TableAuditRow> rows;
    auto space = ruleset.tile_space();

    for (const auto& [layer, filepath] : loaded_files_) {
        std::string content = read_utf8_file(filepath);
        auto lines = split_lines(content);
        std::string fname = path_to_utf8(filepath.filename());
        std::string cur_section = path_to_utf8(filepath.stem());
        bool section_has_todo = false;
        SectionAuditMode audit_mode = SectionAuditMode::Default;

        std::vector<std::string> header;
        TableColLayout cols;
        bool has_two_melds_origin = false;
        std::array<uint8_t, kMaxTileTypes> two_melds_origin_counts{};

        for (const auto& line : lines) {
            std::string t = trim(line);
            if (t.rfind("##", 0) == 0) {
                cur_section = trim(t.substr(t.find_first_not_of('#')));
                section_has_todo = false;
                audit_mode = SectionAuditMode::Default;
                header.clear();
                cols = TableColLayout{};
                has_two_melds_origin = false;
                continue;
            }
            {
                SectionMeta meta;
                if (parse_mt_meta_comment(t, meta)) {
                    if (meta.has_audit) audit_mode = meta.audit_mode;
                    continue;
                }
            }
            if (t.find("TODO") != std::string::npos) {
                section_has_todo = true;
                continue;
            }
            if (audit_mode == SectionAuditMode::Off) continue;

            auto cells = split_table_cells(line);
            if (cells.size() < 4) {
                header.clear();
                cols = TableColLayout{};
                has_two_melds_origin = false;
                continue;
            }
            if (is_separator_row(cells)) continue;

            if (header.empty()) {
                header = cells;
                cols = detect_table_columns(header, audit_mode, false);
                has_two_melds_origin = false;
                continue;
            }

            if (cols.col_hand < 0 || cols.col_tiles < 0) continue;
            if (cols.col_hand >= static_cast<int>(cells.size())) continue;

            TableAuditRow r;
            r.layer = layer;
            r.source_file = fname;
            r.section = cur_section;
            r.raw_hand_expr = cells[cols.col_hand];
            r.structure_name = (cols.col_name >= 0 && cols.col_name < static_cast<int>(cells.size()))
                                   ? cells[cols.col_name]
                                   : ((audit_mode == SectionAuditMode::TwoMeldsNoPair && !cells.empty()) ? cells[0] : "");
            r.is_tenpai_table = cols.is_tenpai_table;
            r.note_tiles = (cols.col_tiles < static_cast<int>(cells.size())) ? cells[cols.col_tiles] : "";
            r.note_kinds = (cols.col_kinds >= 0 && cols.col_kinds < static_cast<int>(cells.size()))
                               ? parse_first_int(cells[cols.col_kinds])
                               : -1;
            r.note_count = (cols.col_count >= 0 && cols.col_count < static_cast<int>(cells.size()))
                               ? parse_first_int(cells[cols.col_count])
                               : -1;

            if (r.raw_hand_expr.empty() || r.raw_hand_expr.find('?') != std::string::npos ||
                r.note_tiles.find('?') != std::string::npos) {
                r.status = TableAuditStatus::TodoOrIncomplete;
                r.message = "原文含空项或问号占位待补全";
                rows.push_back(std::move(r));
                continue;
            }

            auto parsed = parse_hand(r.raw_hand_expr);
            if (!parsed.has_value()) {
                r.status = TableAuditStatus::Skipped;
                r.message = "无法解析牌串";
                rows.push_back(std::move(r));
                continue;
            }

            int n = parsed->total_concealed();
            std::vector<TileId> comp_vec;

            if (audit_mode == SectionAuditMode::TwoMeldsNoPair && (n == 5 || n == 6)) {
                if (n == 6) {
                    two_melds_origin_counts = parsed->counts;
                    has_two_melds_origin = true;
                }
                const auto& ref_counts =
                    (n == 5 && has_two_melds_origin && is_counts_subset(parsed->counts, two_melds_origin_counts))
                        ? two_melds_origin_counts
                        : parsed->counts;

                Hand test = *parsed;
                int total_cnt = 0;
                for (TileId cand_t = 0; cand_t < kSuitedTileCount; ++cand_t) {
                    if (!space.allows(cand_t) || ref_counts[cand_t] >= 4) continue;
                    test.counts[cand_t]++;
                    bool completes = false;
                    if (n == 5) {
                        completes = can_form_exact_melds(test.counts, 2);
                    } else {
                        for (TileId d = 0; d < kSuitedTileCount; ++d) {
                            if (test.counts[d] == 0) continue;
                            test.counts[d]--;
                            if (can_form_exact_melds(test.counts, 2)) completes = true;
                            test.counts[d]++;
                            if (completes) break;
                        }
                    }
                    test.counts[cand_t]--;
                    if (completes) {
                        comp_vec.push_back(cand_t);
                        total_cnt += std::max(0, 4 - static_cast<int>(ref_counts[cand_t]));
                    }
                }
                r.computed_tiles = tiles_to_compact_zh(comp_vec);
                r.computed_kinds = static_cast<int>(comp_vec.size());
                r.computed_count = total_cnt;
                r.computed_good_kinds = 0;
            } else if (n % 3 == 1) {
                // Standard 3k+1 partial shape (4/7/10/13 tiles): tenpai waits or 1-shanten ukeire
                auto uk = compute_ukeire(*parsed, space, Suit::None, false, false, nullptr, true, n / 3);
                for (const auto& ut : uk.tiles) comp_vec.push_back(ut.tile);
                r.computed_tiles = tiles_to_compact_zh(comp_vec);
                r.computed_kinds = uk.theoretical_kinds;
                r.computed_count = uk.theoretical_count;
                r.computed_good_kinds = uk.good_shape_kinds;
            } else if (n % 3 == 2) {
                // 3k+2 strong pair-building block (e.g. 5-tile 221/212 or 8-tile 双大肚 23345667万 / 边肚+大肚 11234556万):
                // find every tile t such that (hand + t - some discard d) completes k melds + 1 pair!
                int target_sets = n / 3;
                Hand test = *parsed;
                int total_cnt = 0;
                for (TileId cand_t = 0; cand_t < kSuitedTileCount; ++cand_t) {
                    if (!space.allows(cand_t) || test.counts[cand_t] >= 4) continue;
                    test.counts[cand_t]++;
                    bool completes = false;
                    for (TileId d = 0; d < kSuitedTileCount; ++d) {
                        if (test.counts[d] == 0) continue;
                        test.counts[d]--;
                        auto sh = compute_shanten(test, space, Suit::None, false, false, target_sets);
                        test.counts[d]++;
                        if (sh.overall == -1) {
                            completes = true;
                            break;
                        }
                    }
                    test.counts[cand_t]--;
                    if (completes) {
                        comp_vec.push_back(cand_t);
                        total_cnt += std::max(0, 4 - static_cast<int>(parsed->counts[cand_t]));
                    }
                }
                r.computed_tiles = tiles_to_compact_zh(comp_vec);
                r.computed_kinds = static_cast<int>(comp_vec.size());
                r.computed_count = total_cnt;
                r.computed_good_kinds = 0;
            } else {
                r.status = TableAuditStatus::Mismatch;
                r.message = "牌张数为 " + std::to_string(n) + " 张（非 3k+1 或 3k+2 结构）";
                rows.push_back(std::move(r));
                continue;
            }

            // Compare tile sets & counts against note
            auto note_vec = parse_tile_list(r.note_tiles);
            std::sort(note_vec.begin(), note_vec.end());
            note_vec.erase(std::unique(note_vec.begin(), note_vec.end()), note_vec.end());
            std::sort(comp_vec.begin(), comp_vec.end());

            bool kinds_ok = (r.note_kinds < 0 || r.note_kinds == r.computed_kinds);
            bool count_ok = (r.note_count < 0 || r.note_count == r.computed_count);
            bool set_ok = (note_vec == comp_vec);

            if (kinds_ok && count_ok && set_ok) {
                r.status = TableAuditStatus::Match;
                r.message = section_has_todo ? "经算法核实一致（原章节标有 TODO）" : "完全一致";
            } else {
                r.status = TableAuditStatus::Mismatch;
                std::string msg = "存在差异：";
                if (!set_ok) msg += "牌集合应为 " + r.computed_tiles + "；";
                if (!kinds_ok) msg += "门数 " + std::to_string(r.note_kinds) + "→" + std::to_string(r.computed_kinds) + "；";
                if (!count_ok) msg += "机会数 " + std::to_string(r.note_count) + "→" + std::to_string(r.computed_count);
                r.message = msg;
            }
            rows.push_back(std::move(r));
        }
    }

    return rows;
}

} // namespace mt
