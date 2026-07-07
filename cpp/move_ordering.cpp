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
                       const HistoryTable* history)
    : moves_(&moves) {
    initialize(position, moves, preferred_move, killer1, killer2, history);
}

MovePicker::MovePicker(Position& position, const Move* preferred_move,
                       const Move* killer1, const Move* killer2,
                       const HistoryTable* history,
                       bool enforce_pawn_drop_mate)
    : moves_(&generated_moves_),
      generated_moves_(position.generate_pseudo_legal_moves()),
      legal_position_(&position),
      legal_safety_(position.king_safety(position.side_to_move())),
      legal_filter_(true),
      enforce_pawn_drop_mate_(enforce_pawn_drop_mate) {
    initialize(position, generated_moves_, preferred_move, killer1, killer2, history);
}

void MovePicker::initialize(const Position& position, const MoveList& moves,
                            const Move* preferred_move, const Move* killer1,
                            const Move* killer2, const HistoryTable* history) {
#ifdef RUTO_ORDERING_STATS
    ++stats.pickers;
#endif
    const int count = moves.size();
    for (int i = 0; i < count; ++i) {
        // 捕獲・成り・TT候補・killer/historyなど、早く試したい手だけに正のスコアを付ける。
        is_ordered_[i] = false;
        const int score = score_move(
            position, moves.moves[i], preferred_move, killer1, killer2, history
        );
        if (score > 0) {
            ordered_moves_[ordered_count_].index = i;
            ordered_moves_[ordered_count_].score = score;
            is_ordered_[i] = true;
            ++ordered_count_;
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

bool MovePicker::next(Move& move) {
    while (ordered_current_ < ordered_count_) {
        // スコア付き手は未返却の中から最大スコアを選ぶ選択ソート方式で返す。
        int best_index = ordered_current_;
        for (int i = ordered_current_ + 1; i < ordered_count_; ++i) {
#ifdef RUTO_ORDERING_STATS
            ++stats.selection_comparisons;
#endif
            if (ordered_moves_[i].score > ordered_moves_[best_index].score) {
                best_index = i;
            }
        }
        std::swap(ordered_moves_[ordered_current_], ordered_moves_[best_index]);
        move = moves_->moves[ordered_moves_[ordered_current_].index];
        ++ordered_current_;
        if (!is_legal(move)) {
            continue;
        }
#ifdef RUTO_ORDERING_STATS
        ++stats.ordered_next;
#endif
        return true;
    }

    while (quiet_scan_ < moves_->size()) {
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

    return false;
}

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
    if (!move.is_drop()) {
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
    }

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
