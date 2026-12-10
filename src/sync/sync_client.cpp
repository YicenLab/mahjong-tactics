#include "sync/sync_client.hpp"

namespace mt {

HttpSyncClientStub::HttpSyncClientStub(SyncEndpointConfig cfg) : cfg_(std::move(cfg)) {}

bool HttpSyncClientStub::is_configured() const {
    return cfg_.enabled && !cfg_.server_url.empty();
}

SyncResult HttpSyncClientStub::sync_now(IDeckRepository& repo) {
    SyncResult res;
    if (!is_configured()) {
        res.ok = true;
        res.offline_mode = true;
        auto stats = repo.compute_stats();
        res.message = "当前为纯本地模式（已保留 " + std::to_string(stats.dirty_items) +
                      " 条待同步变更，配置远端服务器后即可增量同步）。";
        return res;
    }

    auto delta = repo.collect_dirty_delta();
    auto push_res = push_delta(delta);
    res.ok = false;
    res.offline_mode = true;
    res.message = "远端同步接口已按 REST v1 契约预留（目标: " + cfg_.server_url +
                  "/api/v1/sync/delta），当前版本未启用在线后端传输；可使用本地 JSON 导出备份迁移。";
    (void)push_res;
    return res;
}

SyncResult HttpSyncClientStub::push_delta(const SyncDelta& delta) {
    SyncResult res;
    res.ok = false;
    res.offline_mode = true;
    res.pushed_items = static_cast<int>(delta.decks.size() + delta.cards.size() + delta.progress.size());
    res.message = "远端同步端尚未接入实际 HTTP 后端。";
    return res;
}

SyncDelta HttpSyncClientStub::pull_delta(const SyncCursor& cursor) {
    SyncDelta empty;
    empty.from_revision = cursor.last_pulled_revision;
    empty.to_revision = cursor.last_pulled_revision;
    return empty;
}

PersonalKbDelta HttpSyncClientStub::pull_personal_kb(uint64_t since_revision) {
    PersonalKbDelta empty;
    empty.revision = since_revision;
    return empty;
}

// -----------------------------------------------------------------------------
// InMemoryMockSyncClient
// -----------------------------------------------------------------------------
SyncResult InMemoryMockSyncClient::sync_now(IDeckRepository& repo) {
    auto delta = repo.collect_dirty_delta();
    auto push_res = push_delta(delta);
    auto pulled = pull_delta(repo.sync_cursor());
    int applied = repo.apply_remote_delta(pulled);
    repo.mark_synced(server_rev_);

    SyncResult out;
    out.ok = true;
    out.offline_mode = false;
    out.pushed_items = push_res.pushed_items;
    out.pulled_items = applied;
    out.new_revision = server_rev_;
    out.message = "Mock 同步成功：推送 " + std::to_string(out.pushed_items) + " 项，拉取合并 " +
                  std::to_string(out.pulled_items) + " 项。";
    return out;
}

SyncResult InMemoryMockSyncClient::push_delta(const SyncDelta& delta) {
    int count = 0;
    for (const auto& d : delta.decks) { remote_decks_.push_back(d); count++; }
    for (const auto& c : delta.cards) { remote_cards_.push_back(c); count++; }
    for (const auto& p : delta.progress) { remote_progress_.push_back(p); count++; }
    if (count > 0) server_rev_++;

    SyncResult res;
    res.ok = true;
    res.offline_mode = false;
    res.pushed_items = count;
    res.new_revision = server_rev_;
    return res;
}

SyncDelta InMemoryMockSyncClient::pull_delta(const SyncCursor& cursor) {
    SyncDelta d;
    d.from_revision = cursor.last_pulled_revision;
    d.to_revision = server_rev_;
    d.decks = remote_decks_;
    d.cards = remote_cards_;
    d.progress = remote_progress_;
    return d;
}

PersonalKbDelta InMemoryMockSyncClient::pull_personal_kb(uint64_t since_revision) {
    PersonalKbDelta d;
    d.revision = std::max(since_revision, server_rev_);
    return d;
}

void InMemoryMockSyncClient::seed_remote_card(const MemoryCard& card) {
    remote_cards_.push_back(card);
    server_rev_++;
}

void InMemoryMockSyncClient::seed_remote_progress(const ReviewProgress& prog) {
    remote_progress_.push_back(prog);
    server_rev_++;
}

} // namespace mt
