#pragma once

#include "sync/deck_repository.hpp"
#include "sync/memory_models.hpp"

#include <string>
#include <vector>

namespace mt {

struct SyncEndpointConfig {
    bool enabled = false;
    std::string server_url;
    std::string auth_token;
    std::string user_id = "local-player";
};

struct KbFileDelta {
    std::string filename;
    std::string content_utf8;
    uint64_t revision = 0;
};

struct PersonalKbDelta {
    uint64_t revision = 0;
    std::vector<KbFileDelta> files;
};

class ISyncClient {
public:
    virtual ~ISyncClient() = default;

    virtual bool is_configured() const = 0;
    virtual SyncResult sync_now(IDeckRepository& repo) = 0;
    virtual SyncResult push_delta(const SyncDelta& delta) = 0;
    virtual SyncDelta pull_delta(const SyncCursor& cursor) = 0;
    virtual PersonalKbDelta pull_personal_kb(uint64_t since_revision) = 0;
};

// Reserved HTTP REST sync client stub (returns clean offline status until server endpoint is deployed).
class HttpSyncClientStub final : public ISyncClient {
public:
    explicit HttpSyncClientStub(SyncEndpointConfig cfg = {});

    void update_config(SyncEndpointConfig cfg) { cfg_ = std::move(cfg); }
    const SyncEndpointConfig& config() const { return cfg_; }

    bool is_configured() const override;
    SyncResult sync_now(IDeckRepository& repo) override;
    SyncResult push_delta(const SyncDelta& delta) override;
    SyncDelta pull_delta(const SyncCursor& cursor) override;
    PersonalKbDelta pull_personal_kb(uint64_t since_revision) override;

private:
    SyncEndpointConfig cfg_;
};

// In-memory mock sync server for unit tests and contract verification.
class InMemoryMockSyncClient final : public ISyncClient {
public:
    bool is_configured() const override { return true; }
    SyncResult sync_now(IDeckRepository& repo) override;
    SyncResult push_delta(const SyncDelta& delta) override;
    SyncDelta pull_delta(const SyncCursor& cursor) override;
    PersonalKbDelta pull_personal_kb(uint64_t since_revision) override;

    void seed_remote_card(const MemoryCard& card);
    void seed_remote_progress(const ReviewProgress& prog);
    uint64_t server_revision() const { return server_rev_; }

private:
    uint64_t server_rev_ = 1;
    std::vector<StudyDeck> remote_decks_;
    std::vector<MemoryCard> remote_cards_;
    std::vector<ReviewProgress> remote_progress_;
};

} // namespace mt
