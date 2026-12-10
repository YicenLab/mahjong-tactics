#pragma once

#include "core/ruleset.hpp"
#include "core/tile.hpp"
#include "sync/memory_models.hpp"

#include <filesystem>
#include <string>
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

struct KbEntry {
    std::string id;
    KbLayer layer = KbLayer::PersonalBuiltin;
    std::string scope = "common"; // "personal", "common", "sichuan", ...
    std::string category;
    std::string source_file;      // Basename e.g. "麻将口诀.md"
    std::string heading;          // Section title
    std::string summary;          // Concise core takeaway
    std::string body;             // Full markdown section text
    std::vector<std::string> tags;
    int priority = 50;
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
    void parse_personal_markdown(const std::filesystem::path& file, KbLayer layer);
    void parse_builtin_markdown(const std::filesystem::path& file, const std::string& default_scope);
};

} // namespace mt
