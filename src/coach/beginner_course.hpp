#pragma once

#include "core/tile.hpp"
#include "sync/memory_models.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace mt {

class KnowledgeBase;

enum class BeginnerBlockKind { Paragraph, Subheading, Bullet, NumberedItem, Table };

struct BeginnerTextSpan {
    std::string text;
    bool strong = false;
    bool code = false;
};

struct BeginnerTileSample {
    std::string label;
    std::vector<TileId> tiles;
};

struct BeginnerBlock {
    BeginnerBlockKind kind;
    std::string text;
    std::vector<std::vector<std::string>> rows; // A table's first row contains its headers.
    std::vector<BeginnerTextSpan> spans;
    std::vector<BeginnerTileSample> tile_samples;
    std::vector<std::vector<std::vector<BeginnerTileSample>>> table_cell_samples;
    bool nested = false;
};

struct BeginnerTopic {
    std::string heading;
    std::vector<BeginnerBlock> blocks;
};

struct BeginnerLesson {
    std::string source_file;
    std::string title;
    std::vector<BeginnerTopic> topics;
    std::vector<MemoryCard> flashcards;
    std::vector<std::vector<BeginnerTileSample>> flashcard_tile_samples;
};

std::vector<TileId> parse_strict_tile_code(std::string_view code);
std::vector<BeginnerTileSample> extract_tile_samples(std::string_view markdown, bool allow_single_tile = false);
bool deck_has_study_guide(std::string_view deck_id);
std::vector<BeginnerLesson> build_deck_lessons(const KnowledgeBase& kb, std::string_view deck_id);
std::vector<BeginnerLesson> build_beginner_lessons(const KnowledgeBase& kb);

class BeginnerQuiz {
public:
    void start(std::size_t total);
    void reveal();
    void answer(bool recalled);

    bool revealed() const { return revealed_; }
    bool complete() const { return total_ > 0 && answered_ == total_; }
    std::size_t total() const { return total_; }
    std::size_t answered() const { return answered_; }
    std::size_t correct() const { return correct_; }

private:
    std::size_t total_ = 0;
    std::size_t answered_ = 0;
    std::size_t correct_ = 0;
    bool revealed_ = false;
};

} // namespace mt
