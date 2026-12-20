#pragma once

#include "core/ruleset.hpp"
#include "core/tile.hpp"
#include "sync/memory_models.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace mt {

enum class KbLayer : uint8_t {
    PersonalLive = 0,    // Local personal notes (雀理手札) live read-only override
    PersonalBuiltin = 1, // Bundled data/personal_kb snapshot
    GeneralBuiltin = 2   // Bundled data/builtin_kb/{common, <ruleset>}
};

enum class KbMountMode : uint8_t {
    PersonalFirstWithBuiltin = 0, // Personal primary + General fills gaps / collapsible supplement
    PersonalOnly = 1,
    BuiltinOnly = 2
};

struct KbConfig {
    KbMountMode mount_mode = KbMountMode::PersonalFirstWithBuiltin;
    bool enable_personal_live_override = true;
    std::filesystem::path personal_live_dir;
    std::filesystem::path personal_builtin_dir = "data/personal_kb";
    std::filesystem::path general_builtin_dir = "data/builtin_kb";
};

enum class KbFlashcardMode : uint8_t {
    Auto = 0,
    QaOnly = 1,
    TableOnly = 2,
    SummaryOnly = 3,
    Off = 4
};

struct KbEntry {
    std::string id;
    KbLayer layer = KbLayer::PersonalBuiltin;
    std::string scope = "common"; // "personal", "common", "sichuan", ...
    std::string category;
    std::string deck_override;    // Optional explicit deck id ("deck_personal_tenpai" / "deck_personal_koujue" / "deck_builtin_*")
    std::string source_file;      // Basename e.g. "00 雀理手札-川麻.md"
    std::string lesson_title;     // Optional file-level display title (`<!-- mt: 课程=... -->`)
    int lesson_order = 1000;      // Optional file-level sort order (`<!-- mt: 排序=... -->`)
    std::string parent_heading;   // Optional parent `## ` chapter heading when split at `### ` leaf level
    std::string heading;          // Section title
    std::string summary;          // Concise core takeaway
    std::string body;             // Full markdown section text
    std::vector<std::string> tags;
    std::vector<std::string> title_matched_tags; // Tags declared explicitly or matched in title/headings
    int priority = 50;
    KbFlashcardMode flashcard_mode = KbFlashcardMode::Auto;
    bool flashcard_enabled = false;
};

struct KbQueryResult {
    std::vector<KbEntry> primary;       // Displayed directly (Personal prioritized)
    std::vector<KbEntry> supplementary; // Builtin entries for tags already covered by Personal (collapsed)
};

struct KbLoadDiagnostics {
    bool personal_live_active = false;
    int personal_file_count = 0;
    int personal_entry_count = 0;
    int general_file_count = 0;
    int general_entry_count = 0;
    std::string personal_source_path;
};

enum class TableAuditStatus : uint8_t {
    Match = 0,
    Mismatch = 1,
    TodoOrIncomplete = 2,
    Skipped = 3
};

struct TableAuditRow {
    KbLayer layer = KbLayer::PersonalBuiltin;
    std::string source_file;
    std::string section;
    std::string raw_hand_expr;
    std::string structure_name;
    bool is_tenpai_table = false;
    std::string note_tiles;
    int note_kinds = -1;
    int note_count = -1;
    std::string computed_tiles;
    int computed_kinds = 0;
    int computed_count = 0;
    int computed_good_kinds = 0;
    TableAuditStatus status = TableAuditStatus::Skipped;
    std::string message;
};

std::string kb_layer_badge(KbLayer layer, const std::string& scope = "");

// Resolves a pure Chinese tag label (e.g. "对对胡转章", "单调将") or canonical English tag to the engine's canonical tag_id.
std::string resolve_canonical_tag_id(std::string_view label);

// Resolves a deck label (e.g. "核心牌型", "口诀策略", "新手入门", "通用进阶") to its canonical deck_id, or empty if unrecognized.
std::string resolve_personal_deck_id(std::string_view label);

// Strips leading section numbering (e.g. "1.1 ", "2.3.1 ", "一、") for semantic heading matching.
std::string_view strip_heading_numbering(std::string_view heading);
bool is_core_takeaway_heading(std::string_view heading);
bool is_flashcards_heading(std::string_view heading);
bool is_flashcard_block_marker(std::string_view trimmed_line);

class KnowledgeBase {
public:
    KnowledgeBase() = default;

    void reload(const KbConfig& cfg, const std::string& active_ruleset_id = "sichuan");

    KbQueryResult query_by_tags(
        const std::vector<std::string>& tags,
        const std::string& active_ruleset_id,
        KbMountMode mode) const;

    std::vector<KbEntry> all_entries() const;
    const KbLoadDiagnostics& diagnostics() const { return diag_; }

    // Extracts structured MemoryCards for seeding SRS decks (distinctly tagged PersonalKb vs BuiltinKb).
    std::vector<MemoryCard> extract_seed_flashcards() const;

    // Audits every pattern table across loaded personal & builtin markdown files (strictly read-only).
    std::vector<TableAuditRow> verify_all_tables(const IRuleset& ruleset) const;

private:
    std::vector<KbEntry> personal_entries_;
    std::vector<KbEntry> general_entries_;
    std::vector<std::pair<KbLayer, std::filesystem::path>> loaded_files_;
    KbLoadDiagnostics diag_;

    void load_personal_dir(const std::filesystem::path& dir, KbLayer layer);
    void load_builtin_dir(const std::filesystem::path& dir, const std::string& scope);
    void parse_markdown_document(const std::filesystem::path& file, KbLayer layer, const std::string& default_scope);
};

} // namespace mt
