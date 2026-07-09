#pragma once

#include <array>
#include <string>
#include <vector>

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
    long long non_drop_moves = 0;
    long long history_lookups = 0;
    long long history_hits = 0;
    long long selection_comparisons = 0;
    long long ordered_next = 0;
    long long quiet_next = 0;
    long long quiet_skip_ordered = 0;
    long long history_updates = 0;
};

void reset_ordering_stats();
const OrderingStats& ordering_stats();
void count_history_update();

struct MoveOrderDebugEntry {
    Move move;
    std::string stage;
    int score = 0;
    int move_count = 0;
    bool quiet = false;
};
#endif

struct ScoredMove {
    int index = 0;
    int score = 0;
};

enum class MovePickerStage {
    DirectPreferred,
    Tactical,
    QuietScored,
    QuietUnscored,
    Done,
};

// MovePickerは有望な手を先に返し、alpha-betaの枝刈りを増やす。
class MovePicker {
public:
    MovePicker(const Position& position, const MoveList& moves,
               const Move* preferred_move,
               const HistoryTable* history, const Move* excluded_move = nullptr);
    MovePicker(Position& position, const Move* preferred_move,
               const HistoryTable* history,
               bool enforce_pawn_drop_mate = true,
               const Move* excluded_move = nullptr);

    bool next(Move& move);

#ifdef RUTO_SEARCH_PROFILE
    void profile_count_unconsidered_after_cutoff(const Position& position) const;
#endif

#ifdef RUTO_ORDERING_STATS
    static std::vector<MoveOrderDebugEntry> debug_current_order(
        Position position,
        const Move* preferred_move
    );
    static std::vector<MoveOrderDebugEntry> debug_staged_candidate_order(
        Position position,
        const Move* preferred_move
    );
#endif

private:
    enum class ProfileMoveKind {
        Drop,
        Promote,
        Capture,
        Quiet,
    };

    // 通常探索では局面ヒントとhistoryだけを採点し、tactical評価は静止探索側へ寄せる。
    const MoveList* moves_ = nullptr;
    MoveList generated_moves_;
    std::array<std::int8_t, 81> movegen_piece_squares_{};
    int movegen_piece_count_ = 0;
    Position* legal_position_ = nullptr;
    Position::KingSafety legal_safety_{};
    const Position* scoring_position_ = nullptr;
    const Move* quiet_preferred_move_ = nullptr;
    const Move* excluded_move_ = nullptr;
    const HistoryTable* quiet_history_ = nullptr;
    std::array<ScoredMove, MaxMoves> tactical_moves_;
    std::array<ScoredMove, MaxMoves> quiet_ordered_moves_;
    std::array<bool, MaxMoves> is_ordered_;
#ifdef RUTO_SEARCH_PROFILE
    std::array<bool, MaxMoves> profile_considered_;
#endif
    int tactical_current_ = 0;
    int tactical_count_ = 0;
    int quiet_ordered_current_ = 0;
    int quiet_ordered_count_ = 0;
    int quiet_scan_ = 0;
    MovePickerStage stage_ = MovePickerStage::DirectPreferred;
    bool legal_filter_ = false;
    bool enforce_pawn_drop_mate_ = true;
    bool direct_preferred_used_ = false;
    bool quiet_scored_initialized_ = false;
    bool lazy_full_generation_ = false;
    bool full_generation_initialized_ = false;

    void initialize(const Position& position, const MoveList& moves,
                    const Move* preferred_move, const HistoryTable* history,
                    const Move* excluded_move);
    bool next_scored(Move& move, std::array<ScoredMove, MaxMoves>& scored_moves,
                     int& current, int count);
    void initialize_quiet_scored();
    void initialize_full_generation();
    bool next_direct_preferred(Move& move);
    bool is_direct_preferred_candidate(const Move& move) const;
    bool current_moves_include(const Move& move) const;
    bool is_tactical(const Position& position, const Move& move,
                     const Move* preferred_move) const;
    bool is_legal(const Move& move);
    int score_move(const Position& position, const Move& move,
                   const Move* preferred_move,
                   const HistoryTable* history) const;
#ifdef RUTO_SEARCH_PROFILE
    static ProfileMoveKind profile_move_kind(const Position& position, const Move& move);
    static void count_profile_generated_move(const Position& position, const Move& move);
    static void count_profile_unconsidered_move(const Position& position, const Move& move);
#endif
#ifdef RUTO_ORDERING_STATS
    static bool debug_is_quiet(const Position& position, const Move& move);
    static std::string debug_stage_for_move(const Position& position, const Move& move,
                                            const Move* preferred_move);
#endif
};

bool same_move(const Move& lhs, const Move& rhs);
int history_from_index(const Move& move);

}  // namespace ruto
