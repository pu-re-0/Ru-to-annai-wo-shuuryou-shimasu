#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#include "position.hpp"
#include "search.hpp"

namespace {

// USIの"go depth 4"や"go movetime 1000"から数値引数を取り出す。
int parse_positive_int_after(const std::vector<std::string>& tokens,
                             const std::string& key,
                             int default_value) {
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (tokens[i] == key) {
            try {
                return std::max(1, std::stoi(tokens[i + 1]));
            } catch (...) {
                return default_value;
            }
        }
    }
    return default_value;
}

int parse_depth(const std::vector<std::string>& tokens) {
    return parse_positive_int_after(tokens, "depth", 1);
}

int parse_movetime_ms(const std::vector<std::string>& tokens) {
    return parse_positive_int_after(tokens, "movetime", 0);
}

void print_info(const ruto::SearchResult& result) {
    // 将棋GUIが読めるUSI形式のinfo行として探索途中経過を出す。
    std::cout << "info depth " << result.depth
              << " score cp " << result.score
              << " nodes " << result.nodes
              << " time " << result.elapsed_ms
              << " pv " << result.bestmove << std::endl;
}

void print_search_result(const ruto::Position& position, int depth, int movetime_ms) {
    ruto::Searcher searcher;
    // 探索中の各反復深化結果はコールバックでinfo行として表示する。
    const ruto::SearchResult result = searcher.search(
        position,
        depth,
        movetime_ms,
        [](const ruto::SearchResult& info) {
            print_info(info);
        }
    );

    std::cout << "bestmove " << result.bestmove << std::endl;
}

#ifdef RUTO_ORDERING_STATS
void print_ordering_stats(const ruto::OrderingStats& stats, int nodes) {
    // 手順序付けの各ヒューリスティックがどれだけ当たったかを出力する。
    const double node_base = nodes > 0 ? static_cast<double>(nodes) : 1.0;
    const double score_base = stats.score_calls > 0 ? static_cast<double>(stats.score_calls) : 1.0;
    std::cout << "info string ordering_stats"
              << " nodes=" << nodes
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

void print_ordering_profile(const ruto::Position& position, int depth) {
    ruto::reset_ordering_stats();
    ruto::Searcher searcher;
    const ruto::SearchResult result = searcher.search(position, depth, 0);
    print_info(result);
    std::cout << "bestmove " << result.bestmove << std::endl;
    print_ordering_stats(ruto::ordering_stats(), result.nodes);
}
#endif

#ifdef RUTO_SEARCH_PROFILE
void print_profile_item(const std::string& name, long long calls, long long ns, int nodes) {
    // 処理単位ごとの呼び出し回数と平均時間をUSIのinfo stringで出す。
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

void print_search_profile(const ruto::Position& position, int depth) {
    ruto::reset_search_profile();
    ruto::reset_movegen_profile();
    ruto::Searcher searcher;
    const ruto::SearchResult result = searcher.search(position, depth, 0);
    print_info(result);
    std::cout << "bestmove " << result.bestmove << std::endl;

    const ruto::SearchProfile& profile = ruto::search_profile();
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

    const ruto::MovegenProfile& movegen = ruto::movegen_profile();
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

    for (int depth_bucket = 0; depth_bucket < ruto::SearchProfileDepthBuckets; ++depth_bucket) {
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

}  // namespace

int main() {
    ruto::Position position;
    std::string line;

    // 標準入力からUSIコマンドを1行ずつ受け取り、GUIと対話する。
    while (std::getline(std::cin, line)) {
        if (line == "quit") {
            break;
        }

        if (line == "isready") {
            std::cout << "readyok" << std::endl;
            continue;
        }

        if (line == "usi") {
            // エンジン名と作者名を返し、USI初期化完了を通知する。
            std::cout << "id name Ru-to Cpp Search Prototype" << '\n';
            std::cout << "id author pure" << '\n';
            std::cout << "usiok" << std::endl;
            continue;
        }

        if (line.rfind("position", 0) == 0) {
            // "position startpos moves ..." または "position sfen ..." を盤面へ反映する。
            const std::string command = line.substr(std::string("position ").size());
            if (!position.set_position_command(command)) {
                std::cout << "info string invalid position" << std::endl;
            }
            continue;
        }

        if (line.rfind("setoption", 0) == 0) {
            continue;
        }

        if (line == "debug eval") {
            std::cout << "info string eval " << position.material_score() << std::endl;
            continue;
        }

        if (line == "debug moves") {
            // 現局面の合法手をUSI表記で列挙し、手生成の確認に使う。
            const auto moves = position.generate_legal_moves();
            std::cout << "info string moves " << moves.size();
            for (const auto& move : moves) {
                std::cout << ' ' << position.move_to_usi(move);
            }
            std::cout << std::endl;
            continue;
        }

#ifdef RUTO_ORDERING_STATS
        if (line.rfind("debug ordering", 0) == 0) {
            const auto tokens = ruto::split_tokens(line);
            const int depth = parse_depth(tokens);
            print_ordering_profile(position, depth);
            continue;
        }
#endif

#ifdef RUTO_SEARCH_PROFILE
        if (line.rfind("debug searchprofile", 0) == 0) {
            const auto tokens = ruto::split_tokens(line);
            const int depth = parse_depth(tokens);
            print_search_profile(position, depth);
            continue;
        }
#endif

        if (line.rfind("go", 0) == 0) {
            // GUIから探索開始を要求されたら、指定深さまたは指定時間で探索する。
            const auto tokens = ruto::split_tokens(line);
            const int depth = parse_depth(tokens);
            const int movetime_ms = parse_movetime_ms(tokens);
            print_search_result(position, depth, movetime_ms);
            continue;
        }

        std::cout << "info string unsupported command: " << line << std::endl;
    }

    return 0;
}
