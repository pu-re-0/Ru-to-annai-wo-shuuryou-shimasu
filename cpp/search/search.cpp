#include "search.hpp"

#include "move_ordering.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>

namespace ruto {

namespace {

constexpr int INF = 1'000'000'000;
// 詰みは通常評価より十分大きい値にして、駒得より必ず優先されるようにする。
constexpr int MATE_SCORE = 100'000'000;
constexpr int TIME_CHECK_INTERVAL = 2048;

#ifdef RUTO_SEARCH_PROFILE
MoveList profiled_generate_legal_moves(Position& position) {
    // プロファイル有効時だけ合法手生成時間を計測するラッパー。
    const auto started = std::chrono::steady_clock::now();
    MoveList moves = position.generate_legal_moves();
    search_profile_data.generate_ns += profile_elapsed_ns(started);
    ++search_profile_data.generate_calls;
    return moves;
}

int profile_depth_bucket(int depth) {
    if (depth < 0) {
        return 0;
    }
    return std::min(depth, SearchProfileDepthBuckets - 1);
}

#endif

int elapsed_ms_since(std::chrono::steady_clock::time_point started) {
    // USI出力用に、0msにならない経過ミリ秒を返す。
    return std::max(1, static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started
        ).count()
    ));
}

}  // namespace

// 時間制限付き探索では、完了済みの最深結果を返す。
SearchResult Searcher::search(
    const Position& position,
    int depth,
    int time_limit_ms,
    const SearchInfoCallback& on_info
) {
    const auto started = std::chrono::steady_clock::now();
    const int max_depth = std::max(1, depth);
    // 探索ごとに時間管理とhistoryを初期化する。
    timed_search_ = time_limit_ms > 0;
    stopped_ = false;
    time_check_countdown_ = TIME_CHECK_INTERVAL;
    for (auto& side_history : history_) {
        for (auto& from_history : side_history) {
            from_history.fill(0);
        }
    }
    if (timed_search_) {
        deadline_ = started + std::chrono::milliseconds(time_limit_ms);
    }

    SearchResult best_result;
    best_result.elapsed_ms = 1;
    Move previous_best;
    bool has_previous_best = false;
    int total_nodes = 0;
    int total_qnodes = 0;
    for (int current_depth = 1; current_depth <= max_depth; ++current_depth) {
        // 反復深化。浅い探索の最善手を次の深さで優先して探索する。
        if (should_stop()) {
            break;
        }

        ++tt_generation_;
        // generationは置換表エントリの新旧判定に使う。0は未使用扱いを避ける。
        if (tt_generation_ == 0) {
            tt_generation_ = 1;
        }
        Move current_best;
        SearchResult current = search_depth(
            position,
            current_depth,
            has_previous_best ? &previous_best : nullptr,
            &current_best
        );
        total_nodes += current.nodes;
        total_qnodes += current.qnodes;
        current.nodes = total_nodes;
        current.qnodes = total_qnodes;
        current.total_nodes = current.nodes + current.qnodes;
        current.elapsed_ms = elapsed_ms_since(started);
        if (stopped_) {
            break;
        }

        best_result = current;
        if (best_result.bestmove != "resign") {
            previous_best = current_best;
            has_previous_best = true;
        }
        if (on_info) {
            on_info(best_result);
        }
    }

    if (best_result.bestmove == "resign") {
        // deadline超過後の再探索は即停止するため、緊急時は合法手を直接返す。
        SearchResult fallback;
        Position fallback_position = position;
        const MoveList legal_moves = fallback_position.generate_legal_moves();
        if (!legal_moves.empty()) {
            fallback.bestmove = fallback_position.move_to_usi(legal_moves.moves[0]);
            fallback.score = 0;
        } else {
            fallback.score = -MATE_SCORE;
        }
        fallback.nodes = total_nodes;
        fallback.qnodes = total_qnodes;
        fallback.total_nodes = total_nodes + total_qnodes;
        fallback.elapsed_ms = elapsed_ms_since(started);
        if (on_info) {
            on_info(fallback);
        }
        return fallback;
    }

    return best_result;
}

SearchResult Searcher::search_depth(const Position& position, int depth,
                                    const Move* preferred_move, Move* best_move) {
    // ルート局面を1手ずつ試し、最も評価の高い手をbestmoveにする。
    const int search_depth = std::max(1, depth);
    Position root = position;

    SearchResult result;
    result.depth = search_depth;
    result.nodes = 0;
    result.qnodes = 0;
    result.total_nodes = 0;

    nodes_ = 0;
    qnodes_ = 0;
    int best_score = -INF;
    int alpha = -INF;
    const int beta = INF;
    bool searched = false;

#ifdef RUTO_SEARCH_PROFILE
    const auto picker_started = std::chrono::steady_clock::now();
#endif
    const Move* root_preferred_move = preferred_move;
#ifdef RUTO_DISABLE_PREVIOUS_BEST_ORDERING
    root_preferred_move = nullptr;
#endif
    MovePicker picker(root, root_preferred_move, &history_);
#ifdef RUTO_SEARCH_PROFILE
    search_profile_data.picker_build_ns += profile_elapsed_ns(picker_started);
    ++search_profile_data.picker_builds;
#endif
    Move move;
    while (true) {
        // MovePickerが有望手から順に返すので、良い手ほど早く評価される。
#ifdef RUTO_SEARCH_PROFILE
        const auto next_started = std::chrono::steady_clock::now();
        const bool has_move = picker.next(move);
        search_profile_data.picker_next_ns += profile_elapsed_ns(next_started);
        ++search_profile_data.picker_next_calls;
#else
        const bool has_move = picker.next(move);
#endif
        if (!has_move) {
            break;
        }
        if (should_stop()) {
            break;
        }

        UndoState undo;
#ifdef RUTO_SEARCH_PROFILE
        const auto make_started = std::chrono::steady_clock::now();
        const bool made = root.make_move(move, undo);
        search_profile_data.make_ns += profile_elapsed_ns(make_started);
        ++search_profile_data.make_calls;
        if (!made) {
            ++search_profile_data.make_failed;
            continue;
        }
#else
        if (!root.make_move(move, undo)) {
            continue;
        }
#endif

        searched = true;
        int score = 0;
#ifdef RUTO_SEARCH_PROFILE
        if (search_depth == 1 && profiled_generate_legal_moves(root).empty()) {
#else
        if (search_depth == 1 && root.generate_legal_moves().empty()) {
#endif
            // 自分の手で相手の合法手がなくなれば詰みとして高評価。
            score = MATE_SCORE;
        } else {
            const bool child_in_check = move_gives_check_after_make(root, move);
            score = -negamax(root, search_depth - 1, -beta, -alpha, 1,
                             true, child_in_check);
        }
#ifdef RUTO_SEARCH_PROFILE
        const auto unmake_started = std::chrono::steady_clock::now();
        root.unmake_move(move, undo);
        search_profile_data.unmake_ns += profile_elapsed_ns(unmake_started);
        ++search_profile_data.unmake_calls;
#else
        root.unmake_move(move, undo);
#endif
        if (stopped_) {
            break;
        }
        if (score > best_score || result.bestmove == "resign") {
            best_score = score;
            result.bestmove = root.move_to_usi(move);
            if (best_move != nullptr) {
                *best_move = move;
            }
        }

        if (score > alpha) {
            alpha = score;
        }
    }

    if (!searched) {
        result.score = -MATE_SCORE;
        result.qnodes = qnodes_;
        result.total_nodes = result.nodes + result.qnodes;
        result.elapsed_ms = 1;
        return result;
    }

    result.score = best_score;
    result.nodes = nodes_;
    result.qnodes = qnodes_;
    result.total_nodes = result.nodes + result.qnodes;
    return result;
}

#ifdef RUTO_SEARCH_PROFILE
void Searcher::profile_count_non_improving_kind(const Position& position, const Move& move) {
    if (move.is_drop()) {
        ++search_profile_data.normal_non_improving_drop_moves;
        return;
    }
    if (move.promote) {
        ++search_profile_data.normal_non_improving_promote_moves;
        return;
    }
    if (move.to >= 0 && move.to < 81 && position.board_[move.to].type() != Empty) {
        ++search_profile_data.normal_non_improving_capture_moves;
        return;
    }
    ++search_profile_data.normal_non_improving_quiet_moves;
}

void Searcher::profile_count_searched_move_outcome(
    const Position& position,
    const Move& move,
    int score,
    int old_alpha,
    int beta,
    int depth_bucket
) {
    // A searched move is "non-improving" when it neither raises alpha nor
    // causes a beta cutoff. These are the read-but-unhelpful moves for tuning.
    if (score >= beta) {
        ++search_profile_data.normal_searched_cutoff_moves;
        ++search_profile_data.depth_searched_cutoff_moves[depth_bucket];
    } else if (score > old_alpha) {
        ++search_profile_data.normal_searched_improving_moves;
        ++search_profile_data.depth_searched_improving_moves[depth_bucket];
    } else {
        ++search_profile_data.normal_searched_non_improving_moves;
        ++search_profile_data.depth_searched_non_improving_moves[depth_bucket];
        profile_count_non_improving_kind(position, move);
    }
}
#endif

int Searcher::negamax(Position& position, int depth, int alpha, int beta, int ply,
                      bool in_check_known, bool in_check) {
    // negamaxは「手番側から見た最大化問題」に統一したalpha-beta探索。
    ++nodes_;
#ifdef RUTO_SEARCH_PROFILE
    ++search_profile_data.negamax_calls;
    const int depth_bucket = profile_depth_bucket(depth);
    ++search_profile_data.depth_nodes[depth_bucket];
#endif
    if (should_stop()) {
        return 0;
    }

    if (depth <= 0) {
#ifdef RUTO_DISABLE_QUIESCENCE
#ifdef RUTO_SEARCH_PROFILE
        ++search_profile_data.leaf_nodes;
#endif
        return score_for_side_to_move(position);
#else
#ifdef RUTO_SEARCH_PROFILE
        const auto quiescence_started = std::chrono::steady_clock::now();
        const int score = quiescence(position, alpha, beta, ply, in_check_known, in_check);
        search_profile_data.quiescence_root_ns += profile_elapsed_ns(quiescence_started);
        ++search_profile_data.quiescence_root_calls;
        return score;
#else
        return quiescence(position, alpha, beta, ply, in_check_known, in_check);
#endif
#endif
    }

    const int original_alpha = alpha;
    const std::uint64_t tt_key = hash_position(position);
    // 置換表に十分深い結果があれば、そのまま使うか探索順序のヒントにする。
    const TranspositionEntry* tt_entry = probe_tt(tt_key);
    const Move* tt_move = nullptr;
#ifdef RUTO_SEARCH_PROFILE
    ++search_profile_data.tt_probes;
#endif
    if (tt_entry != nullptr) {
#ifdef RUTO_SEARCH_PROFILE
        ++search_profile_data.tt_hits;
#endif
        if (tt_entry->best_move_valid) {
#ifndef RUTO_DISABLE_TT_BEST_MOVE_ORDERING
            tt_move = &tt_entry->best_move;
#endif
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.tt_best_move_uses;
#endif
        }
        if (tt_entry->depth >= depth) {
            if (tt_entry->flag == TTExact ||
                (tt_entry->flag == TTLowerBound && tt_entry->score >= beta) ||
                (tt_entry->flag == TTUpperBound && tt_entry->score <= alpha)) {
#ifdef RUTO_SEARCH_PROFILE
                ++search_profile_data.tt_cutoffs;
#endif
                return tt_entry->score;
            }
        }
    }

#ifdef RUTO_SEARCH_PROFILE
    ++search_profile_data.interior_nodes;
#endif
    int best = -INF;
    Move best_move;
    bool has_best_move = false;
    bool searched = false;
    int searched_moves = 0;
    const bool use_quiet_ordering = depth > 1;
    const Move* excluded_move = nullptr;
#ifndef RUTO_DISABLE_HISTORY_ORDERING
    // quiet cutoff時に、それより先に読んで失敗したquiet手だけを減点する。
    std::vector<Move> failed_quiet_moves;
#endif
    if (tt_move != nullptr) {
        // TT手は最優先で1手だけ試す。beta cutできればMovePicker構築と全疑似合法手生成を避けられる。
        const Position::KingSafety safety = position.king_safety(position.side_to_move());
        const bool legal = safety.in_check
            ? position.is_legal_candidate(*tt_move, true)
            : position.is_legal_candidate_fast(*tt_move, true, safety.pinned);
        if (legal) {
            UndoState undo;
#ifdef RUTO_SEARCH_PROFILE
            const auto make_started = std::chrono::steady_clock::now();
            const bool made = position.make_move(*tt_move, undo);
            search_profile_data.make_ns += profile_elapsed_ns(make_started);
            ++search_profile_data.make_calls;
            if (!made) {
                ++search_profile_data.make_failed;
            }
#else
            const bool made = position.make_move(*tt_move, undo);
#endif
            if (made) {
                const int alpha_before_search = alpha;
                ++searched_moves;
                searched = true;
                const bool child_in_check = move_gives_check_after_make(position, *tt_move);
                const int score = -negamax(position, depth - 1, -beta, -alpha, ply + 1,
                                           true, child_in_check);
#ifdef RUTO_SEARCH_PROFILE
                const auto unmake_started = std::chrono::steady_clock::now();
                position.unmake_move(*tt_move, undo);
                search_profile_data.unmake_ns += profile_elapsed_ns(unmake_started);
                ++search_profile_data.unmake_calls;
#else
                position.unmake_move(*tt_move, undo);
#endif
                excluded_move = tt_move;
                if (stopped_) {
                    return 0;
                }
                best = score;
                best_move = *tt_move;
                has_best_move = true;
#ifdef RUTO_SEARCH_PROFILE
                profile_count_searched_move_outcome(
                    position, *tt_move, score, alpha, beta, depth_bucket
                );
#endif
                if (score > alpha) {
                    alpha = score;
                }
                if (alpha >= beta) {
#ifdef RUTO_SEARCH_PROFILE
                    ++search_profile_data.beta_cutoffs;
                    ++search_profile_data.depth_beta_cutoffs[depth_bucket];
                    ++search_profile_data.first_move_beta_cutoffs;
                    ++search_profile_data.depth_first_move_beta_cutoffs[depth_bucket];
                    search_profile_data.searched_moves += searched_moves;
                    search_profile_data.depth_searched_moves[depth_bucket] += searched_moves;
#endif
                    if (is_quiet_move(position, *tt_move)) {
#ifndef RUTO_DISABLE_HISTORY_ORDERING
                        update_history(position, *tt_move, depth * depth);
#endif
                    }
                    store_tt(tt_key, depth, best, TTLowerBound, &best_move);
                    return best;
                }
#ifndef RUTO_DISABLE_HISTORY_ORDERING
                if (score <= alpha_before_search && is_quiet_move(position, *tt_move)) {
                    failed_quiet_moves.push_back(*tt_move);
                }
#endif
            }
        }
    }
#ifdef RUTO_SEARCH_PROFILE
    const auto picker_started = std::chrono::steady_clock::now();
#endif
    MovePicker picker(
        position,
        excluded_move == nullptr ? tt_move : nullptr,
        use_quiet_ordering ? &history_ : nullptr,
        true,
        excluded_move
    );
#ifdef RUTO_SEARCH_PROFILE
    search_profile_data.picker_build_ns += profile_elapsed_ns(picker_started);
    ++search_profile_data.picker_builds;
#endif
    Move move;
    while (true) {
        // 各候補手を1手進め、相手番の評価を符号反転して受け取る。
#ifdef RUTO_SEARCH_PROFILE
        const auto next_started = std::chrono::steady_clock::now();
        const bool has_move = picker.next(move);
        search_profile_data.picker_next_ns += profile_elapsed_ns(next_started);
        ++search_profile_data.picker_next_calls;
#else
        const bool has_move = picker.next(move);
#endif
        if (!has_move) {
            break;
        }
        if (should_stop()) {
            break;
        }

        UndoState undo;
#ifdef RUTO_SEARCH_PROFILE
        const auto make_started = std::chrono::steady_clock::now();
        const bool made = position.make_move(move, undo);
        search_profile_data.make_ns += profile_elapsed_ns(make_started);
        ++search_profile_data.make_calls;
        if (!made) {
            ++search_profile_data.make_failed;
            continue;
        }
#else
        if (!position.make_move(move, undo)) {
            continue;
        }
#endif

        const int alpha_before_search = alpha;
        ++searched_moves;
        searched = true;
        const bool child_in_check = move_gives_check_after_make(position, move);
        int score;
#ifdef RUTO_DISABLE_PVS
        score = -negamax(position, depth - 1, -beta, -alpha, ply + 1,
                         true, child_in_check);
#else
        if (searched_moves == 1) {
            score = -negamax(position, depth - 1, -beta, -alpha, ply + 1,
                             true, child_in_check);
        } else {
            // 2手目以降はalphaを超える可能性だけを先に安く確認する。
#ifdef RUTO_SEARCH_PROFILE
            ++search_profile_data.pvs_null_window_searches;
#endif
            score = -negamax(position, depth - 1, -alpha - 1, -alpha, ply + 1,
                             true, child_in_check);
            if (!stopped_ && score > alpha && score < beta) {
#ifdef RUTO_SEARCH_PROFILE
                ++search_profile_data.pvs_researches;
#endif
                score = -negamax(position, depth - 1, -beta, -alpha, ply + 1,
                                 true, child_in_check);
            }
        }
#endif
#ifdef RUTO_SEARCH_PROFILE
        const auto unmake_started = std::chrono::steady_clock::now();
        position.unmake_move(move, undo);
        search_profile_data.unmake_ns += profile_elapsed_ns(unmake_started);
        ++search_profile_data.unmake_calls;
#else
        position.unmake_move(move, undo);
#endif
        if (stopped_) {
            break;
        }
        if (score > best) {
            best = score;
            best_move = move;
            has_best_move = true;
        }
#ifdef RUTO_SEARCH_PROFILE
        profile_count_searched_move_outcome(
            position, move, score, alpha, beta, depth_bucket
        );
#endif
        if (score > alpha) {
            alpha = score;
        }
        if (alpha >= beta) {
            // beta以上なら相手はこの局面を選ばないため、残りの手は読まない。
#ifdef RUTO_SEARCH_PROFILE
            picker.profile_count_unconsidered_after_cutoff(position);
            ++search_profile_data.beta_cutoffs;
            ++search_profile_data.depth_beta_cutoffs[depth_bucket];
            if (searched_moves == 1) {
                ++search_profile_data.first_move_beta_cutoffs;
                ++search_profile_data.depth_first_move_beta_cutoffs[depth_bucket];
            }
#endif
            if (is_quiet_move(position, move)) {
                // 枝刈りを起こした静かな手は、今後も先に試す価値がある。
#ifndef RUTO_DISABLE_HISTORY_ORDERING
                const int bonus = depth * depth;
                for (const Move& failed_move : failed_quiet_moves) {
                    update_history(position, failed_move, -depth);
                }
                update_history(position, move, bonus);
#endif
            }
            break;
        }
#ifndef RUTO_DISABLE_HISTORY_ORDERING
        if (score <= alpha_before_search && is_quiet_move(position, move)) {
            failed_quiet_moves.push_back(move);
        }
#endif
    }

#ifdef RUTO_SEARCH_PROFILE
    search_profile_data.searched_moves += searched_moves;
    search_profile_data.depth_searched_moves[depth_bucket] += searched_moves;
#endif
    if (!searched) {
        // 合法手がない局面は詰みとして負け評価。
#ifdef RUTO_SEARCH_PROFILE
        if (!stopped_) {
            ++search_profile_data.no_legal_nodes;
            ++search_profile_data.depth_no_legal_nodes[depth_bucket];
        }
#endif
        if (stopped_) {
            return 0;
        }
        store_tt(tt_key, depth, -MATE_SCORE, TTExact, nullptr);
        return -MATE_SCORE;
    }

    TranspositionFlag flag = TTExact;
    // 探索結果がalpha/beta境界で切られていれば境界値として保存する。
    if (best <= original_alpha) {
        flag = TTUpperBound;
    } else if (best >= beta) {
        flag = TTLowerBound;
    }
    store_tt(tt_key, depth, best, flag, has_best_move ? &best_move : nullptr);
    return best;
}

std::uint64_t Searcher::hash_position(const Position& position) const {
    return position.hash_key_;
}

bool Searcher::should_stop() {
    // 毎ノード時刻を見ると遅いので、一定ノードごとに時間切れを確認する。
    if (!timed_search_ || stopped_) {
        return stopped_;
    }
    --time_check_countdown_;
    if (time_check_countdown_ > 0) {
        return false;
    }
    time_check_countdown_ = TIME_CHECK_INTERVAL;
    stopped_ = std::chrono::steady_clock::now() >= deadline_;
    return stopped_;
}

bool Searcher::move_gives_check_after_make(const Position& position, const Move& move) const {
    // make_move後の局面で、直前の手が相手玉へ直接王手または空き王手をかけたかを見る。
    const Color defender = position.side_to_move();
    const Color attacker = defender == Black ? White : Black;
    const int king = position.king_square(defender);
    if (king < 0 || move.to < 0 || move.to >= 81) {
        return false;
    }

    const Piece moved = position.board_[move.to];
    if (moved.type() != Empty && moved.color() == attacker &&
        position.attacks_square_from(move.to, moved, king)) {
        return true;
    }
    if (move.is_drop() || move.from < 0 || move.from >= 81) {
        return false;
    }

    const int king_file = king % 9;
    const int king_rank = king / 9;
    const int from_file = move.from % 9;
    const int from_rank = move.from / 9;
    const int file_delta = from_file - king_file;
    const int rank_delta = from_rank - king_rank;
    if (!(file_delta == 0 || rank_delta == 0 || std::abs(file_delta) == std::abs(rank_delta))) {
        return false;
    }

    const int step_file = (file_delta > 0) - (file_delta < 0);
    const int step_rank = (rank_delta > 0) - (rank_delta < 0);
    int file = king_file + step_file;
    int rank = king_rank + step_rank;
    while (position.is_inside(file, rank)) {
        const int square = rank * 9 + file;
        const Piece piece = position.board_[square];
        if (piece.type() != Empty) {
            return piece.color() == attacker &&
                   position.is_pin_slider(piece.type(), attacker, step_file, step_rank);
        }
        file += step_file;
        rank += step_rank;
    }
    return false;
}

int Searcher::score_for_side_to_move(const Position& position) const {
    // material_scoreは先手視点なので、後手番では符号を反転する。
    const int material = position.material_score();
    return position.side_to_move() == Black ? material : -material;
}

}  // namespace ruto
