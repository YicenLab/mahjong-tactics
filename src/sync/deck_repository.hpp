#pragma once

#include "sync/memory_models.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace mt {

class IDeckRepository {
public:
    virtual ~IDeckRepository() = default;

    virtual std::vector<StudyDeck> list_decks() const = 0;
    virtual std::vector<MemoryCard> list_cards(const std::string& deck_id = "") const = 0;
    virtual std::optional<MemoryCard> get_card(const std::string& card_uuid) const = 0;
    virtual ReviewProgress get_progress(const std::string& card_uuid) const = 0;
    virtual void set_active_ruleset(const std::string& /*ruleset_id*/) {}
    virtual const std::string& active_ruleset() const { static const std::string kEmpty; return kEmpty; }

    virtual void upsert_deck(const StudyDeck& deck) = 0;
    virtual void upsert_card(const MemoryCard& card) = 0;
    virtual bool remove_card(const std::string& card_uuid) = 0;
    virtual void save_progress(const ReviewProgress& progress) = 0;

    virtual std::vector<MemoryCard> due_cards(const std::string& deck_id = "", int64_t now_sec = 0) const = 0;
    virtual DeckStats compute_stats(const std::string& deck_id = "", int64_t now_sec = 0) const = 0;

    // Incremental remote sync contract hooks
    virtual SyncCursor sync_cursor() const = 0;
    virtual void set_sync_cursor(const SyncCursor& cursor) = 0;
    virtual SyncDelta collect_dirty_delta() const = 0;
    virtual void mark_synced(uint64_t new_revision) = 0;
    virtual int apply_remote_delta(const SyncDelta& delta) = 0;

    virtual bool save() const = 0;
    virtual bool load() = 0;
    virtual bool export_backup_json(const std::filesystem::path& file) const = 0;
    virtual bool import_backup_json(const std::filesystem::path& file) = 0;
};

class LocalJsonDeckRepository final : public IDeckRepository {
public:
    explicit LocalJsonDeckRepository(std::filesystem::path userdata_dir);

    std::vector<StudyDeck> list_decks() const override;
    std::vector<MemoryCard> list_cards(const std::string& deck_id = "") const override;
    std::optional<MemoryCard> get_card(const std::string& card_uuid) const override;
    ReviewProgress get_progress(const std::string& card_uuid) const override;

    void upsert_deck(const StudyDeck& deck) override;
    void upsert_card(const MemoryCard& card) override;
    bool remove_card(const std::string& card_uuid) override;
    void save_progress(const ReviewProgress& progress) override;

    std::vector<MemoryCard> due_cards(const std::string& deck_id = "", int64_t now_sec = 0) const override;
    DeckStats compute_stats(const std::string& deck_id = "", int64_t now_sec = 0) const override;
    void set_active_ruleset(const std::string& ruleset_id) override { active_ruleset_id_ = ruleset_id; }
    const std::string& active_ruleset() const override { return active_ruleset_id_; }

    SyncCursor sync_cursor() const override { return cursor_; }
    void set_sync_cursor(const SyncCursor& cursor) override { cursor_ = cursor; }
    SyncDelta collect_dirty_delta() const override;
    void mark_synced(uint64_t new_revision) override;
    int apply_remote_delta(const SyncDelta& delta) override;

    bool save() const override;
    bool load() override;
    bool export_backup_json(const std::filesystem::path& file) const override;
    bool import_backup_json(const std::filesystem::path& file) override;

    // Ensures default study decks exist (personal KB, builtin KB, mistake notebook)
    void ensure_default_decks();

private:
    std::filesystem::path userdata_dir_;
    std::string active_ruleset_id_;
    std::unordered_map<std::string, StudyDeck> decks_;
    std::unordered_map<std::string, MemoryCard> cards_;
    std::unordered_map<std::string, ReviewProgress> progress_;
    SyncCursor cursor_;
};

} // namespace mt
