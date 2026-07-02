#pragma once

#include <array>

#include "position.hpp"

namespace ruto {

constexpr int HistoryFromCount = 89;
using HistoryTable = std::array<std::array<std::array<int, 81>, HistoryFromCount>, 2>;

#ifdef RUTO_ORDERING_STATS
struct OrderingStats {
    long long pickers = 0;
    long long score_calls = 0;
    long long ordered_moves = 0;
    long long quiet_moves = 0;
    long long preferred_checks = 0;
    long long preferred_hits = 0;
    long long killer_checks = 0;
    long long killer_hits = 0;
    long long non_drop_moves = 0;
    long long capture_hits = 0;
    long long promotion_hits = 0;
    long long history_lookups = 0;
    long long history_hits = 0;
    long long selection_comparisons = 0;
    long long ordered_next = 0;
    long long quiet_next = 0;
    long long quiet_skip_ordered = 0;
    long long killer_stores = 0;
    long long history_updates = 0;
};

void reset_ordering_stats();
const OrderingStats& ordering_stats();
void count_killer_store();
void count_history_update();
#endif

struct ScoredMove {
    int index = 0;
    int score = 0;
};

class MovePicker {
public:
    MovePicker(const Position& position, const MoveList& moves,
               const Move* preferred_move, const Move* killer1, const Move* killer2,
               const HistoryTable* history);

    bool next(Move& move);

private:
    const MoveList& moves_;
    std::array<ScoredMove, MaxMoves> ordered_moves_;
    std::array<bool, MaxMoves> is_ordered_;
    int ordered_current_ = 0;
    int ordered_count_ = 0;
    int quiet_scan_ = 0;

    int score_move(const Position& position, const Move& move,
                   const Move* preferred_move, const Move* killer1,
                   const Move* killer2,
                   const HistoryTable* history) const;
};

bool same_move(const Move& lhs, const Move& rhs);
int history_from_index(const Move& move);

}  // namespace ruto
