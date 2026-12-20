#include "sync/deck_repository.hpp"
#include "sync/srs_scheduler.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>

namespace mt {

using json = nlohmann::json;

namespace {

json deck_to_json(const StudyDeck& d) {
    return json{
        {"uuid", d.uuid},
        {"name", d.name},
        {"description", d.description},
        {"source_layer", static_cast<int>(d.source_layer)},
        {"revision", d.revision},
        {"updated_at", d.updated_at},
        {"dirty", d.dirty}
    };
}

StudyDeck deck_from_json(const json& j) {
    StudyDeck d;
    d.uuid = j.value("uuid", "");
    d.name = j.value("name", "");
    d.description = j.value("description", "");
    d.source_layer = static_cast<CardSourceLayer>(j.value("source_layer", 0));
    d.revision = j.value("revision", uint64_t{1});
    d.updated_at = j.value("updated_at", int64_t{0});
    d.dirty = j.value("dirty", false);
    return d;
}

json card_to_json(const MemoryCard& c) {
    return json{
        {"uuid", c.uuid},
        {"deck_id", c.deck_id},
        {"kind", static_cast<int>(c.kind)},
        {"source_layer", static_cast<int>(c.source_layer)},
        {"source_doc", c.source_doc},
        {"ruleset_scope", c.ruleset_scope},
        {"title", c.title},
        {"hand_code", c.hand_code},
        {"void_suit", static_cast<int>(c.void_suit)},
        {"question", c.question},
        {"answer_tiles", c.answer_tiles},
        {"answer_text", c.answer_text},
        {"tags", c.tags},
        {"revision", c.revision},
        {"updated_at", c.updated_at},
        {"dirty", c.dirty}
    };
}

MemoryCard card_from_json(const json& j) {
    MemoryCard c;
    c.uuid = j.value("uuid", "");
    c.deck_id = j.value("deck_id", "");
    c.kind = static_cast<CardKind>(j.value("kind", 0));
    c.source_layer = static_cast<CardSourceLayer>(j.value("source_layer", 0));
    c.source_doc = j.value("source_doc", "");
    c.ruleset_scope = j.value("ruleset_scope", "");
    if (c.ruleset_scope.empty()) {
        // Losslessly backfill ruleset_scope for legacy memory_store.json entries
        c.ruleset_scope = (c.uuid.rfind("seed_b_sc_", 0) == 0) ? "sichuan" : "common";
    }
    c.title = j.value("title", "");
    c.hand_code = j.value("hand_code", "");
    c.void_suit = static_cast<Suit>(j.value("void_suit", 255));
    c.question = j.value("question", "");
    c.answer_tiles = j.value("answer_tiles", "");
    c.answer_text = j.value("answer_text", "");
    if (j.contains("tags") && j["tags"].is_array()) {
        for (const auto& t : j["tags"]) c.tags.push_back(t.get<std::string>());
    }
    c.revision = j.value("revision", uint64_t{1});
    c.updated_at = j.value("updated_at", int64_t{0});
    c.dirty = j.value("dirty", false);
    return c;
}

json progress_to_json(const ReviewProgress& p) {
    return json{
        {"card_uuid", p.card_uuid},
        {"repetitions", p.repetitions},
        {"interval_days", p.interval_days},
        {"ease_factor", p.ease_factor},
        {"next_review_at", p.next_review_at},
        {"last_reviewed_at", p.last_reviewed_at},
        {"correct_count", p.correct_count},
        {"wrong_count", p.wrong_count},
        {"revision", p.revision},
        {"updated_at", p.updated_at},
        {"dirty", p.dirty}
    };
}

ReviewProgress progress_from_json(const json& j) {
    ReviewProgress p;
    p.card_uuid = j.value("card_uuid", "");
    p.repetitions = j.value("repetitions", 0);
    p.interval_days = j.value("interval_days", 0);
    p.ease_factor = j.value("ease_factor", 2.5);
    p.next_review_at = j.value("next_review_at", int64_t{0});
    p.last_reviewed_at = j.value("last_reviewed_at", int64_t{0});
    p.correct_count = j.value("correct_count", 0);
    p.wrong_count = j.value("wrong_count", 0);
    p.revision = j.value("revision", uint64_t{1});
    p.updated_at = j.value("updated_at", int64_t{0});
    p.dirty = j.value("dirty", false);
    return p;
}

} // namespace

LocalJsonDeckRepository::LocalJsonDeckRepository(std::filesystem::path userdata_dir)
    : userdata_dir_(std::move(userdata_dir)) {
    ensure_default_decks();
}

void LocalJsonDeckRepository::ensure_default_decks() {
    auto ensure = [&](const std::string& id, const std::string& name, const std::string& desc, CardSourceLayer layer) {
        auto it = decks_.find(id);
        if (it == decks_.end()) {
            StudyDeck d;
            d.uuid = id;
            d.name = name;
            d.description = desc;
            d.source_layer = layer;
            d.revision = 1;
            d.updated_at = now_epoch_seconds();
            decks_[id] = std::move(d);
        } else if (it->second.description.find("A7-雀神") != std::string::npos ||
                   it->second.name.rfind("个人笔记 · ", 0) == 0 ||
                   it->second.name == "雀理手札 · 听牌与复合形" ||
                   it->second.name == "雀理手札 · 口诀与选叫" ||
                   it->second.name == "通用进阶 · 川麻与牌理" ||
                   it->second.description.find("定缺") != std::string::npos ||
                   it->second.description.find("川麻开局") != std::string::npos) {
            // Seamlessly migrate legacy built-in deck labels while preserving all user SRS progress
            it->second.name = name;
            it->second.description = desc;
        }
    };
    ensure("deck_personal_tenpai", "雀理手札 · 牌效与牌型", "个人手札：拆搭、必记牌型、多面听与进阶选叫", CardSourceLayer::PersonalKb);
    ensure("deck_personal_koujue", "雀理手札 · 博弈与算牌", "个人手札：阶段攻防、盯防控牌、算牌与期望策略", CardSourceLayer::PersonalKb);
    ensure("deck_builtin_advanced", "通用进阶 · 牌理与实战", "源自内置《通用进阶知识库》牌效、构筑与实战策略闪卡", CardSourceLayer::BuiltinKb);
    ensure("deck_builtin_beginner", "麻将基础 · 新手入门", "认牌、摸打、胡牌、听牌与当前玩法基础规则", CardSourceLayer::BuiltinKb);
    ensure("deck_user_mistakes", "我的实战错题本", "练习中一键收藏的实战何切与局势错题", CardSourceLayer::UserMistake);
}

namespace {

int deck_display_rank(const StudyDeck& d) {
    if (d.uuid == "deck_builtin_beginner") return 0;
    if (d.uuid == "deck_builtin_advanced") return 1;
    if (d.uuid == "deck_personal_tenpai") return 2;
    if (d.uuid == "deck_personal_koujue") return 3;
    if (d.uuid == "deck_user_mistakes") return 4;
    return 100 + static_cast<int>(d.source_layer);
}

bool card_visible_in_ruleset(const MemoryCard& c, const std::string& active_ruleset_id) {
    if (active_ruleset_id.empty() || c.ruleset_scope.empty() || c.ruleset_scope == "common") return true;
    return c.ruleset_scope == active_ruleset_id;
}

} // namespace

std::vector<StudyDeck> LocalJsonDeckRepository::list_decks() const {
    std::vector<StudyDeck> out;
    out.reserve(decks_.size());
    for (const auto& [k, v] : decks_) out.push_back(v);
    std::sort(out.begin(), out.end(), [](const StudyDeck& a, const StudyDeck& b) {
        const int ra = deck_display_rank(a);
        const int rb = deck_display_rank(b);
        if (ra != rb) return ra < rb;
        return a.uuid < b.uuid;
    });
    return out;
}

std::vector<MemoryCard> LocalJsonDeckRepository::list_cards(const std::string& deck_id) const {
    std::vector<MemoryCard> out;
    for (const auto& [k, v] : cards_) {
        if ((deck_id.empty() || v.deck_id == deck_id) && card_visible_in_ruleset(v, active_ruleset_id_)) {
            out.push_back(v);
        }
    }
    std::sort(out.begin(), out.end(), [](const MemoryCard& a, const MemoryCard& b) {
        return a.uuid < b.uuid;
    });
    return out;
}

std::optional<MemoryCard> LocalJsonDeckRepository::get_card(const std::string& card_uuid) const {
    auto it = cards_.find(card_uuid);
    if (it == cards_.end()) return std::nullopt;
    return it->second;
}

ReviewProgress LocalJsonDeckRepository::get_progress(const std::string& card_uuid) const {
    auto it = progress_.find(card_uuid);
    if (it != progress_.end()) return it->second;
    ReviewProgress fresh;
    fresh.card_uuid = card_uuid;
    return fresh;
}

void LocalJsonDeckRepository::upsert_deck(const StudyDeck& deck) {
    if (deck.uuid.empty()) return;
    decks_[deck.uuid] = deck;
}

void LocalJsonDeckRepository::upsert_card(const MemoryCard& card) {
    if (card.uuid.empty()) return;
    cards_[card.uuid] = card;
    if (progress_.find(card.uuid) == progress_.end()) {
        ReviewProgress p;
        p.card_uuid = card.uuid;
        progress_[card.uuid] = p;
    }
}

bool LocalJsonDeckRepository::remove_card(const std::string& card_uuid) {
    if (card_uuid.empty()) return false;
    const size_t erased = cards_.erase(card_uuid);
    progress_.erase(card_uuid);
    return erased > 0;
}

void LocalJsonDeckRepository::save_progress(const ReviewProgress& progress) {
    if (progress.card_uuid.empty()) return;
    progress_[progress.card_uuid] = progress;
}

std::vector<MemoryCard> LocalJsonDeckRepository::due_cards(const std::string& deck_id, int64_t now_sec) const {
    if (now_sec <= 0) now_sec = now_epoch_seconds();
    std::vector<MemoryCard> out;
    for (const auto& card : list_cards(deck_id)) {
        auto p = get_progress(card.uuid);
        if (SrsScheduler::is_due(p, now_sec)) out.push_back(card);
    }
    std::sort(out.begin(), out.end(), [&](const MemoryCard& a, const MemoryCard& b) {
        const auto ta = get_progress(a.uuid).next_review_at;
        const auto tb = get_progress(b.uuid).next_review_at;
        if (ta != tb) return ta < tb;
        return a.uuid < b.uuid;
    });
    return out;
}

DeckStats LocalJsonDeckRepository::compute_stats(const std::string& deck_id, int64_t now_sec) const {
    if (now_sec <= 0) now_sec = now_epoch_seconds();
    DeckStats st;
    for (const auto& [k, d] : decks_) {
        if ((deck_id.empty() || d.uuid == deck_id) && d.dirty) st.dirty_items++;
    }
    for (const auto& card : list_cards(deck_id)) {
        st.total_cards++;
        if (card.dirty) st.dirty_items++;
        auto p = get_progress(card.uuid);
        if (p.dirty) st.dirty_items++;
        if (SrsScheduler::is_due(p, now_sec)) st.due_cards++;
        if (p.interval_days >= 7) st.mastered_cards++;
    }
    return st;
}

SyncDelta LocalJsonDeckRepository::collect_dirty_delta() const {
    SyncDelta delta;
    delta.from_revision = cursor_.last_pulled_revision;
    delta.to_revision = cursor_.last_pulled_revision + 1;
    for (const auto& [k, d] : decks_) if (d.dirty) delta.decks.push_back(d);
    for (const auto& [k, c] : cards_) if (c.dirty) delta.cards.push_back(c);
    for (const auto& [k, p] : progress_) if (p.dirty) delta.progress.push_back(p);
    return delta;
}

void LocalJsonDeckRepository::mark_synced(uint64_t new_revision) {
    for (auto& [k, d] : decks_) d.dirty = false;
    for (auto& [k, c] : cards_) c.dirty = false;
    for (auto& [k, p] : progress_) p.dirty = false;
    cursor_.last_pulled_revision = std::max(cursor_.last_pulled_revision, new_revision);
    cursor_.last_sync_at = now_epoch_seconds();
}

int LocalJsonDeckRepository::apply_remote_delta(const SyncDelta& delta) {
    int applied = 0;
    for (const auto& rd : delta.decks) {
        auto it = decks_.find(rd.uuid);
        if (it == decks_.end() || rd.updated_at > it->second.updated_at || rd.revision > it->second.revision) {
            StudyDeck clean = rd;
            clean.dirty = false;
            decks_[rd.uuid] = std::move(clean);
            applied++;
        }
    }
    for (const auto& rc : delta.cards) {
        auto it = cards_.find(rc.uuid);
        if (it == cards_.end() || rc.updated_at > it->second.updated_at || rc.revision > it->second.revision) {
            MemoryCard clean = rc;
            clean.dirty = false;
            cards_[rc.uuid] = std::move(clean);
            applied++;
        }
    }
    for (const auto& rp : delta.progress) {
        auto it = progress_.find(rp.card_uuid);
        if (it == progress_.end()) {
            ReviewProgress clean = rp;
            clean.dirty = false;
            progress_[rp.card_uuid] = std::move(clean);
            applied++;
        } else {
            // Merge progress safely: preserve max cumulative counts and take latest review schedule
            ReviewProgress merged = (rp.updated_at >= it->second.updated_at) ? rp : it->second;
            merged.correct_count = std::max(rp.correct_count, it->second.correct_count);
            merged.wrong_count = std::max(rp.wrong_count, it->second.wrong_count);
            merged.revision = std::max(rp.revision, it->second.revision);
            merged.dirty = false;
            progress_[rp.card_uuid] = std::move(merged);
            applied++;
        }
    }
    if (delta.to_revision > cursor_.last_pulled_revision) {
        cursor_.last_pulled_revision = delta.to_revision;
    }
    cursor_.last_sync_at = now_epoch_seconds();
    return applied;
}

bool LocalJsonDeckRepository::save() const {
    std::error_code ec;
    std::filesystem::create_directories(userdata_dir_, ec);
    return export_backup_json(userdata_dir_ / "memory_store.json");
}

bool LocalJsonDeckRepository::load() {
    auto path = userdata_dir_ / "memory_store.json";
    if (!std::filesystem::exists(path)) {
        ensure_default_decks();
        return false;
    }
    bool ok = import_backup_json(path);
    ensure_default_decks();
    return ok;
}

bool LocalJsonDeckRepository::export_backup_json(const std::filesystem::path& file) const {
    json root;
    root["schema_version"] = 1;
    root["cursor"] = json{
        {"last_pulled_revision", cursor_.last_pulled_revision},
        {"last_sync_at", cursor_.last_sync_at},
        {"server_etag", cursor_.server_etag}
    };
    root["decks"] = json::array();
    for (const auto& d : list_decks()) root["decks"].push_back(deck_to_json(d));
    root["cards"] = json::array();
    // Always persist every ruleset's cards losslessly even when filtered by an active ruleset view.
    std::vector<MemoryCard> all_cards;
    all_cards.reserve(cards_.size());
    for (const auto& [k, c] : cards_) all_cards.push_back(c);
    std::sort(all_cards.begin(), all_cards.end(), [](const MemoryCard& a, const MemoryCard& b) {
        return a.uuid < b.uuid;
    });
    for (const auto& c : all_cards) root["cards"].push_back(card_to_json(c));
    root["progress"] = json::array();
    for (const auto& [k, p] : progress_) root["progress"].push_back(progress_to_json(p));

    std::ofstream ofs(file, std::ios::binary | std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs << root.dump(2);
    return ofs.good();
}

bool LocalJsonDeckRepository::import_backup_json(const std::filesystem::path& file) {
    std::ifstream ifs(file, std::ios::binary);
    if (!ifs.is_open()) return false;
    json root;
    try {
        ifs >> root;
    } catch (...) {
        return false;
    }

    if (root.contains("cursor")) {
        cursor_.last_pulled_revision = root["cursor"].value("last_pulled_revision", uint64_t{0});
        cursor_.last_sync_at = root["cursor"].value("last_sync_at", int64_t{0});
        cursor_.server_etag = root["cursor"].value("server_etag", "");
    }
    if (root.contains("decks") && root["decks"].is_array()) {
        for (const auto& j : root["decks"]) {
            auto d = deck_from_json(j);
            if (!d.uuid.empty()) decks_[d.uuid] = std::move(d);
        }
    }
    if (root.contains("cards") && root["cards"].is_array()) {
        for (const auto& j : root["cards"]) {
            auto c = card_from_json(j);
            if (!c.uuid.empty()) cards_[c.uuid] = std::move(c);
        }
    }
    if (root.contains("progress") && root["progress"].is_array()) {
        for (const auto& j : root["progress"]) {
            auto p = progress_from_json(j);
            if (!p.card_uuid.empty()) progress_[p.card_uuid] = std::move(p);
        }
    }
    return true;
}

} // namespace mt
