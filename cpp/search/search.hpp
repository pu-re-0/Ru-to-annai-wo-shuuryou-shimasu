#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "move_ordering.hpp"
#include "position.hpp"
#include "profile.hpp"

namespace ruto {

#ifndef RUTO_TT_BITS
#define RUTO_TT_BITS 22
#endif

// USI adapterへ返す探索結果。
struct SearchResult {
    std::string bestmove = "resign";
    int score = 0;
    int depth = 1;
    int nodes = 0;
    int qnodes = 0;
    int total_nodes = 0;
    int elapsed_ms = 1;
};

using SearchInfoCallback = std::function<void(const SearchResult&)>;

// 標準的な反復深化 negamax + alpha-beta 探索器。
class Searcher {
public:
    SearchResult search(
        const Position& position,
        int depth,
        int time_limit_ms = 0,
        const SearchInfoCallback& on_info = SearchInfoCallback{}
    );

private:
    static constexpr int MaxSearchPly = 128;
    static_assert(RUTO_TT_BITS >= 1 && RUTO_TT_BITS <= 30, "RUTO_TT_BITS must be 1..30");
    static constexpr std::size_t TranspositionTableSize = 1ULL << RUTO_TT_BITS;

    // 置換表のスコア種別。完全値か、alpha-betaの境界値かを表す。
    enum TranspositionFlag : std::uint8_t {
        TTExact = 0,
        TTLowerBound = 1,
        TTUpperBound = 2,
    };

    // 置換表1エントリ分。同一局面の再探索を減らすために使う。
    struct TranspositionEntry {
        std::uint64_t key = 0;
        int depth = -1;
        int score = 0;
        Move best_move{};
        std::uint8_t flag = TTExact;
        std::uint8_t generation = 0;
        bool valid = false;
        bool best_move_valid = false;
    };

    // historyは静かな手の順序付けに使う探索ヒューリスティック。
    HistoryTable history_{};
    std::vector<TranspositionEntry> tt_ = std::vector<TranspositionEntry>(TranspositionTableSize);
    std::uint8_t tt_generation_ = 0;
    // 時間制限探索では一定ノードごとにdeadlineを確認する。
    int nodes_ = 0;
    int qnodes_ = 0;
    int time_check_countdown_ = 0;
    bool timed_search_ = false;
    bool stopped_ = false;
    std::chrono::steady_clock::time_point deadline_{};

    // 深さごとの探索本体。negamax/quiescenceは手番側から見た評価値を返す。
    int negamax(Position& position, int depth, int alpha, int beta, int ply,
                bool in_check_known = false, bool in_check = false);
    int quiescence(Position& position, int alpha, int beta, int ply,
                   bool in_check_known = false, bool in_check = false);
    bool search_quiescence_tactical_moves(Position& position, int& alpha, int beta, int ply,
                                          bool safety_in_check,
                                          const std::array<bool, 81>& pinned,
                                          bool& searched, int& cutoff_score);
    bool search_quiescence_tactical_step(Position& position, int& alpha, int beta, int ply,
                                         bool safety_in_check,
                                         const std::array<bool, 81>& pinned,
                                         bool& searched, int& cutoff_score, int from,
                                         int file_delta, int rank_delta);
    bool search_quiescence_tactical_slide(Position& position, int& alpha, int beta, int ply,
                                          bool safety_in_check,
                                          const std::array<bool, 81>& pinned,
                                          bool& searched, int& cutoff_score, int from,
                                          int file_delta, int rank_delta);
    bool search_quiescence_tactical_move(Position& position, int& alpha, int beta, int ply,
                                         bool safety_in_check,
                                         const std::array<bool, 81>& pinned,
                                         bool& searched, int& cutoff_score, int from, int to);
    bool search_quiescence_tactical_candidate(Position& position, int& alpha, int beta,
                                              int ply, bool safety_in_check,
                                              const std::array<bool, 81>& pinned,
                                              bool& searched, int& cutoff_score,
                                              const Move& move);
    SearchResult search_depth(const Position& position, int depth,
                              const Move* preferred_move, Move* best_move);
    void update_history(const Position& position, const Move& move, int depth);
#ifdef RUTO_SEARCH_PROFILE
    void profile_count_searched_move_outcome(const Position& position, const Move& move,
                                             int score, int old_alpha, int beta,
                                             int depth_bucket);
    void profile_count_non_improving_kind(const Position& position, const Move& move);
#endif
    std::uint64_t hash_position(const Position& position) const;
    const TranspositionEntry* probe_tt(std::uint64_t key) const;
    void store_tt(std::uint64_t key, int depth, int score, TranspositionFlag flag,
                  const Move* best_move);
    bool is_quiet_move(const Position& position, const Move& move) const;
    bool move_gives_check_after_make(const Position& position, const Move& move) const;
    bool should_stop();
    int score_for_side_to_move(const Position& position) const;
    int static_score_for_side_to_move(const Position& position) const;
    int king_stability(const Position& position, Color defender) const;
    int vital_square_cost(const Position& position, Color defender, int square) const;
    int attack_count(const Position& position, int square, Color attacker) const;
    bool has_drop_to_square(const Position& position, Color attacker, PieceType type,
                            int square) const;
    bool has_any_drop_to_square(const Position& position, Color attacker, int square) const;
    bool can_add_attack_in_one(const Position& position, Color attacker, int square) const;
    int line_open_cost(const Position& position, Color defender, int square) const;
    bool is_stability_extension_move(Position& position, const Move& move,
                                     int own_before, int opponent_before) const;
};

}  // namespace ruto
