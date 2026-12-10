#pragma once

#include "core/tile.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace mt {

enum class CardKind : uint8_t {
    StaticPatternFlashcard = 0, // Fixed pattern/formula flashcard from KB
    MistakeScenarioCard = 1     // Bookmarked live practice scenario
};

enum class CardSourceLayer : uint8_t {
    PersonalKb = 0, // [雀理手札]
    BuiltinKb = 1,  // [通用进阶 · 牌理与实战]
    UserMistake = 2 // [我的实战错题本]
};

enum class ReviewGrade : uint8_t {
    Again = 1, // 忘记
    Hard = 3,  // 模糊
    Good = 4,  // 记住
    Easy = 5   // 熟练
};

struct MemoryCard {
    std::string uuid;
    std::string deck_id;
    CardKind kind = CardKind::StaticPatternFlashcard;
    CardSourceLayer source_layer = CardSourceLayer::PersonalKb;
    std::string source_doc;    // e.g. "00 听牌牌型.md"
    std::string ruleset_scope = "common"; // "common" or ruleset ID ("sichuan", "general", ...)
    std::string title;         // Short card title
    std::string hand_code;     // Optional hand string for vector tile rendering (e.g. "2223345m")
    Suit void_suit = Suit::None;
    std::string question;      // Prompt shown on front of flashcard
    std::string answer_tiles;  // Optional answer tiles to render on back (e.g. "1346m")
    std::string answer_text;   // Full explanation shown on back
    std::vector<std::string> tags;

    uint64_t revision = 1;
    int64_t updated_at = 0; // Unix epoch seconds
    bool dirty = false;     // Pending push to remote sync server
};

struct StudyDeck {
    std::string uuid;
    std::string name;
    std::string description;
    CardSourceLayer source_layer = CardSourceLayer::PersonalKb;
    uint64_t revision = 1;
    int64_t updated_at = 0;
    bool dirty = false;
};

struct ReviewProgress {
    std::string card_uuid;
    int repetitions = 0;
    int interval_days = 0;
    double ease_factor = 2.5;
    int64_t next_review_at = 0;   // Unix epoch seconds (0 = due immediately)
    int64_t last_reviewed_at = 0;
    int correct_count = 0;
    int wrong_count = 0;

    uint64_t revision = 1;
    int64_t updated_at = 0;
    bool dirty = false;
};

struct SyncCursor {
    uint64_t last_pulled_revision = 0;
    int64_t last_sync_at = 0;
    std::string server_etag;
};

struct SyncDelta {
    uint64_t from_revision = 0;
    uint64_t to_revision = 0;
    std::vector<StudyDeck> decks;
    std::vector<MemoryCard> cards;
    std::vector<ReviewProgress> progress;
};

struct SyncResult {
    bool ok = false;
    bool offline_mode = true;
    int pushed_items = 0;
    int pulled_items = 0;
    uint64_t new_revision = 0;
    std::string message;
};

struct DeckStats {
    int total_cards = 0;
    int due_cards = 0;
    int mastered_cards = 0; // interval_days >= 7
    int dirty_items = 0;
};

int64_t now_epoch_seconds();

} // namespace mt
