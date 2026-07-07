#include "profile_output.hpp"

#include "move_ordering.hpp"
#include "profile.hpp"
#include "search.hpp"

#include <iostream>
#include <string>

// Debug/profile commands are kept out of main.cpp so the USI loop remains
// focused on command dispatch. These functions intentionally print USI
// "info string" lines because existing benchmark scripts parse that format.

namespace ruto {

namespace {

#if defined(RUTO_ORDERING_STATS) || defined(RUTO_SEARCH_PROFILE)
void print_info(const SearchResult& result) {
    std::cout << "info depth " << result.depth
              << " score cp " << result.score
              << " nodes " << result.nodes
              << " time " << result.elapsed_ms
              << " pv " << result.bestmove << std::endl;
}
#endif

#ifdef RUTO_SEARCH_PROFILE
void print_profile_item(const std::string& name, long long calls, long long ns, int nodes) {
    // Keep per-item formatting consistent across search and movegen counters.
    const double ms = static_cast<double>(ns) / 1'000'000.0;
    const double per_node = nodes > 0 ? static_cast<double>(calls) / nodes : 0.0;
    const double ns_per_call = calls > 0 ? static_cast<double>(ns) / calls : 0.0;
    std::cout << "info string search_profile"
              << " item=" << name
              << " calls=" << calls
              << " ms=" << ms
              << " calls_per_node=" << per_node
              << " ns_per_call=" << ns_per_call
              << std::endl;
}
#endif

}  // namespace

#ifdef RUTO_ORDERING_STATS
void print_ordering_profile(const Position& position, int depth) {
    // Ordering stats are compiled only for tuning builds and do not affect the
    // normal cpp_search binary.
    reset_ordering_stats();
    Searcher searcher;
    const SearchResult result = searcher.search(position, depth, 0);
    print_info(result);
    std::cout << "bestmove " << result.bestmove << std::endl;

    const OrderingStats& stats = ordering_stats();
    const double node_base = result.nodes > 0 ? static_cast<double>(result.nodes) : 1.0;
    const double score_base = stats.score_calls > 0 ? static_cast<double>(stats.score_calls) : 1.0;
    std::cout << "info string ordering_stats"
              << " nodes=" << result.nodes
              << " pickers=" << stats.pickers
              << " score_calls=" << stats.score_calls
              << " score_calls_per_node=" << stats.score_calls / node_base
              << " ordered_moves=" << stats.ordered_moves
              << " quiet_moves=" << stats.quiet_moves
              << " ordered_ratio=" << stats.ordered_moves / score_base
              << " preferred_checks=" << stats.preferred_checks
              << " preferred_hits=" << stats.preferred_hits
              << " killer_checks=" << stats.killer_checks
              << " killer_hits=" << stats.killer_hits
              << " history_lookups=" << stats.history_lookups
              << " history_hits=" << stats.history_hits
              << " selection_comparisons=" << stats.selection_comparisons
              << " selection_comparisons_per_node=" << stats.selection_comparisons / node_base
              << " capture_hits=" << stats.capture_hits
              << " promotion_hits=" << stats.promotion_hits
              << " killer_stores=" << stats.killer_stores
              << " history_updates=" << stats.history_updates
              << std::endl;
}
#endif

#ifdef RUTO_SEARCH_PROFILE
void print_search_profile(const Position& position, int depth) {
    // Reset both search and movegen counters because debug searchprofile is
    // meant to describe exactly this one search command.
    reset_search_profile();
    reset_movegen_profile();
    Searcher searcher;
    const SearchResult result = searcher.search(position, depth, 0);
    print_info(result);
    std::cout << "bestmove " << result.bestmove << std::endl;

    const SearchProfile& profile = search_profile();
    std::cout << "info string search_profile_summary"
              << " nodes=" << result.nodes
              << " depth=" << result.depth
              << " elapsed_ms=" << result.elapsed_ms
              << " make_failed=" << profile.make_failed
              << " negamax_calls=" << profile.negamax_calls
              << " leaf_nodes=" << profile.leaf_nodes
              << " interior_nodes=" << profile.interior_nodes
              << " no_legal_nodes=" << profile.no_legal_nodes
              << " searched_moves=" << profile.searched_moves
              << " avg_searched_moves="
              << (profile.interior_nodes > 0
                  ? static_cast<double>(profile.searched_moves) / profile.interior_nodes
                  : 0.0)
              << " beta_cutoffs=" << profile.beta_cutoffs
              << " beta_cutoff_rate="
              << (profile.interior_nodes > 0
                  ? static_cast<double>(profile.beta_cutoffs) / profile.interior_nodes
                  : 0.0)
              << " first_move_beta_cutoffs=" << profile.first_move_beta_cutoffs
              << " first_move_cutoff_rate="
              << (profile.beta_cutoffs > 0
                  ? static_cast<double>(profile.first_move_beta_cutoffs) / profile.beta_cutoffs
                  : 0.0)
              << " tt_probes=" << profile.tt_probes
              << " tt_hits=" << profile.tt_hits
              << " tt_hit_rate="
              << (profile.tt_probes > 0
                  ? static_cast<double>(profile.tt_hits) / profile.tt_probes
                  : 0.0)
              << " tt_cutoffs=" << profile.tt_cutoffs
              << " tt_cutoff_rate="
              << (profile.tt_probes > 0
                  ? static_cast<double>(profile.tt_cutoffs) / profile.tt_probes
                  : 0.0)
              << " tt_stores=" << profile.tt_stores
              << " tt_best_move_uses=" << profile.tt_best_move_uses
              << std::endl;
    print_profile_item("generate_legal_moves", profile.generate_calls,
                       profile.generate_ns, result.nodes);
    print_profile_item("movepicker_build", profile.picker_builds,
                       profile.picker_build_ns, result.nodes);
    print_profile_item("movepicker_next", profile.picker_next_calls,
                       profile.picker_next_ns, result.nodes);
    print_profile_item("search_make_move", profile.make_calls,
                       profile.make_ns, result.nodes);
    print_profile_item("search_unmake_move", profile.unmake_calls,
                       profile.unmake_ns, result.nodes);

    const MovegenProfile& movegen = movegen_profile();
    std::cout << "info string movegen_profile_summary"
              << " legal_calls=" << movegen.legal_calls
              << " pseudo_moves=" << movegen.pseudo_moves
              << " legal_moves=" << movegen.legal_moves
              << " avg_pseudo_moves="
              << (movegen.legal_calls > 0
                  ? static_cast<double>(movegen.pseudo_moves) / movegen.legal_calls
                  : 0.0)
              << " avg_legal_moves="
              << (movegen.legal_calls > 0
                  ? static_cast<double>(movegen.legal_moves) / movegen.legal_calls
                  : 0.0)
              << std::endl;
    print_profile_item("movegen_pseudo", movegen.pseudo_calls,
                       movegen.pseudo_ns, result.nodes);
    print_profile_item("movegen_king_safety", movegen.king_safety_calls,
                       movegen.king_safety_ns, result.nodes);
    print_profile_item("movegen_candidate_fast", movegen.candidate_fast_calls,
                       movegen.candidate_fast_ns, result.nodes);
    print_profile_item("movegen_candidate_full", movegen.candidate_full_calls,
                       movegen.candidate_full_ns, result.nodes);
    print_profile_item("movegen_drop_generation", movegen.drop_generation_calls,
                       movegen.drop_generation_ns, result.nodes);
    print_profile_item("movegen_pawn_drop_mate", movegen.pawn_drop_mate_calls,
                       movegen.pawn_drop_mate_ns, result.nodes);
    std::cout << "info string movegen_profile"
              << " item=movegen_pawn_drop_mate_recursive"
              << " calls=" << movegen.pawn_drop_mate_recursive_calls
              << std::endl;

    for (int depth_bucket = 0; depth_bucket < SearchProfileDepthBuckets; ++depth_bucket) {
        const long long nodes = profile.depth_nodes[depth_bucket];
        if (nodes == 0) {
            continue;
        }
        const long long cutoffs = profile.depth_beta_cutoffs[depth_bucket];
        const long long first_cutoffs = profile.depth_first_move_beta_cutoffs[depth_bucket];
        const long long searched_moves = profile.depth_searched_moves[depth_bucket];
        std::cout << "info string cutoff_profile"
                  << " depth=" << depth_bucket
                  << " nodes=" << nodes
                  << " searched_moves=" << searched_moves
                  << " avg_searched_moves="
                  << (nodes > 0 ? static_cast<double>(searched_moves) / nodes : 0.0)
                  << " beta_cutoffs=" << cutoffs
                  << " beta_cutoff_rate="
                  << (nodes > 0 ? static_cast<double>(cutoffs) / nodes : 0.0)
                  << " first_move_beta_cutoffs=" << first_cutoffs
                  << " first_move_cutoff_rate="
                  << (cutoffs > 0 ? static_cast<double>(first_cutoffs) / cutoffs : 0.0)
                  << " no_legal_nodes=" << profile.depth_no_legal_nodes[depth_bucket]
                  << std::endl;
    }
}
#endif

}  // namespace ruto
