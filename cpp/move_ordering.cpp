#include "move_ordering.hpp"

#include <algorithm>

namespace ruto {
namespace {

constexpr int PREFERRED_MOVE_SCORE = 1'000'000;
// スコアが高い手ほど先に探索する。良い手が先に来るほどalpha-betaが効く。
constexpr int CAPTURE_SCORE = 500'000;
constexpr int PROMOTION_SCORE = 80'000;
constexpr int KILLER_SCORE = 60'000;
constexpr int MAX_HISTORY_SCORE = 50'000;

#ifdef RUTO_ORDERING_STATS
OrderingStats stats;
#endif

int ordering_piece_value(PieceType type) {
    // 捕獲手の並べ替えでは、価値の高い駒を取る手を優先する。
    switch (type) {
        case Pawn: return 100;
        case Lance: return 300;
        case Knight: return 300;
        case Silver: return 500;
        case Gold: return 600;
        case Bishop: return 800;
        case Rook: return 1000;
        case King: return 0;
        case PromPawn: return 600;
        case PromLance: return 600;
        case PromKnight: return 600;
        case PromSilver: return 600;
        case PromBishop: return 1100;
        case PromRook: return 1300;
        default: return 0;
    }
}

PieceType ordering_promote(PieceType type) {
    // 成りの価値上昇を手のスコアに足すため、成り後の駒種を求める。
    switch (type) {
        case Pawn: return PromPawn;
        case Lance: return PromLance;
        case Knight: return PromKnight;
        case Silver: return PromSilver;
        case Bishop: return PromBishop;
        case Rook: return PromRook;
        default: return type;
    }
}

}  // namespace

#ifdef RUTO_ORDERING_STATS
void reset_ordering_stats() {
    stats = OrderingStats{};
}

const OrderingStats& ordering_stats() {
    return stats;
}

void count_killer_store() {
    ++stats.killer_stores;
}

void count_history_update() {
    ++stats.history_updates;
}
#endif

bool same_move(const Move& lhs, const Move& rhs) {
    // from/to/drop/promoteが全て同じなら同一手。
    return lhs.from == rhs.from &&
           lhs.to == rhs.to &&
           lhs.drop_type == rhs.drop_type &&
           lhs.promote == rhs.promote;
}

int history_from_index(const Move& move) {
    // 通常手はfromマス、打ちは駒種ごとの仮想fromへ割り当てる。
    if (!move.is_drop()) {
        return move.from;
    }

    switch (move.drop_type) {
        case Pawn: return 81;
        case Lance: return 82;
        case Knight: return 83;
        case Silver: return 84;
        case Gold: return 85;
        case Bishop: return 86;
        case Rook: return 87;
        default: return 88;
    }
}

MovePicker::MovePicker(const Position& position, const MoveList& moves,
                       const Move* preferred_move, const Move* killer1,
                       const Move* killer2,
                       const HistoryTable* history,
                       const Move* excluded_move)
    : moves_(&moves) {
    initialize(position, moves, preferred_move, killer1, killer2, history, excluded_move);
}

MovePicker::MovePicker(Position& position, const Move* preferred_move,
                       const Move* killer1, const Move* killer2,
                       const HistoryTable* history,
                       bool enforce_pawn_drop_mate,
                       const Move* excluded_move)
    : moves_(&generated_moves_),
#ifdef RUTO_ENABLE_SPLIT_MOVEGEN
      generated_moves_(position.generate_tactical_pseudo_legal_moves()),
#else
      generated_moves_(position.generate_pseudo_legal_moves()),
#endif
      legal_position_(&position),
      legal_safety_(position.king_safety(position.side_to_move())),
      legal_filter_(true),
      enforce_pawn_drop_mate_(enforce_pawn_drop_mate) {
#ifdef RUTO_ENABLE_SPLIT_MOVEGEN
    lazy_full_generation_ = true;
#endif
    initialize(position, generated_moves_, preferred_move, killer1, killer2, history, excluded_move);
}

void MovePicker::initialize(const Position& position, const MoveList& moves,
                            const Move* preferred_move, const Move* killer1,
                            const Move* killer2, const HistoryTable* history,
                            const Move* excluded_move) {
#ifdef RUTO_ORDERING_STATS
    ++stats.pickers;
#endif
    scoring_position_ = &position;
    quiet_preferred_move_ = preferred_move;
    quiet_killer1_ = killer1;
    quiet_killer2_ = killer2;
    quiet_history_ = history;
    excluded_move_ = excluded_move;
    const int count = moves.size();
    for (int i = 0; i < count; ++i) {
        is_ordered_[i] = false;
        if (excluded_move != nullptr && same_move(moves.moves[i], *excluded_move)) {
            is_ordered_[i] = true;
            continue;
        }

        // 捕獲・成り・preferredは最初の段階で採点する。quietはcutしなかった時だけ後で採点する。
        if (!is_tactical(position, moves.moves[i], preferred_move)) {
            continue;
        }

        const int score = score_move(position, moves.moves[i], preferred_move,
                                     killer1, killer2, history);
        if (score > 0) {
            tactical_moves_[tactical_count_].index = i;
            tactical_moves_[tactical_count_].score = score;
            is_ordered_[i] = true;
            ++tactical_count_;
#ifdef RUTO_ORDERING_STATS
            ++stats.ordered_moves;
#endif
        }
    }
}

bool MovePicker::next(Move& move) {
    while (stage_ != MovePickerStage::Done) {
        if (stage_ == MovePickerStage::DirectPreferred) {
            if (next_direct_preferred(move)) {
                return true;
            }
            stage_ = MovePickerStage::Tactical;
        }

        if (stage_ == MovePickerStage::Tactical) {
            if (next_scored(move, tactical_moves_, tactical_current_, tactical_count_)) {
                return true;
            }
            stage_ = MovePickerStage::DirectKiller;
        }

        if (stage_ == MovePickerStage::DirectKiller) {
            if (next_direct_killer(move)) {
                return true;
            }
            stage_ = MovePickerStage::QuietScored;
        }

        if (stage_ == MovePickerStage::QuietScored) {
            initialize_quiet_scored();
            if (next_scored(move, quiet_ordered_moves_,
                            quiet_ordered_current_, quiet_ordered_count_)) {
                return true;
            }
            stage_ = MovePickerStage::QuietUnscored;
        }

        while (stage_ == MovePickerStage::QuietUnscored && quiet_scan_ < moves_->size()) {
            // スコアが付かなかった手は元の生成順で返す。
            const int index = quiet_scan_;
            ++quiet_scan_;
            if (!is_ordered_[index]) {
                move = moves_->moves[index];
                if (!is_legal(move)) {
                    continue;
                }
#ifdef RUTO_ORDERING_STATS
                ++stats.quiet_next;
#endif
                return true;
            }
#ifdef RUTO_ORDERING_STATS
            ++stats.quiet_skip_ordered;
#endif
        }

        stage_ = MovePickerStage::Done;
    }

    return false;
}

bool MovePicker::next_direct_preferred(Move& move) {
#ifndef RUTO_ENABLE_SPLIT_MOVEGEN
    (void)move;
    return false;
#else
    if (quiet_preferred_move_ == nullptr || direct_preferred_used_) {
        return false;
    }
    if (excluded_move_ != nullptr && same_move(*quiet_preferred_move_, *excluded_move_)) {
        return false;
    }
    if (current_moves_include(*quiet_preferred_move_)) {
        return false;
    }
    if (!is_direct_killer_candidate(*quiet_preferred_move_)) {
        return false;
    }
    if (!is_legal(*quiet_preferred_move_)) {
        return false;
    }
    const int score = score_move(*scoring_position_, *quiet_preferred_move_,
                                 quiet_preferred_move_, quiet_killer1_,
                                 quiet_killer2_, quiet_history_);
    if (score <= 0) {
        return false;
    }
    direct_preferred_used_ = true;
    move = *quiet_preferred_move_;
#ifdef RUTO_ORDERING_STATS
    ++stats.ordered_moves;
    ++stats.ordered_next;
#endif
    return true;
#endif
}

bool MovePicker::next_direct_killer(Move& move) {
#ifndef RUTO_ENABLE_SPLIT_MOVEGEN
    (void)move;
    return false;
#else
    const Move* killers[] = {quiet_killer1_, quiet_killer2_};
    int best = -1;
    int best_score = 0;
    for (int i = 0; i < 2; ++i) {
        const Move* killer = killers[i];
        if (killer == nullptr) {
            continue;
        }
        if (direct_killer_used_[i]) {
            continue;
        }
        if (excluded_move_ != nullptr && same_move(*killer, *excluded_move_)) {
            continue;
        }
        if (i == 1 && quiet_killer1_ != nullptr &&
            same_move(*killer, *quiet_killer1_)) {
            continue;
        }
        if (!is_direct_killer_candidate(*killer)) {
            continue;
        }
        if (!is_legal(*killer)) {
            continue;
        }
        const int score = score_move(*scoring_position_, *killer, quiet_preferred_move_,
                                     quiet_killer1_, quiet_killer2_, quiet_history_);
        if (score > best_score) {
            best = i;
            best_score = score;
        }
    }

    if (best >= 0) {
        direct_killer_used_[best] = true;
        move = *killers[best];
#ifdef RUTO_ORDERING_STATS
        ++stats.ordered_moves;
        ++stats.ordered_next;
#endif
        return true;
    }
    return false;
#endif
}

bool MovePicker::is_direct_killer_candidate(const Move& move) const {
#ifndef RUTO_ENABLE_SPLIT_MOVEGEN
    (void)move;
    return false;
#else
    if (move.promote) {
        return false;
    }
    if (move.is_drop()) {
        if (move.to < 0 || move.to >= 81 || legal_position_->board_[move.to].type() != Empty) {
            return false;
        }
        const int index = legal_position_->hand_index(move.drop_type);
        if (index < 0) {
            return false;
        }
        const auto& hand = legal_position_->side_to_move_ == Black
            ? legal_position_->black_hand_
            : legal_position_->white_hand_;
        return hand[index] > 0 && !legal_position_->violates_drop_rules(move);
    }

    if (move.from < 0 || move.from >= 81 || move.to < 0 || move.to >= 81) {
        return false;
    }
    const Piece moving = legal_position_->board_[move.from];
    const Piece target = legal_position_->board_[move.to];
    if (moving.type() == Empty || moving.color() != legal_position_->side_to_move_) {
        return false;
    }
    if (target.type() != Empty) {
        return false;
    }
    if (legal_position_->must_promote(moving.type(), moving.color(), move.to)) {
        return false;
    }
    return legal_position_->attacks_square_from(move.from, moving, move.to);
#endif
}

bool MovePicker::next_scored(Move& move,
                             std::array<ScoredMove, MaxMoves>& scored_moves,
                             int& current, int count) {
    while (current < count) {
        // スコア付き手は未返却の中から最大スコアを選ぶ選択ソート方式で返す。
        int best_index = current;
        for (int i = current + 1; i < count; ++i) {
#ifdef RUTO_ORDERING_STATS
            ++stats.selection_comparisons;
#endif
            if (scored_moves[i].score > scored_moves[best_index].score) {
                best_index = i;
            }
        }
        std::swap(scored_moves[current], scored_moves[best_index]);
        move = moves_->moves[scored_moves[current].index];
        ++current;
        if (!is_legal(move)) {
            continue;
        }
#ifdef RUTO_ORDERING_STATS
        ++stats.ordered_next;
#endif
        return true;
    }

    return false;
}

void MovePicker::initialize_quiet_scored() {
    if (quiet_scored_initialized_) {
        return;
    }
    quiet_scored_initialized_ = true;
    initialize_full_generation();

    if (quiet_preferred_move_ == nullptr && quiet_killer1_ == nullptr &&
        quiet_killer2_ == nullptr && quiet_history_ == nullptr) {
#ifdef RUTO_ORDERING_STATS
        for (int i = 0; i < moves_->size(); ++i) {
            if (!is_ordered_[i]) {
                ++stats.quiet_moves;
            }
        }
#endif
        return;
    }

    const int count = moves_->size();
    for (int i = 0; i < count; ++i) {
        if (is_ordered_[i]) {
            continue;
        }
        const int score = score_move(*scoring_position_, moves_->moves[i],
                                     quiet_preferred_move_, quiet_killer1_,
                                     quiet_killer2_, quiet_history_);
        if (score > 0) {
            quiet_ordered_moves_[quiet_ordered_count_].index = i;
            quiet_ordered_moves_[quiet_ordered_count_].score = score;
            is_ordered_[i] = true;
            ++quiet_ordered_count_;
#ifdef RUTO_ORDERING_STATS
            ++stats.ordered_moves;
#endif
        } else {
#ifdef RUTO_ORDERING_STATS
            ++stats.quiet_moves;
#endif
        }
    }
}

void MovePicker::initialize_full_generation() {
#ifndef RUTO_ENABLE_SPLIT_MOVEGEN
    return;
#else
    if (!lazy_full_generation_ || full_generation_initialized_) {
        return;
    }
    full_generation_initialized_ = true;

    generated_moves_ = legal_position_->generate_quiet_pseudo_legal_moves();
    const int count = generated_moves_.size();
    for (int i = 0; i < count; ++i) {
        const Move& move = generated_moves_.moves[i];
        is_ordered_[i] = excluded_move_ != nullptr && same_move(move, *excluded_move_);
        if (!is_ordered_[i] && direct_preferred_used_ && quiet_preferred_move_ != nullptr &&
            same_move(move, *quiet_preferred_move_)) {
            is_ordered_[i] = true;
        }
        if (!is_ordered_[i] && direct_killer_used_[0] && quiet_killer1_ != nullptr &&
            same_move(move, *quiet_killer1_)) {
            is_ordered_[i] = true;
        }
        if (!is_ordered_[i] && direct_killer_used_[1] && quiet_killer2_ != nullptr &&
            same_move(move, *quiet_killer2_)) {
            is_ordered_[i] = true;
        }
    }
    quiet_scan_ = 0;
#endif
}

bool MovePicker::current_moves_include(const Move& move) const {
    for (int i = 0; i < generated_moves_.size(); ++i) {
        if (same_move(generated_moves_.moves[i], move)) {
            return true;
        }
    }
    return false;
}

bool MovePicker::is_tactical(const Position& position, const Move& move,
                             const Move* preferred_move) const {
    if (preferred_move != nullptr && same_move(move, *preferred_move)) {
        return true;
    }
    if (move.promote) {
        return true;
    }
    if (move.is_drop()) {
        return false;
    }
    return position.board_[move.to].type() != Empty;
}

#ifdef RUTO_ORDERING_STATS
std::vector<MoveOrderDebugEntry> MovePicker::debug_current_order(
    Position position,
    const Move* preferred_move,
    const Move* killer1,
    const Move* killer2
) {
    HistoryTable history{};
    MovePicker scorer(position, position.generate_pseudo_legal_moves(),
                      preferred_move, killer1, killer2, &history);
    MovePicker picker(position, preferred_move, killer1, killer2, &history);
    std::vector<MoveOrderDebugEntry> result;
    Move move;
    while (picker.next(move)) {
        MoveOrderDebugEntry entry;
        entry.move = move;
        entry.stage = debug_stage_for_move(position, move, preferred_move, killer1, killer2);
        entry.score = scorer.score_move(position, move, preferred_move, killer1, killer2, &history);
        entry.move_count = static_cast<int>(result.size()) + 1;
        entry.quiet = debug_is_quiet(position, move);
        result.push_back(entry);
    }
    return result;
}

std::vector<MoveOrderDebugEntry> MovePicker::debug_staged_candidate_order(
    Position position,
    const Move* preferred_move,
    const Move* killer1,
    const Move* killer2
) {
    HistoryTable history{};
    MovePicker scorer(position, position.generate_pseudo_legal_moves(),
                      preferred_move, killer1, killer2, &history);
    const MoveList pseudo_moves = position.generate_pseudo_legal_moves();
    const Position::KingSafety safety = position.king_safety(position.side_to_move());

    struct Candidate {
        Move move;
        std::string stage;
        int score = 0;
        bool quiet = false;
        int source_index = 0;
    };

    std::vector<Candidate> scored;
    std::vector<Candidate> unscored;

    for (int i = 0; i < pseudo_moves.size(); ++i) {
        const Move& move = pseudo_moves.moves[i];
        const bool legal = safety.in_check
            ? position.is_legal_candidate(move, true)
            : position.is_legal_candidate_fast(move, true, safety.pinned);
        if (!legal) {
            continue;
        }

        Candidate candidate;
        candidate.move = move;
        candidate.stage = debug_stage_for_move(position, move, preferred_move, killer1, killer2);
        candidate.score = scorer.score_move(position, move, preferred_move, killer1, killer2, &history);
        candidate.quiet = debug_is_quiet(position, move);
        candidate.source_index = i;

        if (candidate.score > 0) {
            scored.push_back(candidate);
        } else {
            unscored.push_back(candidate);
        }
    }

    auto append_scored = [](std::vector<MoveOrderDebugEntry>& output,
                            std::vector<Candidate>& candidates) {
        int current = 0;
        while (current < static_cast<int>(candidates.size())) {
            int best = current;
            for (int i = current + 1; i < static_cast<int>(candidates.size()); ++i) {
                if (candidates[i].score > candidates[best].score) {
                    best = i;
                }
            }
            std::swap(candidates[current], candidates[best]);
            MoveOrderDebugEntry entry;
            entry.move = candidates[current].move;
            entry.stage = candidates[current].stage;
            entry.score = candidates[current].score;
            entry.move_count = static_cast<int>(output.size()) + 1;
            entry.quiet = candidates[current].quiet;
            output.push_back(entry);
            ++current;
        }
    };

    auto append_unscored = [](std::vector<MoveOrderDebugEntry>& output,
                              const std::vector<Candidate>& candidates) {
        for (const Candidate& candidate : candidates) {
            MoveOrderDebugEntry entry;
            entry.move = candidate.move;
            entry.stage = candidate.stage;
            entry.score = candidate.score;
            entry.move_count = static_cast<int>(output.size()) + 1;
            entry.quiet = candidate.quiet;
            output.push_back(entry);
        }
    };

    std::vector<MoveOrderDebugEntry> result;
    append_scored(result, scored);
    append_unscored(result, unscored);
    return result;
}

bool MovePicker::debug_is_quiet(const Position& position, const Move& move) {
    if (move.promote) {
        return false;
    }
    if (move.is_drop()) {
        return true;
    }
    return position.board_[move.to].type() == Empty;
}

std::string MovePicker::debug_stage_for_move(const Position& position, const Move& move,
                                             const Move* preferred_move,
                                             const Move* killer1,
                                             const Move* killer2) {
    if (preferred_move != nullptr && same_move(move, *preferred_move)) {
        return "preferred";
    }
    const bool quiet = debug_is_quiet(position, move);
    if (quiet) {
        if ((killer1 != nullptr && same_move(move, *killer1)) ||
            (killer2 != nullptr && same_move(move, *killer2))) {
            return "killer";
        }
        if (move.is_drop()) {
            return "drop";
        }
        return "quiet";
    }
    return "tactical";
}
#endif

bool MovePicker::is_legal(const Move& move) {
    // 疑似合法手から返すモードでは、返却直前に合法性を確認する。
    if (!legal_filter_) {
        return true;
    }
    if (legal_safety_.in_check) {
        return legal_position_->is_legal_candidate(move, enforce_pawn_drop_mate_);
    }
    return legal_position_->is_legal_candidate_fast(
        move, enforce_pawn_drop_mate_, legal_safety_.pinned
    );
}

int MovePicker::score_move(const Position& position, const Move& move,
                           const Move* preferred_move, const Move* killer1,
                           const Move* killer2,
                           const HistoryTable* history) const {
#ifdef RUTO_ORDERING_STATS
    ++stats.score_calls;
#endif
    int score = 0;

#ifndef RUTO_DISABLE_PREFERRED_ORDERING
    if (preferred_move != nullptr && same_move(move, *preferred_move)) {
        // 前回反復深化の最善手や置換表の手は最優先で試す。
        score += PREFERRED_MOVE_SCORE;
#ifdef RUTO_ORDERING_STATS
        ++stats.preferred_checks;
        ++stats.preferred_hits;
#endif
    } else if (preferred_move != nullptr) {
#ifdef RUTO_ORDERING_STATS
        ++stats.preferred_checks;
#endif
    }
#endif

    bool quiet = !move.promote;
    if (move.is_drop()) {
#ifndef RUTO_DISABLE_KILLER_ORDERING
        if (quiet) {
            bool killer_hit = false;
            if (killer1 != nullptr) {
#ifdef RUTO_ORDERING_STATS
                ++stats.killer_checks;
#endif
                killer_hit = same_move(move, *killer1);
            }
            if (!killer_hit && killer2 != nullptr) {
#ifdef RUTO_ORDERING_STATS
                ++stats.killer_checks;
#endif
                killer_hit = same_move(move, *killer2);
            }
            if (killer_hit) {
                score += KILLER_SCORE;
#ifdef RUTO_ORDERING_STATS
                ++stats.killer_hits;
#endif
            }
        }
#endif

#ifndef RUTO_DISABLE_HISTORY_ORDERING
        if (quiet && history != nullptr) {
            const int side = static_cast<int>(position.side_to_move());
            const int from = history_from_index(move);
            const int history_score = std::min((*history)[side][from][move.to], MAX_HISTORY_SCORE);
            score += history_score;
#ifdef RUTO_ORDERING_STATS
            ++stats.history_lookups;
            if (history_score > 0) {
                ++stats.history_hits;
            }
#endif
        }
#endif
        return score;
    }

#ifdef RUTO_ORDERING_STATS
    ++stats.non_drop_moves;
#endif
    const Piece moving = position.board_[move.from];
    const Piece target = position.board_[move.to];
#ifndef RUTO_DISABLE_CAPTURE_ORDERING
    if (target.type() != Empty) {
        // 捕獲手は大きく加点し、価値の高い駒を安い駒で取るほど上に来る。
        quiet = false;
        score += CAPTURE_SCORE;
        score += ordering_piece_value(target.type()) * 16;
        score -= ordering_piece_value(moving.type());
#ifdef RUTO_ORDERING_STATS
        ++stats.capture_hits;
#endif
    }
#else
    if (target.type() != Empty) {
        quiet = false;
    }
#endif
#ifndef RUTO_DISABLE_PROMOTION_ORDERING
    if (move.promote) {
        // 成り手は評価値上の得を見込んで静かな手より優先する。
        const int gain = ordering_piece_value(ordering_promote(moving.type())) -
                         ordering_piece_value(moving.type());
        score += PROMOTION_SCORE + gain;
#ifdef RUTO_ORDERING_STATS
        ++stats.promotion_hits;
#endif
    }
#endif

#ifndef RUTO_DISABLE_KILLER_ORDERING
    if (quiet) {
        // killer手は同じ深さで以前beta cutを起こした静かな手。
        bool killer_hit = false;
        if (killer1 != nullptr) {
#ifdef RUTO_ORDERING_STATS
            ++stats.killer_checks;
#endif
            killer_hit = same_move(move, *killer1);
        }
        if (!killer_hit && killer2 != nullptr) {
#ifdef RUTO_ORDERING_STATS
            ++stats.killer_checks;
#endif
            killer_hit = same_move(move, *killer2);
        }
        if (killer_hit) {
            score += KILLER_SCORE;
#ifdef RUTO_ORDERING_STATS
            ++stats.killer_hits;
#endif
        }
    }
#endif

#ifndef RUTO_DISABLE_HISTORY_ORDERING
    if (quiet && history != nullptr) {
        // history値は過去に多く枝刈りした静かな手を優先する。
        const int side = static_cast<int>(position.side_to_move());
        const int from = history_from_index(move);
        const int history_score = std::min((*history)[side][from][move.to], MAX_HISTORY_SCORE);
        score += history_score;
#ifdef RUTO_ORDERING_STATS
        ++stats.history_lookups;
        if (history_score > 0) {
            ++stats.history_hits;
        }
#endif
    }
#endif

    return score;
}

}  // namespace ruto
