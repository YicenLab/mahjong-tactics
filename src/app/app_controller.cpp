#include "app/app_controller.hpp"

#include <algorithm>
#include <random>
#include <unordered_set>

namespace mt {

AppController::AppController(std::filesystem::path app_root_dir)
    : AppController(std::move(app_root_dir), std::filesystem::path{}, std::random_device{}()) {}

AppController::AppController(std::filesystem::path app_root_dir, uint32_t drill_seed)
    : AppController(std::move(app_root_dir), std::filesystem::path{}, drill_seed) {}

AppController::AppController(std::filesystem::path app_root_dir, std::filesystem::path userdata_root_dir, uint32_t drill_seed)
    : app_root_(std::move(app_root_dir)), userdata_root_(std::move(userdata_root_dir)), generator_(drill_seed) {
    config_ = AppConfig::make_default(app_root_);
    config_path_ = userdata_dir() / "config.json";
}

std::filesystem::path AppController::userdata_dir() const {
    if (!userdata_root_.empty()) return userdata_root_;
    return resolve_path(AppConfig::utf8_to_path(config_.userdata_dir));
}

std::filesystem::path AppController::resolve_path(const std::filesystem::path& p) const {
    if (p.empty()) return app_root_;
    if (!p.is_relative()) return p;
    if (!userdata_root_.empty()) {
        auto it = p.begin();
        if (it != p.end() && *it == "userdata") {
            std::filesystem::path out = userdata_root_;
            for (++it; it != p.end(); ++it) {
                out /= *it;
            }
            return out;
        }
    }
    return app_root_ / p;
}

void AppController::initialize() {
    config_.load_from_file(config_path_);

    const auto ud = userdata_dir();
    config_path_ = ud / "config.json";

    active_ruleset_ = RulesetRegistry::instance().get(config_.ruleset_id);
    if (!active_ruleset_) {
        active_ruleset_ = RulesetRegistry::instance().get("sichuan");
        config_.ruleset_id = active_ruleset_->id();
    }

    deck_repo_ = std::make_unique<LocalJsonDeckRepository>(ud);
    deck_repo_->load();
    puzzle_repo_ = std::make_unique<PuzzleRepository>(app_root_, ud);
    reload_puzzle_bank();
    puzzle_repo_->load_progress();
    sync_client_ = std::make_unique<HttpSyncClientStub>(config_.sync);

    reload_knowledge_base();
    seed_flashcards_if_missing();
    deck_repo_->save();
}

void AppController::save_config() const {
    config_.save_to_file(config_path_);
    if (sync_client_) sync_client_->update_config(config_.sync);
}

void AppController::persist_state() const {
    save_config();
    if (deck_repo_) deck_repo_->save();
    if (puzzle_repo_) puzzle_repo_->save_progress();
}

void AppController::reload_knowledge_base() {
    KbConfig resolved = config_.knowledge;
    if (!resolved.personal_live_dir.empty()) {
        resolved.personal_live_dir = resolve_path(resolved.personal_live_dir);
    }
    resolved.personal_builtin_dir = resolve_path(resolved.personal_builtin_dir);
    resolved.general_builtin_dir = resolve_path(resolved.general_builtin_dir);

    const std::string active_id = active_ruleset_ ? active_ruleset_->id() : "sichuan";
    kb_.reload(resolved, active_id);
    if (deck_repo_) {
        deck_repo_->set_active_ruleset(active_id);
        seed_flashcards_if_missing();
        deck_repo_->save();
    }
    if (puzzle_repo_) {
        puzzle_repo_->set_active_ruleset(active_id);
    }
    const auto& d = kb_.diagnostics();
    ++kb_generation_;
    last_toast_ = std::string("知识库已加载：雀理手札(") + (d.personal_live_active ? "本机实时" : "内置快照") +
                  " " + std::to_string(d.personal_entry_count) + "条) + 通用进阶(" +
                  std::to_string(d.general_entry_count) + "条)";
}

void AppController::reload_puzzle_bank() {
    if (!puzzle_repo_) return;
    std::filesystem::path custom_dir;
    if (config_.puzzles.enable_custom_dir && !config_.puzzles.custom_dir.empty()) {
        custom_dir = resolve_path(config_.puzzles.custom_dir);
    }
    puzzle_repo_->set_custom_bank_dir(std::move(custom_dir));
    puzzle_repo_->load_bank();

    const std::string active_id = active_ruleset_ ? active_ruleset_->id() : "sichuan";
    puzzle_repo_->set_active_ruleset(active_id);
    ++kb_generation_;

    if (is_curated_puzzle_active() && !puzzle_repo_->get_puzzle(current_scenario_.curated_puzzle_id).has_value()) {
        current_scenario_ = TableScenario{};
        reset_round_interaction_state();
        if (scene_ == AppScene::MatchTable) scene_ = AppScene::PuzzleBank;
    }
}

void AppController::seed_flashcards_if_missing() {
    if (!deck_repo_) return;
    deck_repo_->ensure_default_decks();

    // Sync personal deck display titles with single-file personal notes when applicable,
    // falling back to generic labels for multi-file snapshots.
    auto strip_doc_title = [](std::string_view filename) -> std::string {
        if (filename.ends_with(".md")) filename.remove_suffix(3);
        size_t i = 0;
        while (i < filename.size() && filename[i] >= '0' && filename[i] <= '9') ++i;
        if (i > 0) {
            if (i < filename.size() && filename[i] >= 'a' && filename[i] <= 'z') ++i;
            if (i < filename.size() && (filename[i] == '_' || filename[i] == ' ')) {
                filename.remove_prefix(i + 1);
            }
        }
        while (!filename.empty() && filename.front() == ' ') filename.remove_prefix(1);
        while (!filename.empty() && filename.back() == ' ') filename.remove_suffix(1);
        return std::string(filename);
    };

    std::unordered_set<std::string> tenpai_files;
    std::unordered_set<std::string> koujue_files;
    for (const auto& e : kb_.all_entries()) {
        if (e.layer == KbLayer::GeneralBuiltin || e.source_file.empty()) continue;
        const std::string resolved_deck = !e.deck_override.empty()
            ? e.deck_override
            : ((e.source_file.find("听牌") != std::string::npos ||
                e.source_file.find("必须记") != std::string::npos)
                   ? "deck_personal_tenpai"
                   : "deck_personal_koujue");
        if (resolved_deck == "deck_personal_tenpai") tenpai_files.insert(e.source_file);
        else if (resolved_deck == "deck_personal_koujue") koujue_files.insert(e.source_file);
    }

    const bool same_single_master =
        tenpai_files.size() == 1 && koujue_files.size() == 1 && *tenpai_files.begin() == *koujue_files.begin();
    auto sync_personal_deck_label = [&](const std::string& deck_id,
                                        const std::unordered_set<std::string>& files,
                                        const char* fallback_name,
                                        const char* fallback_desc,
                                        const char* shared_suffix) {
        std::string desired_name = fallback_name;
        std::string desired_desc = fallback_desc;
        if (files.size() == 1) {
            const std::string doc_name = strip_doc_title(*files.begin());
            if (!doc_name.empty()) {
                desired_name = same_single_master ? (doc_name + shared_suffix) : doc_name;
                desired_desc = "源自《" + doc_name + "》个人手札讲义与闪卡";
            }
        }
        for (auto deck : deck_repo_->list_decks()) {
            if (deck.uuid != deck_id) continue;
            if (deck.name != desired_name || deck.description != desired_desc) {
                deck.name = desired_name;
                deck.description = desired_desc;
                deck_repo_->upsert_deck(deck);
            }
            break;
        }
    };
    sync_personal_deck_label("deck_personal_tenpai", tenpai_files,
                             "雀理手札 · 牌效与牌型", "个人手札：拆搭、必记牌型、多面听与进阶选叫", " · 牌效与牌型");
    sync_personal_deck_label("deck_personal_koujue", koujue_files,
                             "雀理手札 · 博弈与算牌", "个人手札：阶段攻防、盯防控牌、算牌与期望策略", " · 博弈与算牌");

    auto seeds = kb_.extract_seed_flashcards();
    std::unordered_set<std::string> active_personal_uuids;
    std::unordered_set<std::string> active_builtin_uuids;
    std::unordered_set<std::string> active_builtin_docs;
    for (const auto& card : seeds) {
        if (card.source_layer == CardSourceLayer::PersonalKb) {
            active_personal_uuids.insert(card.uuid);
        } else if (card.source_layer == CardSourceLayer::BuiltinKb) {
            active_builtin_uuids.insert(card.uuid);
            if (!card.source_doc.empty()) active_builtin_docs.insert(card.source_doc);
        }
    }

    const auto existing_snapshot = deck_repo_->list_cards("");
    auto seed_entry_prefix = [](const std::string& uuid) -> std::string {
        if (uuid.rfind("seed_b_", 0) != 0) return {};
        const size_t last_us = uuid.rfind('_');
        if (last_us == std::string::npos || last_us <= 7) return {};
        return uuid.substr(0, last_us + 1);
    };

    for (const auto& card : seeds) {
        auto existing = deck_repo_->get_card(card.uuid);
        if (!existing.has_value()) {
            // Losslessly migrate legacy global-seq builtin seed cards (seed_b_<id>_<old_seq>)
            // to stable per-entry UUIDs (seed_b_<id>_<local_idx>) while preserving SRS progress.
            if (card.source_layer == CardSourceLayer::BuiltinKb) {
                const std::string prefix = seed_entry_prefix(card.uuid);
                if (!prefix.empty()) {
                    for (const auto& old_card : existing_snapshot) {
                        if (old_card.source_layer != CardSourceLayer::BuiltinKb) continue;
                        if (old_card.uuid == card.uuid || active_builtin_uuids.count(old_card.uuid) > 0) continue;
                        if (old_card.deck_id != card.deck_id) continue;
                        if (old_card.uuid.rfind(prefix, 0) != 0) continue;
                        if (old_card.question != card.question) continue;
                        auto migrated_prog = deck_repo_->get_progress(old_card.uuid);
                        deck_repo_->upsert_card(card);
                        if (migrated_prog.repetitions > 0 || migrated_prog.correct_count > 0 || migrated_prog.wrong_count > 0) {
                            migrated_prog.card_uuid = card.uuid;
                            deck_repo_->save_progress(migrated_prog);
                        }
                        deck_repo_->remove_card(old_card.uuid);
                        existing = deck_repo_->get_card(card.uuid);
                        break;
                    }
                }
            }
            if (!existing.has_value()) {
                deck_repo_->upsert_card(card);
            }
        } else {
            const bool content_changed =
                existing->deck_id != card.deck_id ||
                existing->title != card.title ||
                existing->hand_code != card.hand_code ||
                existing->question != card.question ||
                existing->answer_tiles != card.answer_tiles ||
                existing->answer_text != card.answer_text ||
                existing->source_doc != card.source_doc ||
                existing->tags != card.tags ||
                (!card.ruleset_scope.empty() && existing->ruleset_scope != card.ruleset_scope);
            if (content_changed) {
                existing->deck_id = card.deck_id;
                existing->title = card.title;
                existing->hand_code = card.hand_code;
                existing->question = card.question;
                existing->answer_tiles = card.answer_tiles;
                existing->answer_text = card.answer_text;
                existing->source_doc = card.source_doc;
                existing->tags = card.tags;
                if (!card.ruleset_scope.empty()) existing->ruleset_scope = card.ruleset_scope;
                existing->updated_at = card.updated_at;
                deck_repo_->upsert_card(*existing);
            }
        }
    }

    // Prune unreviewed stale seed cards that no longer exist in loaded docs,
    // while strictly preserving any card the user has already reviewed (repetitions > 0).
    const auto all_cards = deck_repo_->list_cards("");
    for (const auto& card : all_cards) {
        if (kb_.diagnostics().personal_entry_count > 0 && card.source_layer == CardSourceLayer::PersonalKb) {
            const bool is_personal_seed =
                card.uuid.rfind("seed_p_", 0) == 0 ||
                card.uuid.rfind("seed_pt_", 0) == 0 ||
                card.uuid.rfind("seed_pq_", 0) == 0;
            if (!is_personal_seed || active_personal_uuids.count(card.uuid) > 0) continue;
            if (deck_repo_->get_progress(card.uuid).repetitions == 0) {
                deck_repo_->remove_card(card.uuid);
            }
        } else if (kb_.diagnostics().general_entry_count > 0 && card.source_layer == CardSourceLayer::BuiltinKb) {
            const bool is_builtin_seed =
                card.uuid.rfind("seed_b_", 0) == 0 ||
                card.uuid.rfind("seed_bt_", 0) == 0 ||
                card.uuid.rfind("seed_bs_", 0) == 0;
            if (!is_builtin_seed || active_builtin_uuids.count(card.uuid) > 0) continue;
            if (!card.source_doc.empty() && active_builtin_docs.count(card.source_doc) == 0) continue;
            if (deck_repo_->get_progress(card.uuid).repetitions == 0) {
                deck_repo_->remove_card(card.uuid);
            }
        }
    }
}

void AppController::switch_ruleset(const std::string& ruleset_id) {
    auto r = RulesetRegistry::instance().get(ruleset_id);
    if (!r) return;
    active_ruleset_ = std::move(r);
    config_.ruleset_id = active_ruleset_->id();
    reload_knowledge_base();
    save_config();

    if (is_curated_puzzle_active() && puzzle_repo_) {
        const std::string pid = current_scenario_.curated_puzzle_id;
        if (puzzle_repo_->visible_index_of(pid) <= 0) {
            current_scenario_ = TableScenario{};
            reset_round_interaction_state();
            if (scene_ == AppScene::MatchTable) scene_ = AppScene::PuzzleBank;
            last_toast_ += " · 当前3门题仅在通用规则开放，已返回关卡列表";
        } else {
            start_puzzle_level(pid, puzzle_failed_only_queue_);
        }
    }
}

void AppController::set_scene(AppScene s) {
    scene_ = s;
    if (s == AppScene::TableAudit) {
        run_table_audit();
    }
}

void AppController::reset_round_interaction_state() {
    ai_coach_.reset();
    ++round_generation_;
    has_revealed_ = false;
    hovered_candidate_tile = kInvalidTile;
    selected_candidate_tile = kInvalidTile;
    selected_hand_tile = kInvalidTile;
    tenpai_selected_waits.clear();
    swap_selected_indices.clear();
    current_bookmarked = false;
}

void AppController::start_drill(DrillMode mode, PhaseFilter phase_filter, bool force_threat) {
    active_drill_mode_ = mode;
    active_phase_filter_ = phase_filter;
    force_defense_threat_ = force_threat;
    puzzle_failed_only_queue_ = false;
    current_scenario_.curated_puzzle_id.clear();
    scene_ = AppScene::MatchTable;
    next_puzzle();
}

void AppController::next_puzzle() {
    if (!active_ruleset_) return;
    if (is_curated_puzzle_active() && puzzle_repo_) {
        auto next = puzzle_repo_->next_puzzle(current_scenario_.curated_puzzle_id, puzzle_failed_only_queue_);
        if (next.has_value()) {
            start_puzzle_level(next->id, puzzle_failed_only_queue_);
        } else {
            last_toast_ = puzzle_failed_only_queue_ ? "当前错题已全部攻克！" : "恭喜！已完成当前规则全部题库关卡";
            scene_ = AppScene::PuzzleBank;
        }
        return;
    }

    reset_round_interaction_state();
    GenerateOptions opts;
    opts.mode = active_drill_mode_;
    opts.phase_filter = active_phase_filter_;
    opts.force_defense_threat = force_defense_threat_;
    current_scenario_ = generator_.generate(*active_ruleset_, opts);
}

void AppController::prev_puzzle_level() {
    if (!active_ruleset_ || !puzzle_repo_ || !is_curated_puzzle_active()) return;
    auto prev = puzzle_repo_->prev_puzzle(current_scenario_.curated_puzzle_id, puzzle_failed_only_queue_);
    if (prev.has_value()) {
        start_puzzle_level(prev->id, puzzle_failed_only_queue_);
    } else {
        last_toast_ = "已是当前列表第一关";
    }
}

void AppController::start_puzzle_level(const std::string& puzzle_id, bool failed_only_queue) {
    if (!active_ruleset_ || !puzzle_repo_) return;

    std::optional<CuratedPuzzle> target;
    if (!puzzle_id.empty()) target = puzzle_repo_->get_puzzle(puzzle_id);
    if (!target.has_value()) target = puzzle_repo_->first_recommended_puzzle(failed_only_queue);
    if (!target.has_value()) {
        last_toast_ = "题库暂无可用关卡，请检查题库目录或 data/puzzles/chaidada_puzzles.json";
        return;
    }

    auto hand = parse_hand(target->hand_code);
    if (!hand.has_value()) {
        last_toast_ = "题目手牌格式无效：" + target->id;
        return;
    }

    const std::string ruleset_id = active_ruleset_->id();
    const int vis_idx = puzzle_repo_->visible_index_of(target->id);
    const int vis_tot = std::max(1, puzzle_repo_->visible_total());

    TableScenario sc;
    sc.id = target->id;
    sc.ruleset_id = ruleset_id;
    sc.mode = DrillMode::KoujueChaidada;
    sc.pure_hand_mode = true;
    sc.curated_puzzle_id = target->id;
    sc.curated_category = target->category;
    sc.curated_topic_tag = target->topic_tag;
    sc.curated_explanation = target->explanation;
    sc.focus_hint_tiles = target->focus_options;
    sc.title = "题库第 " + std::to_string(vis_idx > 0 ? vis_idx : target->source_id) +
               " / " + std::to_string(vis_tot) + " 关 · " + target->category;
    sc.prompt_hint = target->topic_tag + " · 请从 14 张手牌中选择最优弃牌";
    sc.turn = 1;
    sc.phase = RoundPhase::Opening;
    sc.self_void_suit = (ruleset_id == "sichuan") ? target->void_suit : Suit::None;
    sc.self_hand = *hand;
    sc.self_hand.drawn_tile = kInvalidTile;
    sc.rebuild_visible_pool(active_ruleset_->tile_space());

    reset_round_interaction_state();
    current_scenario_ = std::move(sc);
    active_drill_mode_ = DrillMode::KoujueChaidada;
    puzzle_failed_only_queue_ = failed_only_queue;
    scene_ = AppScene::MatchTable;
}

void AppController::load_custom_scenario(TableScenario scenario, bool auto_reveal) {
    if (!active_ruleset_) return;
    reset_round_interaction_state();
    puzzle_failed_only_queue_ = false;
    scenario.curated_puzzle_id.clear();
    scenario.ruleset_id = active_ruleset_->id();
    scenario.mode = DrillMode::CustomReview;
    scenario.rebuild_visible_pool(active_ruleset_->tile_space());
    analyze_opponents(scenario);

    current_scenario_ = std::move(scenario);
    active_drill_mode_ = DrillMode::CustomReview;
    scene_ = AppScene::MatchTable;

    if (auto_reveal) {
        auto analysis = active_ruleset_->analyze_discards(current_scenario_);
        if (is_valid_tile(analysis.best_combined_tile)) {
            submit_discard(analysis.best_combined_tile);
        }
    }
}

void AppController::record_stat(DrillMode mode, VerdictGrade grade) {
    stats_.total_answered++;
    bool ok = (grade == VerdictGrade::Optimal || grade == VerdictGrade::Acceptable);
    if (ok) stats_.optimal_or_good++;
    auto& entry = stats_.per_mode_hits[static_cast<int>(mode)];
    entry.second++;
    if (ok) entry.first++;
}

void AppController::submit_discard(TileId tile) {
    if (!active_ruleset_ || !is_valid_tile(tile)) return;
    if (current_scenario_.self_hand.counts[tile] == 0) return;
    ai_coach_.reset();
    current_review_ = OfflineCoach::review_discard(
        current_scenario_, tile, *active_ruleset_, kb_, config_.knowledge.mount_mode);
    has_revealed_ = true;
    selected_hand_tile = tile;
    record_stat(current_scenario_.mode, current_review_.grade);
    if (!current_scenario_.curated_puzzle_id.empty() && puzzle_repo_) {
        puzzle_repo_->record_attempt(
            current_scenario_.curated_puzzle_id, tile, static_cast<int>(current_review_.grade));
        puzzle_repo_->save_progress();
    }
}

void AppController::submit_tenpai_waits(const std::vector<TileId>& waits) {
    if (!active_ruleset_) return;
    ai_coach_.reset();
    current_review_ = OfflineCoach::review_tenpai(
        current_scenario_, waits, *active_ruleset_, kb_, config_.knowledge.mount_mode);
    has_revealed_ = true;
    record_stat(DrillMode::TenpaiSpeed, current_review_.grade);
}

void AppController::submit_dingque(Suit void_suit) {
    if (!active_ruleset_) return;
    ai_coach_.reset();
    current_review_ = OfflineCoach::review_dingque(
        current_scenario_, void_suit, *active_ruleset_, kb_, config_.knowledge.mount_mode);
    has_revealed_ = true;
    record_stat(DrillMode::Dingque, current_review_.grade);
}

void AppController::submit_swap_three(const std::vector<TileId>& tiles) {
    if (!active_ruleset_) return;
    ai_coach_.reset();
    current_review_ = OfflineCoach::review_swap_three(
        current_scenario_, tiles, *active_ruleset_, kb_, config_.knowledge.mount_mode);
    has_revealed_ = true;
    record_stat(DrillMode::SwapThree, current_review_.grade);
}

void AppController::submit_meld_decision(MeldAction action) {
    if (!active_ruleset_) return;
    ai_coach_.reset();
    current_review_ = OfflineCoach::review_meld_decision(
        current_scenario_, action, *active_ruleset_, kb_, config_.knowledge.mount_mode);
    has_revealed_ = true;
    record_stat(DrillMode::PengGangDecision, current_review_.grade);
}

bool AppController::bookmark_current_to_mistakes() {
    if (!deck_repo_ || !has_revealed_) return false;
    MemoryCard card;
    card.uuid = "mistake_" + current_scenario_.id + "_" + std::to_string(now_epoch_seconds());
    card.deck_id = "deck_user_mistakes";
    card.kind = CardKind::MistakeScenarioCard;
    card.source_layer = CardSourceLayer::UserMistake;
    card.source_doc = current_scenario_.pure_hand_mode
                          ? (current_scenario_.curated_category.empty() ? "题库闯关" : current_scenario_.curated_category)
                          : drill_mode_to_zh(current_scenario_.mode);
    card.ruleset_scope = !current_scenario_.ruleset_id.empty()
                             ? current_scenario_.ruleset_id
                             : (active_ruleset_ ? active_ruleset_->id() : "sichuan");
    card.title = current_scenario_.title;
    card.hand_code = current_scenario_.self_hand.to_string_code();
    card.void_suit = current_scenario_.self_void_suit;
    if (current_scenario_.pure_hand_mode) {
        card.question = "题库闯关 · " + current_scenario_.curated_category + "（" +
                        current_scenario_.curated_topic_tag + "）：请从14张手牌中选择最优弃牌。";
    } else {
        card.question = "第 " + std::to_string(current_scenario_.turn) + " 巡（" +
                        phase_to_zh(current_scenario_.phase) + "，定缺" +
                        suit_to_zh(current_scenario_.self_void_suit) + "）：" + current_scenario_.prompt_hint;
    }

    if (current_scenario_.mode == DrillMode::TenpaiSpeed) {
        card.answer_tiles = tiles_to_compact_code(current_review_.expected_waits);
    } else if (current_scenario_.mode == DrillMode::SwapThree) {
        std::vector<TileId> rec(current_review_.swap_three_report.recommended_tiles.begin(),
                                current_review_.swap_three_report.recommended_tiles.end());
        card.answer_tiles = tiles_to_compact_code(rec);
    } else if (current_scenario_.mode == DrillMode::PengGangDecision) {
        if (is_valid_tile(current_scenario_.meld_opportunity.target_tile)) {
            card.answer_tiles = tile_to_code(current_scenario_.meld_opportunity.target_tile);
        }
    } else if (is_valid_tile(current_review_.analysis.best_combined_tile)) {
        card.answer_tiles = tile_to_code(current_review_.analysis.best_combined_tile);
    }

    card.answer_text = current_review_.verdict_title + "\n" + current_review_.headline_summary;
    if (!current_scenario_.curated_explanation.empty()) {
        card.answer_text += "\n题解：" + current_scenario_.curated_explanation;
    }
    if (!current_review_.defense_summary.empty()) {
        card.answer_text += "\n" + current_review_.defense_summary;
    }
    for (const auto& t : current_review_.matched_tags) card.tags.push_back(t.tag_id);
    card.updated_at = now_epoch_seconds();
    card.dirty = true;

    deck_repo_->upsert_card(card);
    deck_repo_->save();
    current_bookmarked = true;
    last_toast_ = "已收藏到「我的实战错题本」，纳入 SRS 间隔重复复习";
    return true;
}

void AppController::grade_memory_card(const std::string& card_uuid, ReviewGrade grade) {
    if (!deck_repo_) return;
    auto prev = deck_repo_->get_progress(card_uuid);
    auto next = SrsScheduler::apply_review(prev, grade);
    deck_repo_->save_progress(next);
    deck_repo_->save();
}

SyncResult AppController::trigger_sync_now() {
    if (!deck_repo_ || !sync_client_) return {};
    sync_client_->update_config(config_.sync);
    auto res = sync_client_->sync_now(*deck_repo_);
    deck_repo_->save();
    last_toast_ = res.message;
    return res;
}

void AppController::request_ai_explanation() {
    if (!has_revealed_) return;
    ai_coach_.request_explanation(config_.ai, current_scenario_, current_review_);
}

void AppController::send_ai_followup(const std::string& question) {
    ai_coach_.send_followup(config_.ai, question);
}

void AppController::cancel_ai() {
    ai_coach_.cancel();
}

void AppController::run_table_audit() {
    if (!active_ruleset_) return;
    audit_rows_ = kb_.verify_all_tables(*active_ruleset_);
}

void AppController::check_for_updates(bool silent) {
    updater_.check_for_updates(config_.update, app_root_, silent);
}

void AppController::start_auto_update_check_if_enabled() {
    if (!config_.update.auto_check_on_startup) return;
    updater_.check_for_updates(config_.update, app_root_, true);
}

void AppController::start_update_download_and_apply() {
    save_config();
    if (deck_repo_) deck_repo_->save();
    if (puzzle_repo_) puzzle_repo_->save_progress();
    auto ud = resolve_path(AppConfig::utf8_to_path(config_.userdata_dir));
    updater_.start_download_and_apply(app_root_, ud);
}

void AppController::cancel_update() {
    updater_.cancel();
}

} // namespace mt
