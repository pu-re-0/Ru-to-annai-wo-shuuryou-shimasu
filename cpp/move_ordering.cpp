#include "move_ordering.hpp"

#include <algorithm>

namespace ruto {
namespace {

constexpr int PREFERRED_MOVE_SCORE = 1'000'000;
constexpr int CAPTURE_SCORE = 500'000;
constexpr int PROMOTION_SCORE = 80'000;
constexpr int KILLER_SCORE = 60'000;
constexpr int MAX_HISTORY_SCORE = 50'000;

#ifdef RUTO_ORDERING_STATS
OrderingStats stats;
#endif

int ordering_piece_value(PieceType type) {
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
    return lhs.from == rhs.from &&
           lhs.to == rhs.to &&
           lhs.drop_type == rhs.drop_type &&
           lhs.promote == rhs.promote;
}

int history_from_index(const Move& move) {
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
    : moves_(moves) {
#ifdef RUTO_ORDERING_STATS
    ++stats.pickers;
#endif
    const int count = moves.size();
    for (int i = 0; i < count; ++i) {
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
    if (ordered_current_ < ordered_count_) {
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
        move = moves_.moves[ordered_moves_[ordered_current_].index];
        ++ordered_current_;
#ifdef RUTO_ORDERING_STATS
        ++stats.ordered_next;
#endif
        return true;
    }

    while (quiet_scan_ < moves_.size()) {
        const int index = quiet_scan_;
        ++quiet_scan_;
        if (!is_ordered_[index]) {
            move = moves_.moves[index];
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

}  // namespace ruto
