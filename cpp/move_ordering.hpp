#pragma once

#include <array>

#include "position.hpp"

namespace ruto {

constexpr int HistoryFromCount = 89;
// history[from][to]は「過去に枝刈りを起こした静かな手」を高く評価する表。
// 81マスに加えて、持ち駒打ち7種と予備1枠をfrom相当に割り当てる。
using HistoryTable = std::array<std::array<std::array<int, 81>, HistoryFromCount>, 2>;

#ifdef RUTO_ORDERING_STATS
// 手順序付けの効果をdebug出力で確認するための統計。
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

// MovePickerは有望な手を先に返し、alpha-betaの枝刈りを増やす。
class MovePicker {
public:
    MovePicker(const Position& position, const MoveList& moves,
               const Move* preferred_move, const Move* killer1, const Move* killer2,
               const HistoryTable* history);
    MovePicker(Position& position, const Move* preferred_move,
               const Move* killer1, const Move* killer2,
               const HistoryTable* history,
               bool enforce_pawn_drop_mate = true);

    bool next(Move& move);

private:
    // scoreが付いた手だけを先に選択し、残りの静かな手は元順に走査する。
    const MoveList* moves_ = nullptr;
    MoveList generated_moves_;
    Position* legal_position_ = nullptr;
    Position::KingSafety legal_safety_{};
    std::array<ScoredMove, MaxMoves> ordered_moves_;
    std::array<bool, MaxMoves> is_ordered_;
    int ordered_current_ = 0;
    int ordered_count_ = 0;
    int quiet_scan_ = 0;
    bool legal_filter_ = false;
    bool enforce_pawn_drop_mate_ = true;

    void initialize(const Position& position, const MoveList& moves,
                    const Move* preferred_move, const Move* killer1,
                    const Move* killer2, const HistoryTable* history);
    bool is_legal(const Move& move);
    int score_move(const Position& position, const Move& move,
                   const Move* preferred_move, const Move* killer1,
                   const Move* killer2,
                   const HistoryTable* history) const;
};

bool same_move(const Move& lhs, const Move& rhs);
int history_from_index(const Move& move);

}  // namespace ruto
