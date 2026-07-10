#include "profile_output.hpp"

#include "move_ordering.hpp"
#include "profile.hpp"
#include "search.hpp"

#include <iostream>
#include <unordered_map>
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
    std::cout << "info string search_nodes"
              << " depth=" << result.depth
              << " nodes=" << result.nodes
              << " qnodes=" << result.qnodes
              << " total_nodes=" << result.total_nodes
              << std::endl;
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
std::string move_usi(Position position, const Move& move) {
    return position.move_to_usi(move);
}

bool find_legal_move_by_usi(Position position, const std::string& usi, Move& out) {
    const MoveList moves = position.generate_legal_moves();
    for (const Move& move : moves) {
        if (position.move_to_usi(move) == usi) {
            out = move;
            return true;
        }
    }
    return false;
}

int parse_limit(const std::vector<std::string>& tokens, int default_value) {
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (tokens[i] == "limit") {
            try {
                return std::max(1, std::stoi(tokens[i + 1]));
            } catch (...) {
                return default_value;
            }
        }
    }
    return default_value;
}

const Move* optional_move_arg(const Position& position,
                              const std::vector<std::string>& tokens,
                              const std::string& key,
                              Move& storage,
                              bool& invalid) {
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (tokens[i] == key) {
            if (!find_legal_move_by_usi(position, tokens[i + 1], storage)) {
                std::cout << "info string order_compare_invalid"
                          << " key=" << key
                          << " move=" << tokens[i + 1]
                          << std::endl;
                invalid = true;
                return nullptr;
            }
            return &storage;
        }
    }
    return nullptr;
}

struct OrderEntryView {
    int index = 0;
    int score = 0;
    std::string stage;
    bool quiet = false;
};

using OrderMap = std::unordered_map<std::string, OrderEntryView>;

OrderMap make_order_map(Position position, const std::vector<MoveOrderDebugEntry>& entries) {
    OrderMap result;
    for (const MoveOrderDebugEntry& entry : entries) {
        result.emplace(move_usi(position, entry.move),
                       OrderEntryView{entry.move_count, entry.score, entry.stage, entry.quiet});
    }
    return result;
}

std::unordered_map<std::string, int> count_moves(
    Position position,
    const std::vector<MoveOrderDebugEntry>& entries
) {
    std::unordered_map<std::string, int> counts;
    for (const MoveOrderDebugEntry& entry : entries) {
        ++counts[move_usi(position, entry.move)];
    }
    return counts;
}

int duplicate_count(const std::unordered_map<std::string, int>& counts) {
    int duplicates = 0;
    for (const auto& item : counts) {
        if (item.second > 1) {
            duplicates += item.second - 1;
        }
    }
    return duplicates;
}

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
              << " history_lookups=" << stats.history_lookups
              << " history_hits=" << stats.history_hits
              << " selection_comparisons=" << stats.selection_comparisons
              << " selection_comparisons_per_node=" << stats.selection_comparisons / node_base
              << " history_updates=" << stats.history_updates
              << std::endl;
}

void print_order_compare(const Position& position, const std::vector<std::string>& tokens) {
    Move preferred_storage;
    bool invalid = false;
    const Move* preferred = optional_move_arg(position, tokens, "preferred", preferred_storage, invalid);
    if (invalid) {
        return;
    }

    const int limit = parse_limit(tokens, 80);
    const std::vector<MoveOrderDebugEntry> current =
        MovePicker::debug_current_order(position, preferred);
    const std::vector<MoveOrderDebugEntry> staged =
        MovePicker::debug_staged_candidate_order(position, preferred);

    const auto current_counts = count_moves(position, current);
    const auto staged_counts = count_moves(position, staged);
    const OrderMap current_map = make_order_map(position, current);
    const OrderMap staged_map = make_order_map(position, staged);

    int missing_in_staged = 0;
    int extra_in_staged = 0;
    int score_mismatches = 0;
    int stage_mismatches = 0;
    int quiet_mismatches = 0;
    int move_count_mismatches = 0;
    int max_abs_order_delta = 0;
    int first_order_mismatch = 0;

    for (const auto& item : current_counts) {
        const auto found = staged_counts.find(item.first);
        if (found == staged_counts.end() || found->second != item.second) {
            ++missing_in_staged;
        }
    }
    for (const auto& item : staged_counts) {
        const auto found = current_counts.find(item.first);
        if (found == current_counts.end() || found->second != item.second) {
            ++extra_in_staged;
        }
    }

    const int paired = std::min(current.size(), staged.size());
    for (int i = 0; i < paired; ++i) {
        const std::string current_move = move_usi(position, current[i].move);
        const std::string staged_move = move_usi(position, staged[i].move);
        if (current_move != staged_move && first_order_mismatch == 0) {
            first_order_mismatch = i + 1;
        }
    }

    for (const auto& item : current_map) {
        const auto found = staged_map.find(item.first);
        if (found == staged_map.end()) {
            continue;
        }
        const OrderEntryView& lhs = item.second;
        const OrderEntryView& rhs = found->second;
        if (lhs.score != rhs.score) {
            ++score_mismatches;
        }
        if (lhs.stage != rhs.stage) {
            ++stage_mismatches;
        }
        if (lhs.quiet != rhs.quiet) {
            ++quiet_mismatches;
        }
        if (lhs.index != rhs.index) {
            ++move_count_mismatches;
            max_abs_order_delta = std::max(max_abs_order_delta, std::abs(lhs.index - rhs.index));
        }
    }

    std::cout << "info string order_compare_summary"
              << " current_count=" << current.size()
              << " staged_count=" << staged.size()
              << " missing_in_staged=" << missing_in_staged
              << " extra_in_staged=" << extra_in_staged
              << " current_duplicates=" << duplicate_count(current_counts)
              << " staged_duplicates=" << duplicate_count(staged_counts)
              << " first_order_mismatch=" << first_order_mismatch
              << " move_count_mismatches=" << move_count_mismatches
              << " max_abs_order_delta=" << max_abs_order_delta
              << " score_mismatches=" << score_mismatches
              << " stage_mismatches=" << stage_mismatches
              << " quiet_mismatches=" << quiet_mismatches
              << std::endl;

    const int max_rows = static_cast<int>(std::max(current.size(), staged.size()));
    const int rows = std::min(limit, max_rows);
    for (int i = 0; i < rows; ++i) {
        std::cout << "info string order_compare_row"
                  << " row=" << (i + 1);
        if (i < static_cast<int>(current.size())) {
            std::cout << " current_move=" << move_usi(position, current[i].move)
                      << " current_count=" << current[i].move_count
                      << " current_score=" << current[i].score
                      << " current_stage=" << current[i].stage
                      << " current_quiet=" << (current[i].quiet ? 1 : 0);
        } else {
            std::cout << " current_move=none";
        }
        if (i < static_cast<int>(staged.size())) {
            std::cout << " staged_move=" << move_usi(position, staged[i].move)
                      << " staged_count=" << staged[i].move_count
                      << " staged_score=" << staged[i].score
                      << " staged_stage=" << staged[i].stage
                      << " staged_quiet=" << (staged[i].quiet ? 1 : 0);
        } else {
            std::cout << " staged_move=none";
        }
        std::cout << std::endl;
    }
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
    const int total_nodes = result.total_nodes > 0 ? result.total_nodes : result.nodes;
    std::cout << "info string search_profile_summary"
              << " nodes=" << result.nodes
              << " qnodes=" << result.qnodes
              << " total_nodes=" << total_nodes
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
    const double normal_nodes = result.nodes > 0 ? static_cast<double>(result.nodes) : 1.0;
    const double all_nodes = total_nodes > 0 ? static_cast<double>(total_nodes) : 1.0;
    const double q_roots = profile.quiescence_root_calls > 0
        ? static_cast<double>(profile.quiescence_root_calls)
        : 1.0;
    const long long q_tactical_wasted =
        profile.quiescence_tactical_generated - profile.quiescence_tactical_searched;
    const long long q_quiet_rejected =
        profile.quiescence_quiet_generated - profile.quiescence_quiet_accepted;
    std::cout << "info string quiescence_profile_summary"
              << " q_root_calls=" << profile.quiescence_root_calls
              << " q_root_ms=" << (static_cast<double>(profile.quiescence_root_ns) / 1'000'000.0)
              << " q_root_calls_per_node="
              << (static_cast<double>(profile.quiescence_root_calls) / normal_nodes)
              << " q_calls=" << profile.quiescence_calls
              << " q_calls_per_node="
              << (static_cast<double>(profile.quiescence_calls) / normal_nodes)
              << " q_calls_per_total_node="
              << (static_cast<double>(profile.quiescence_calls) / all_nodes)
              << " q_calls_per_root="
              << (static_cast<double>(profile.quiescence_calls) / q_roots)
              << " q_in_check_calls=" << profile.quiescence_in_check_calls
              << " q_stand_pat_cutoffs=" << profile.quiescence_stand_pat_cutoffs
              << " q_stand_pat_cutoff_ms="
              << (static_cast<double>(profile.quiescence_stand_pat_cutoff_ns) /
                  1'000'000.0)
              << " q_stand_pat_setup_ms="
              << (static_cast<double>(profile.quiescence_stand_pat_setup_ns) /
                  1'000'000.0)
              << " q_stand_pat_in_check_ms="
              << (static_cast<double>(profile.quiescence_stand_pat_in_check_ns) /
                  1'000'000.0)
              << " q_stand_pat_static_score_ms="
              << (static_cast<double>(profile.quiescence_stand_pat_static_score_ns) /
                  1'000'000.0)
              << " q_stand_pat_cutoff_ns_per_call="
              << (profile.quiescence_stand_pat_cutoffs > 0
                  ? static_cast<double>(profile.quiescence_stand_pat_cutoff_ns) /
                        profile.quiescence_stand_pat_cutoffs
                  : 0.0)
              << " q_stand_pat_cutoff_rate="
              << (profile.quiescence_calls > 0
                  ? static_cast<double>(profile.quiescence_stand_pat_cutoffs) /
                        profile.quiescence_calls
                  : 0.0)
              << " q_max_ply_returns=" << profile.quiescence_max_ply_returns
              << " q_checkmates=" << profile.quiescence_checkmates
              << std::endl;
    std::cout << "info string quiescence_move_summary"
              << " tactical_generated=" << profile.quiescence_tactical_generated
              << " tactical_legal=" << profile.quiescence_tactical_legal
              << " tactical_searched=" << profile.quiescence_tactical_searched
              << " tactical_wasted=" << q_tactical_wasted
              << " tactical_waste_rate="
              << (profile.quiescence_tactical_generated > 0
                  ? static_cast<double>(q_tactical_wasted) /
                        profile.quiescence_tactical_generated
                  : 0.0)
              << " tactical_beta_cutoffs=" << profile.quiescence_tactical_beta_cutoffs
              << " tactical_no_moves=" << profile.quiescence_tactical_no_moves
              << " quiet_generated=" << profile.quiescence_quiet_generated
              << " quiet_legal=" << profile.quiescence_quiet_legal
              << " quiet_accepted=" << profile.quiescence_quiet_accepted
              << " quiet_searched=" << profile.quiescence_quiet_searched
              << " quiet_rejected=" << q_quiet_rejected
              << " quiet_reject_rate="
              << (profile.quiescence_quiet_generated > 0
                  ? static_cast<double>(q_quiet_rejected) /
                        profile.quiescence_quiet_generated
                  : 0.0)
              << " quiet_beta_cutoffs=" << profile.quiescence_quiet_beta_cutoffs
              << std::endl;
    std::cout << "info string normal_move_waste_summary"
              << " generated=" << profile.normal_generated_moves
              << " generated_quiet=" << profile.normal_generated_quiet_moves
              << " generated_drop=" << profile.normal_generated_drop_moves
              << " generated_capture=" << profile.normal_generated_capture_moves
              << " generated_promote=" << profile.normal_generated_promote_moves
              << " considered=" << profile.normal_considered_moves
              << " searched=" << profile.searched_moves
              << " illegal=" << profile.normal_illegal_moves
              << " unconsidered_after_cutoff="
              << profile.normal_unconsidered_after_cutoff
              << " unconsidered_quiet=" << profile.normal_unconsidered_quiet_moves
              << " unconsidered_drop=" << profile.normal_unconsidered_drop_moves
              << " unconsidered_capture=" << profile.normal_unconsidered_capture_moves
              << " unconsidered_promote=" << profile.normal_unconsidered_promote_moves
              << " unconsidered_rate="
              << (profile.normal_generated_moves > 0
                  ? static_cast<double>(profile.normal_unconsidered_after_cutoff) /
                        profile.normal_generated_moves
                  : 0.0)
              << " illegal_rate="
              << (profile.normal_considered_moves > 0
                  ? static_cast<double>(profile.normal_illegal_moves) /
                        profile.normal_considered_moves
                  : 0.0)
              << std::endl;
    std::cout << "info string normal_searched_waste_summary"
              << " searched=" << profile.searched_moves
              << " improving=" << profile.normal_searched_improving_moves
              << " cutoff=" << profile.normal_searched_cutoff_moves
              << " non_improving=" << profile.normal_searched_non_improving_moves
              << " non_improving_rate="
              << (profile.searched_moves > 0
                  ? static_cast<double>(profile.normal_searched_non_improving_moves) /
                        profile.searched_moves
                  : 0.0)
              << " non_improving_quiet=" << profile.normal_non_improving_quiet_moves
              << " non_improving_drop=" << profile.normal_non_improving_drop_moves
              << " non_improving_capture=" << profile.normal_non_improving_capture_moves
              << " non_improving_promote=" << profile.normal_non_improving_promote_moves
              << std::endl;
    std::cout << "info string pvs_summary"
              << " null_window_searches=" << profile.pvs_null_window_searches
              << " researches=" << profile.pvs_researches
              << " research_rate="
              << (profile.pvs_null_window_searches > 0
                  ? static_cast<double>(profile.pvs_researches) /
                        profile.pvs_null_window_searches
                  : 0.0)
              << std::endl;
    for (const std::string& move : profile.normal_unconsidered_samples) {
        std::cout << "info string normal_unconsidered_sample move=" << move << std::endl;
    }
    for (const std::string& move : profile.normal_illegal_samples) {
        std::cout << "info string normal_illegal_sample move=" << move << std::endl;
    }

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
                  << " improving_moves="
                  << profile.depth_searched_improving_moves[depth_bucket]
                  << " cutoff_moves="
                  << profile.depth_searched_cutoff_moves[depth_bucket]
                  << " non_improving_moves="
                  << profile.depth_searched_non_improving_moves[depth_bucket]
                  << " non_improving_rate="
                  << (searched_moves > 0
                      ? static_cast<double>(
                            profile.depth_searched_non_improving_moves[depth_bucket]
                        ) / searched_moves
                      : 0.0)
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
