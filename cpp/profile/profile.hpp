#pragma once

#ifdef RUTO_SEARCH_PROFILE

// Profile-related types live outside search/position headers so normal
// engine code stays small. This header is only active in profile builds.

#include <array>
#include <chrono>
#include <string>
#include <vector>

namespace ruto {

constexpr int SearchProfileDepthBuckets = 64;

// SearchProfile measures the search tree and search-side hot spots.
// Time values are nanoseconds accumulated at the call sites in search.cpp.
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
    long long normal_generated_moves = 0;
    long long normal_generated_drop_moves = 0;
    long long normal_generated_promote_moves = 0;
    long long normal_generated_capture_moves = 0;
    long long normal_generated_quiet_moves = 0;
    long long normal_considered_moves = 0;
    long long normal_illegal_moves = 0;
    long long normal_unconsidered_after_cutoff = 0;
    long long normal_unconsidered_drop_moves = 0;
    long long normal_unconsidered_promote_moves = 0;
    long long normal_unconsidered_capture_moves = 0;
    long long normal_unconsidered_quiet_moves = 0;
    long long normal_searched_improving_moves = 0;
    long long normal_searched_cutoff_moves = 0;
    long long normal_searched_non_improving_moves = 0;
    long long normal_non_improving_drop_moves = 0;
    long long normal_non_improving_promote_moves = 0;
    long long normal_non_improving_capture_moves = 0;
    long long normal_non_improving_quiet_moves = 0;
    long long pvs_null_window_searches = 0;
    long long pvs_researches = 0;
    std::vector<std::string> normal_illegal_samples;
    std::vector<std::string> normal_unconsidered_samples;
    long long quiescence_root_calls = 0;
    long long quiescence_root_ns = 0;
    long long quiescence_calls = 0;
    long long quiescence_in_check_calls = 0;
    long long quiescence_max_ply_returns = 0;
    long long quiescence_stand_pat_cutoffs = 0;
    long long quiescence_stand_pat_cutoff_ns = 0;
    long long quiescence_stand_pat_setup_ns = 0;
    long long quiescence_stand_pat_in_check_ns = 0;
    long long quiescence_stand_pat_static_score_ns = 0;
    long long quiescence_tactical_generated = 0;
    long long quiescence_tactical_legal = 0;
    long long quiescence_tactical_searched = 0;
    long long quiescence_tactical_beta_cutoffs = 0;
    long long quiescence_tactical_no_moves = 0;
    long long quiescence_quiet_generated = 0;
    long long quiescence_quiet_legal = 0;
    long long quiescence_quiet_accepted = 0;
    long long quiescence_quiet_searched = 0;
    long long quiescence_quiet_beta_cutoffs = 0;
    long long quiescence_checkmates = 0;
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
    std::array<long long, SearchProfileDepthBuckets> depth_searched_improving_moves{};
    std::array<long long, SearchProfileDepthBuckets> depth_searched_cutoff_moves{};
    std::array<long long, SearchProfileDepthBuckets> depth_searched_non_improving_moves{};
};

// MovegenProfile measures legal move generation internals.
// position_movegen.cpp keeps only the lightweight counters/timers.
struct MovegenProfile {
    long long legal_calls = 0;
    long long pseudo_calls = 0;
    long long pseudo_ns = 0;
    long long pseudo_moves = 0;
    long long legal_moves = 0;
    long long king_safety_calls = 0;
    long long king_safety_ns = 0;
    long long candidate_fast_calls = 0;
    long long candidate_fast_ns = 0;
    long long candidate_full_calls = 0;
    long long candidate_full_ns = 0;
    long long drop_generation_calls = 0;
    long long drop_generation_ns = 0;
    long long pawn_drop_mate_calls = 0;
    long long pawn_drop_mate_ns = 0;
    long long pawn_drop_mate_recursive_calls = 0;
};

// The profile data is process-global because cpp_search is a small single
// search worker. Reset it before each debug searchprofile run.
extern SearchProfile search_profile_data;
extern MovegenProfile movegen_profile_data;

long long profile_elapsed_ns(std::chrono::steady_clock::time_point started);
void reset_search_profile();
const SearchProfile& search_profile();
void reset_movegen_profile();
const MovegenProfile& movegen_profile();

}  // namespace ruto

#endif
