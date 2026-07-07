#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "move_ordering.hpp"
#include "position.hpp"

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
    int elapsed_ms = 1;
};

#ifdef RUTO_SEARCH_PROFILE
constexpr int SearchProfileDepthBuckets = 64;

// 探索の各処理にかかった回数・時間を集計するための構造体。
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
    long long negamax_calls = 0;
    long long leaf_nodes = 0;
    long long interior_nodes = 0;
    long long no_legal_nodes = 0;
    long long searched_moves = 0;
    long long beta_cutoffs = 0;
    long long first_move_beta_cutoffs = 0;
    long long tt_probes = 0;
    long long tt_hits = 0;
    long long tt_cutoffs = 0;
    long long tt_stores = 0;
    long long tt_best_move_uses = 0;
    std::array<long long, SearchProfileDepthBuckets> depth_nodes{};
    std::array<long long, SearchProfileDepthBuckets> depth_searched_moves{};
    std::array<long long, SearchProfileDepthBuckets> depth_no_legal_nodes{};
    std::array<long long, SearchProfileDepthBuckets> depth_beta_cutoffs{};
    std::array<long long, SearchProfileDepthBuckets> depth_first_move_beta_cutoffs{};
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

    // killer/historyは静かな手の順序付けに使う探索ヒューリスティック。
    std::array<std::array<Move, 2>, MaxSearchPly> killers_{};
    std::array<std::array<bool, 2>, MaxSearchPly> killer_valid_{};
    HistoryTable history_{};
    std::vector<TranspositionEntry> tt_ = std::vector<TranspositionEntry>(TranspositionTableSize);
    std::uint8_t tt_generation_ = 0;
    // 時間制限探索では一定ノードごとにdeadlineを確認する。
    int nodes_ = 0;
    int time_check_countdown_ = 0;
    bool timed_search_ = false;
    bool stopped_ = false;
    std::chrono::steady_clock::time_point deadline_{};

    // 深さごとの探索本体。negamaxは手番側から見た評価値を返す。
    int negamax(Position& position, int depth, int alpha, int beta, int ply);
    SearchResult search_depth(const Position& position, int depth,
                              const Move* preferred_move, Move* best_move);
    const Move* killer_at(int ply, int slot) const;
    void store_killer(int ply, const Move& move);
    void update_history(const Position& position, const Move& move, int depth);
    std::uint64_t hash_position(const Position& position) const;
    const TranspositionEntry* probe_tt(std::uint64_t key) const;
    void store_tt(std::uint64_t key, int depth, int score, TranspositionFlag flag,
                  const Move* best_move);
    bool is_quiet_move(const Position& position, const Move& move) const;
    bool should_stop();
    int score_for_side_to_move(const Position& position) const;
};

}  // namespace ruto
