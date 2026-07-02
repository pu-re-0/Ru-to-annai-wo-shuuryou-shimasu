#pragma once

#include <array>
#include <chrono>
#include <functional>
#include <string>

#include "move_ordering.hpp"
#include "position.hpp"

namespace ruto {

// USI adapterへ返す探索結果。
struct SearchResult {
    std::string bestmove = "resign";
    int score = 0;
    int depth = 1;
    int nodes = 0;
    int elapsed_ms = 1;
};

#ifdef RUTO_SEARCH_PROFILE
struct SearchProfile {
    long long generate_calls = 0;
    long long generate_ns = 0;
    long long picker_builds = 0;
    long long picker_build_ns = 0;
    long long picker_next_calls = 0;
    long long picker_next_ns = 0;
    long long make_calls = 0;
    long long make_ns = 0;
    long long make_failed = 0;
    long long unmake_calls = 0;
    long long unmake_ns = 0;
};

void reset_search_profile();
const SearchProfile& search_profile();
#endif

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

    std::array<std::array<Move, 2>, MaxSearchPly> killers_{};
    std::array<std::array<bool, 2>, MaxSearchPly> killer_valid_{};
    HistoryTable history_{};
    int nodes_ = 0;
    int time_check_countdown_ = 0;
    bool timed_search_ = false;
    bool stopped_ = false;
    std::chrono::steady_clock::time_point deadline_{};

    int negamax(Position& position, int depth, int alpha, int beta, int ply);
    SearchResult search_depth(const Position& position, int depth,
                              const Move* preferred_move, Move* best_move);
    const Move* killer_at(int ply, int slot) const;
    void store_killer(int ply, const Move& move);
    void update_history(const Position& position, const Move& move, int depth);
    bool is_quiet_move(const Position& position, const Move& move) const;
    bool should_stop();
    int score_for_side_to_move(const Position& position) const;
};

}  // namespace ruto
