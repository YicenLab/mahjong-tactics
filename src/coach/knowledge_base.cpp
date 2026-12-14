#include "coach/knowledge_base.hpp"

#include "core/shanten.hpp"
#include "core/ukeire.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>
#include <sstream>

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

bool contains(const std::string& haystack, const char* needle) {
    return haystack.find(needle) != std::string::npos;
}

std::vector<std::string> infer_personal_tags(const std::string& filename, const std::string& heading, const std::string& body) {
    std::vector<std::string> tags;
    auto add = [&](const char* t) {
        if (std::find(tags.begin(), tags.end(), t) == tags.end()) tags.emplace_back(t);
    };

    std::string combined = filename + " " + heading + " " + body;
    if (contains(combined, "六搭不拆三") || contains(combined, "对搭")) add("six_blocks_keep_three");
    if (contains(combined, "边肚") || contains(combined, "大肚")) add("biandu_vs_dadu");
    if (contains(combined, "一对定将") || contains(combined, "三对拆对") || contains(combined, "五对摸一")) {
        add("pair_count_rule");
        add("qidui_pivot");
    }
    if (contains(combined, "一四七打一") || contains(combined, "二五八打五")) add("suji_147_258_369");
    if (contains(combined, "先拆边后拆卡")) add("edge_before_kanchan");
    if (contains(combined, "四人抬轿")) add("siren_taijiao");
    if (contains(combined, "七人抬轿")) add("qiren_taijiao");
    if (contains(combined, "强靠对")) add("strong_kaodui");
    if (contains(combined, "传递功能")) add("sequence_transfer");
    if (contains(combined, "听牌牌型") || contains(combined, "复合型听牌") || contains(combined, "暗刻+单张") ||
        contains(combined, "四连牌型") || contains(combined, "七连牌型")) {
        add("wait_patterns");
        add("multi_wait_shapes");
    }
    if (contains(combined, "一进听") || contains(combined, "两对半") || contains(combined, "一对三单") || contains(combined, "一对双搭")) {
        add("yijinting_tier");
    }
    if (contains(combined, "单调将")) add("tanki_priority");
    if (contains(combined, "缺门优势") || contains(combined, "天缺") || contains(combined, "盯防") || contains(combined, "逃跑")) {
        add("opponent_early_void");
        add("defense_retreat");
        add("dangerous_live_tile");
        add("qingyise_threat");
        add("live_hoarding");
    }
    return tags;
}

std::string make_concise_summary(const std::string& body, size_t max_lines = 5) {
    auto lines = split_lines(body);
    std::string out;
    size_t taken = 0;
    for (const auto& l : lines) {
        std::string t = trim(l);
        if (t.empty() || t.rfind("###", 0) == 0 || t.rfind("| ---", 0) == 0 || t.rfind("|---", 0) == 0) continue;
        if (!out.empty()) out += "\n";
        out += t;
        if (++taken >= max_lines) break;
    }
    return out;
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

bool dir_has_markdown_files(const std::filesystem::path& dir) {
    std::error_code ec;
    if (dir.empty() || !std::filesystem::is_directory(dir, ec)) return false;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (ec) break;
        if (entry.is_regular_file(ec) && entry.path().extension() == ".md") return true;
    }
    return false;
}

} // namespace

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
        parse_personal_markdown(f, layer);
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
        parse_builtin_markdown(f, scope);
    }
}

void KnowledgeBase::parse_personal_markdown(const std::filesystem::path& file, KbLayer layer) {
    std::string content = read_utf8_file(file);
    if (content.empty()) return;
    std::string fname = path_to_utf8(file.filename());
    auto lines = split_lines(content);

    std::string doc_title = path_to_utf8(file.stem());
    std::string cur_heading = doc_title;
    std::string cur_body;
    int sec_idx = 0;

    auto flush = [&]() {
        std::string b = trim(cur_body);
        if (b.empty()) return;
        KbEntry e;
        e.id = "personal_" + fname + "_" + std::to_string(++sec_idx);
        e.layer = layer;
        e.scope = "personal";
        e.source_file = fname;
        e.heading = cur_heading;
        e.body = b;
        e.summary = make_concise_summary(b, 6);
        e.tags = infer_personal_tags(fname, cur_heading, b);
        e.priority = 100;
        e.flashcard_enabled = true;
        personal_entries_.push_back(std::move(e));
        cur_body.clear();
    };

    for (const auto& line : lines) {
        if (line.rfind("# ", 0) == 0) {
            flush();
            doc_title = trim(line.substr(2));
            cur_heading = doc_title;
        } else if (line.rfind("## ", 0) == 0) {
            flush();
            cur_heading = trim(line.substr(3));
        } else {
            cur_body += line + "\n";
        }
    }
    flush();
}

void KnowledgeBase::parse_builtin_markdown(const std::filesystem::path& file, const std::string& default_scope) {
    std::string content = read_utf8_file(file);
    if (content.empty()) return;
    std::string fname = path_to_utf8(file.filename());
    auto lines = split_lines(content);

    KbEntry cur;
    bool in_frontmatter = false;
    bool has_active = false;
    std::string body_acc;
    std::string core_acc;
    bool in_core_section = false;

    auto flush = [&]() {
        if (!has_active) return;
        cur.body = trim(body_acc);
        cur.summary = trim(core_acc).empty() ? make_concise_summary(cur.body, 5) : trim(core_acc);
        if (cur.scope.empty()) cur.scope = default_scope;
        if (cur.heading.empty()) cur.heading = cur.id;
        general_entries_.push_back(std::move(cur));
        cur = KbEntry{};
        body_acc.clear();
        core_acc.clear();
        in_core_section = false;
        has_active = false;
    };

    for (size_t i = 0; i < lines.size(); ++i) {
        std::string t = trim(lines[i]);
        if (t == "---") {
            if (!in_frontmatter) {
                flush();
                in_frontmatter = true;
                has_active = true;
                cur = KbEntry{};
                cur.layer = KbLayer::GeneralBuiltin;
                cur.scope = default_scope;
                cur.source_file = fname;
            } else {
                in_frontmatter = false;
            }
            continue;
        }
        if (in_frontmatter) {
            auto colon = t.find(':');
            if (colon != std::string::npos) {
                std::string k = trim(t.substr(0, colon));
                std::string v = trim(t.substr(colon + 1));
                if (k == "id") cur.id = v;
                else if (k == "scope") cur.scope = v;
                else if (k == "category") cur.category = v;
                else if (k == "priority") cur.priority = parse_first_int(v);
                else if (k == "flashcard") cur.flashcard_enabled = (v == "true");
                else if (k == "tags") {
                    if (!v.empty() && v.front() == '[') v.erase(0, 1);
                    if (!v.empty() && v.back() == ']') v.pop_back();
                    std::istringstream ss(v);
                    std::string item;
                    while (std::getline(ss, item, ',')) {
                        std::string tok = trim(item);
                        if (!tok.empty()) cur.tags.push_back(tok);
                    }
                }
            }
            continue;
        }

        if (!has_active) continue;
        if (lines[i].rfind("## ", 0) == 0) {
            cur.heading = trim(lines[i].substr(3));
            in_core_section = false;
            continue;
        }
        if (lines[i].rfind("### ", 0) == 0) {
            std::string sub = trim(lines[i].substr(4));
            in_core_section = (sub.find("核心结论") != std::string::npos);
        } else if (in_core_section && !t.empty()) {
            core_acc += t + "\n";
        }
        body_acc += lines[i] + "\n";
    }
    flush();
}

KbQueryResult KnowledgeBase::query_by_tags(
    const std::vector<std::string>& tags,
    const std::string& active_ruleset_id,
    KbMountMode mode) const {
    KbQueryResult res;
    if (tags.empty()) return res;

    std::set<std::string> tag_set(tags.begin(), tags.end());
    std::set<std::string> covered_by_personal;
    std::set<std::string> seen_ids;

    // 1. Query personal layer first
    if (mode != KbMountMode::BuiltinOnly) {
        for (const auto& e : personal_entries_) {
            std::vector<std::string> hits;
            for (const auto& t : e.tags) {
                if (tag_set.count(t)) hits.push_back(t);
            }
            if (!hits.empty() && !seen_ids.count(e.id)) {
                res.primary.push_back(e);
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

            if (fills_gap || mode == KbMountMode::BuiltinOnly) {
                res.primary.push_back(e);
            } else {
                res.supplementary.push_back(e);
            }
        }
    }

    auto sorter = [](const KbEntry& a, const KbEntry& b) {
        if (a.layer != b.layer) return static_cast<int>(a.layer) < static_cast<int>(b.layer);
        return a.priority > b.priority;
    };
    std::sort(res.primary.begin(), res.primary.end(), sorter);
    std::sort(res.supplementary.begin(), res.supplementary.end(), sorter);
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
    int seq = 0;

    // 1. Seed cards from core notes (雀理手札)
    for (const auto& e : personal_entries_) {
        auto lines = split_lines(e.body);
        bool extracted_table = false;
        std::vector<std::string> header;
        for (const auto& l : lines) {
            auto cells = split_table_cells(l);
            if (cells.size() >= 4) {
                if (is_separator_row(cells)) continue;
                if (header.empty()) {
                    header = cells;
                    continue;
                }
                std::string raw_hand = cells[0];
                if (raw_hand.empty() || raw_hand.find('?') != std::string::npos) continue;
                auto parsed = parse_hand(raw_hand);
                if (!parsed.has_value()) continue;

                MemoryCard c;
                c.uuid = "seed_p_" + std::to_string(++seq) + "_" + parsed->to_string_code();
                c.deck_id = (e.source_file.find("听牌") != std::string::npos ||
                             e.source_file.find("必须记") != std::string::npos)
                                ? "deck_personal_tenpai"
                                : "deck_personal_koujue";
                c.kind = CardKind::StaticPatternFlashcard;
                c.source_layer = CardSourceLayer::PersonalKb;
                c.source_doc = e.source_file;
                c.ruleset_scope = "common";
                c.title = cells[1].empty() ? e.heading : (e.heading + " · " + cells[1]);
                c.hand_code = parsed->to_string_code();
                bool is_tenpai = (e.source_file.find("听牌") != std::string::npos);
                c.question = is_tenpai ? ("判断该牌型【" + cells[1] + "】的全部听牌及门数/机会数：")
                                       : ("判断该牌型【" + cells[1] + "】的有效进张门数与结构特点：");
                std::string tiles_col = (cells.size() > 3 && is_tenpai) ? cells[3] : cells[2];
                auto ans_tiles = parse_tile_list(tiles_col);
                if (!ans_tiles.empty()) c.answer_tiles = tiles_to_compact_code(ans_tiles);
                c.answer_text = "来源: " + e.source_file + " / " + e.heading + "\n集合: " + tiles_col;
                if (cells.size() >= 5) c.answer_text += "（" + cells[3] + " / " + cells[4] + "）";
                c.tags = e.tags;
                c.updated_at = now;
                cards.push_back(std::move(c));
                extracted_table = true;
            } else {
                header.clear();
            }
        }
        if (!extracted_table && !e.summary.empty()) {
            MemoryCard c;
            c.uuid = "seed_pt_" + std::to_string(++seq);
            c.deck_id = "deck_personal_koujue";
            c.kind = CardKind::StaticPatternFlashcard;
            c.source_layer = CardSourceLayer::PersonalKb;
            c.source_doc = e.source_file;
            c.ruleset_scope = "common";
            c.title = e.heading;
            c.question = "回忆《" + e.source_file + "》中关于【" + e.heading + "】的核心口诀与原则：";
            c.answer_text = e.summary;
            c.tags = e.tags;
            c.updated_at = now;
            cards.push_back(std::move(c));
        }
    }

    // 2. Seed cards from the builtin KB (- Q: / - A: blocks)
    for (const auto& e : general_entries_) {
        if (!e.flashcard_enabled) continue;
        const bool is_beginner = e.category == "beginner";
        int entry_card_number = 0;
        auto lines = split_lines(e.body);
        std::string pending_q;
        for (const auto& l : lines) {
            std::string t = trim(l);
            if (t.rfind("- Q:", 0) == 0 || t.rfind("- Q：", 0) == 0) {
                pending_q = trim(t.substr(4));
            } else if ((t.rfind("- A:", 0) == 0 || t.rfind("- A：", 0) == 0) && !pending_q.empty()) {
                std::string ans = trim(t.substr(4));
                MemoryCard c;
                if (is_beginner) {
                    // Keep beginner cards independent of other entries and preserve existing advanced card IDs.
                    c.uuid = "seed_b_" + e.id + "_" + std::to_string(++entry_card_number);
                    c.deck_id = "deck_builtin_beginner";
                } else {
                    c.uuid = "seed_b_" + e.id + "_" + std::to_string(++seq);
                    c.deck_id = "deck_builtin_advanced";
                }
                c.kind = CardKind::StaticPatternFlashcard;
                c.source_layer = CardSourceLayer::BuiltinKb;
                c.source_doc = e.source_file;
                c.ruleset_scope = e.scope.empty() ? "common" : e.scope;
                c.title = e.heading;
                c.question = pending_q;
                c.answer_text = ans;
                c.tags = e.tags;
                c.updated_at = now;
                cards.push_back(std::move(c));
                pending_q.clear();
            }
        }
    }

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

        std::vector<std::string> header;
        int col_hand = -1, col_name = -1, col_tiles = -1, col_kinds = -1, col_count = -1;
        bool is_tenpai_table = false;

        for (const auto& line : lines) {
            std::string t = trim(line);
            if (t.rfind("##", 0) == 0) {
                cur_section = trim(t.substr(t.find_first_not_of('#')));
                section_has_todo = false;
                header.clear();
                continue;
            }
            if (t.find("TODO") != std::string::npos) {
                section_has_todo = true;
                continue;
            }

            auto cells = split_table_cells(line);
            if (cells.size() < 4) {
                header.clear();
                continue;
            }
            if (is_separator_row(cells)) continue;

            if (header.empty()) {
                header = cells;
                col_hand = col_name = col_tiles = col_kinds = col_count = -1;
                is_tenpai_table = false;
                for (int c = 0; c < static_cast<int>(header.size()); ++c) {
                    if (contains(header[c], "名称")) {
                        if (col_name < 0) col_name = c;
                    } else if (contains(header[c], "牌组结构") || contains(header[c], "典型牌例")) {
                        if (col_hand < 0) col_hand = c;
                    } else if (contains(header[c], "听牌集合")) {
                        col_tiles = c;
                        is_tenpai_table = true;
                    } else if (contains(header[c], "进牌集合") || contains(header[c], "进张集合")) {
                        if (col_tiles < 0) col_tiles = c;
                    } else if (contains(header[c], "门数") && !contains(header[c], "优质")) {
                        if (col_kinds < 0) col_kinds = c;
                    } else if (contains(header[c], "机会数") && !contains(header[c], "优质")) {
                        if (col_count < 0) col_count = c;
                    }
                }
                continue;
            }

            if (col_hand < 0 || col_tiles < 0) continue;
            if (col_hand >= static_cast<int>(cells.size())) continue;

            TableAuditRow r;
            r.layer = layer;
            r.source_file = fname;
            r.section = cur_section;
            r.raw_hand_expr = cells[col_hand];
            r.structure_name = (col_name >= 0 && col_name < static_cast<int>(cells.size())) ? cells[col_name] : "";
            r.is_tenpai_table = is_tenpai_table;
            r.note_tiles = (col_tiles < static_cast<int>(cells.size())) ? cells[col_tiles] : "";
            r.note_kinds = (col_kinds >= 0 && col_kinds < static_cast<int>(cells.size())) ? parse_first_int(cells[col_kinds]) : -1;
            r.note_count = (col_count >= 0 && col_count < static_cast<int>(cells.size())) ? parse_first_int(cells[col_count]) : -1;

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

            if (n % 3 == 1) {
                // Standard 3k+1 partial shape (4/7/10/13 tiles): tenpai waits or 1-shanten ukeire
                auto uk = compute_ukeire(*parsed, space, Suit::None, false, false, nullptr, true, n / 3);
                for (const auto& ut : uk.tiles) comp_vec.push_back(ut.tile);
                r.computed_tiles = tiles_to_compact_zh(comp_vec);
                r.computed_kinds = uk.theoretical_kinds;
                r.computed_count = uk.theoretical_count;
                r.computed_good_kinds = uk.good_shape_kinds;
            } else if (n % 3 == 2) {
                // 3k+2 strong pair-building block (e.g. 8-tile 双大肚 23345667万 / 边肚+大肚 11234556万):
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
