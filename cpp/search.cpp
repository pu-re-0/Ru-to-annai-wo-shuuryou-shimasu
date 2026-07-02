#include "search.hpp"

#include "move_ordering.hpp"

#include <algorithm>
#include <chrono>

namespace ruto {
namespace {

constexpr int INF = 1'000'000'000;
constexpr int MATE_SCORE = 100'000'000;
constexpr int TIME_CHECK_INTERVAL = 2048;

#ifdef RUTO_SEARCH_PROFILE
SearchProfile profile;

long long ns_since(std::chrono::steady_clock::time_point started) {
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now() - started
    ).count();
}

MoveList profiled_generate_legal_moves(Position& position) {
    const auto started = std::chrono::steady_clock::now();
    MoveList moves = position.generate_legal_moves();
    profile.generate_ns += ns_since(started);
    ++profile.generate_calls;
    return moves;
}
#endif

int elapsed_ms_since(std::chrono::steady_clock::time_point started) {
    return std::max(1, static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - started
        ).count()
    ));
}

}  // namespace

#ifdef RUTO_SEARCH_PROFILE
void reset_search_profile() {
    profile = SearchProfile{};
}

const SearchProfile& search_profile() {
    return profile;
}
#endif

// 時間制限付き探索では、完了済みの最深結果を返す。
SearchResult Searcher::search(
    const Position& position,
    int depth,
    int time_limit_ms,
    const SearchInfoCallback& on_info
) {
    const auto started = std::chrono::steady_clock::now();
    const int max_depth = std::max(1, depth);
    timed_search_ = time_limit_ms > 0;
    stopped_ = false;
    time_check_countdown_ = TIME_CHECK_INTERVAL;
    for (auto& slots : killer_valid_) {
        slots.fill(false);
    }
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
    for (int current_depth = 1; current_depth <= max_depth; ++current_depth) {
        if (should_stop()) {
            break;
        }

        Move current_best;
        SearchResult current = search_depth(
            position,
            current_depth,
            has_previous_best ? &previous_best : nullptr,
            &current_best
        );
        total_nodes += current.nodes;
        current.nodes = total_nodes;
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
        Move fallback_best;
        SearchResult fallback = search_depth(position, 1, nullptr, &fallback_best);
        fallback.nodes += total_nodes;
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
    const int search_depth = std::max(1, depth);
    Position root = position;
#ifdef RUTO_SEARCH_PROFILE
    MoveList moves = profiled_generate_legal_moves(root);
#else
    MoveList moves = root.generate_legal_moves();
#endif

    SearchResult result;
    result.depth = search_depth;
    result.nodes = 0;

    if (moves.empty()) {
        result.score = -MATE_SCORE;
        result.elapsed_ms = 1;
        return result;
    }

    nodes_ = 0;
    int best_score = -INF;
    int alpha = -INF;
    const int beta = INF;

    result.bestmove = root.move_to_usi(moves.front());
    if (best_move != nullptr) {
        *best_move = moves.front();
    }

#ifdef RUTO_SEARCH_PROFILE
    const auto picker_started = std::chrono::steady_clock::now();
#endif
    MovePicker picker(root, moves, preferred_move, nullptr, nullptr, &history_);
#ifdef RUTO_SEARCH_PROFILE
    profile.picker_build_ns += ns_since(picker_started);
    ++profile.picker_builds;
#endif
    Move move;
    while (true) {
#ifdef RUTO_SEARCH_PROFILE
        const auto next_started = std::chrono::steady_clock::now();
        const bool has_move = picker.next(move);
        profile.picker_next_ns += ns_since(next_started);
        ++profile.picker_next_calls;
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
        profile.make_ns += ns_since(make_started);
        ++profile.make_calls;
        if (!made) {
            ++profile.make_failed;
            continue;
        }
#else
        if (!root.make_move(move, undo)) {
            continue;
        }
#endif

        int score = 0;
#ifdef RUTO_SEARCH_PROFILE
        if (search_depth == 1 && profiled_generate_legal_moves(root).empty()) {
#else
        if (search_depth == 1 && root.generate_legal_moves().empty()) {
#endif
            score = MATE_SCORE;
        } else {
            score = -negamax(root, search_depth - 1, -beta, -alpha, 1);
        }
#ifdef RUTO_SEARCH_PROFILE
        const auto unmake_started = std::chrono::steady_clock::now();
        root.unmake_move(move, undo);
        profile.unmake_ns += ns_since(unmake_started);
        ++profile.unmake_calls;
#else
        root.unmake_move(move, undo);
#endif
        if (stopped_) {
            break;
        }
        if (score > best_score) {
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

    result.score = best_score;
    result.nodes = nodes_;
    return result;
}

int Searcher::negamax(Position& position, int depth, int alpha, int beta, int ply) {
    ++nodes_;
    if (should_stop()) {
        return 0;
    }

    if (depth <= 0) {
        return score_for_side_to_move(position);
    }

#ifdef RUTO_SEARCH_PROFILE
    const MoveList moves = profiled_generate_legal_moves(position);
#else
    const auto moves = position.generate_legal_moves();
#endif
    if (moves.empty()) {
        return -MATE_SCORE;
    }

    int best = -INF;
    const bool use_quiet_ordering = depth > 1;
#ifdef RUTO_SEARCH_PROFILE
    const auto picker_started = std::chrono::steady_clock::now();
#endif
    MovePicker picker(
        position,
        moves,
        nullptr,
        use_quiet_ordering ? killer_at(ply, 0) : nullptr,
        use_quiet_ordering ? killer_at(ply, 1) : nullptr,
        use_quiet_ordering ? &history_ : nullptr
    );
#ifdef RUTO_SEARCH_PROFILE
    profile.picker_build_ns += ns_since(picker_started);
    ++profile.picker_builds;
#endif
    Move move;
    while (true) {
#ifdef RUTO_SEARCH_PROFILE
        const auto next_started = std::chrono::steady_clock::now();
        const bool has_move = picker.next(move);
        profile.picker_next_ns += ns_since(next_started);
        ++profile.picker_next_calls;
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
        profile.make_ns += ns_since(make_started);
        ++profile.make_calls;
        if (!made) {
            ++profile.make_failed;
            continue;
        }
#else
        if (!position.make_move(move, undo)) {
            continue;
        }
#endif

        const int score = -negamax(position, depth - 1, -beta, -alpha, ply + 1);
#ifdef RUTO_SEARCH_PROFILE
        const auto unmake_started = std::chrono::steady_clock::now();
        position.unmake_move(move, undo);
        profile.unmake_ns += ns_since(unmake_started);
        ++profile.unmake_calls;
#else
        position.unmake_move(move, undo);
#endif
        if (stopped_) {
            break;
        }
        if (score > best) {
            best = score;
        }
        if (score > alpha) {
            alpha = score;
        }
        if (alpha >= beta) {
            if (is_quiet_move(position, move)) {
#ifndef RUTO_DISABLE_KILLER_ORDERING
                store_killer(ply, move);
#endif
#ifndef RUTO_DISABLE_HISTORY_ORDERING
                update_history(position, move, depth);
#endif
            }
            break;
        }
    }

    return best;
}

const Move* Searcher::killer_at(int ply, int slot) const {
    if (ply < 0 || ply >= MaxSearchPly || slot < 0 || slot >= 2) {
        return nullptr;
    }
    if (!killer_valid_[ply][slot]) {
        return nullptr;
    }
    return &killers_[ply][slot];
}

void Searcher::store_killer(int ply, const Move& move) {
    if (ply < 0 || ply >= MaxSearchPly) {
        return;
    }
#ifdef RUTO_ORDERING_STATS
    count_killer_store();
#endif
    if (killer_valid_[ply][0] && same_move(killers_[ply][0], move)) {
        return;
    }
    if (killer_valid_[ply][1] && same_move(killers_[ply][1], move)) {
        killers_[ply][1] = killers_[ply][0];
        killers_[ply][0] = move;
        killer_valid_[ply][0] = true;
        killer_valid_[ply][1] = true;
        return;
    }

    killers_[ply][1] = killers_[ply][0];
    killer_valid_[ply][1] = killer_valid_[ply][0];
    killers_[ply][0] = move;
    killer_valid_[ply][0] = true;
}

void Searcher::update_history(const Position& position, const Move& move, int depth) {
#ifdef RUTO_ORDERING_STATS
    count_history_update();
#endif
    const int side = static_cast<int>(position.side_to_move());
    const int from = history_from_index(move);
    int& value = history_[side][from][move.to];
    value = std::min(50'000, value + depth * depth);
}

bool Searcher::is_quiet_move(const Position& position, const Move& move) const {
    if (move.promote) {
        return false;
    }
    if (move.is_drop()) {
        return true;
    }
    return position.board_[move.to].type() == Empty;
}

bool Searcher::should_stop() {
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

int Searcher::score_for_side_to_move(const Position& position) const {
    const int material = position.material_score();
    return position.side_to_move() == Black ? material : -material;
}

}  // namespace ruto
