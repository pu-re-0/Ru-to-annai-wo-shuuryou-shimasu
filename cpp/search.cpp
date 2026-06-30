#include "search.hpp"

#include <algorithm>
#include <chrono>

namespace ruto {
namespace {

constexpr int INF = 1'000'000'000;
constexpr int TIME_CHECK_INTERVAL = 2048;

}  // namespace

SearchResult Searcher::search(const Position& position, int depth, int time_limit_ms) {
    const auto started = std::chrono::steady_clock::now();
    const int max_depth = std::max(1, depth);
    timed_search_ = time_limit_ms > 0;
    stopped_ = false;
    time_check_countdown_ = TIME_CHECK_INTERVAL;
    if (timed_search_) {
        deadline_ = started + std::chrono::milliseconds(time_limit_ms);
    }

    SearchResult best_result;
    best_result.elapsed_ms = 1;
    int total_nodes = 0;
    for (int current_depth = 1; current_depth <= max_depth; ++current_depth) {
        if (should_stop()) {
            break;
        }

        SearchResult current = search_depth(position, current_depth);
        total_nodes += current.nodes;
        current.nodes = total_nodes;
        current.elapsed_ms = std::max(1, static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started
            ).count()
        ));
        if (stopped_) {
            break;
        }

        best_result = current;
    }

    if (best_result.bestmove == "resign") {
        SearchResult fallback = search_depth(position, 1);
        fallback.nodes += total_nodes;
        fallback.elapsed_ms = std::max(1, static_cast<int>(
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - started
            ).count()
        ));
        return fallback;
    }

    return best_result;
}

SearchResult Searcher::search_depth(const Position& position, int depth) {
    const int search_depth = std::max(1, depth);
    Position root = position;
    const auto moves = root.generate_legal_moves();

    SearchResult result;
    result.depth = search_depth;
    result.nodes = 0;

    if (moves.empty()) {
        result.score = score_for_side_to_move(position);
        result.elapsed_ms = 1;
        return result;
    }

    nodes_ = 0;
    int best_score = -INF;
    int alpha = -INF;
    const int beta = INF;

    result.bestmove = root.move_to_usi(moves.front());

    for (const auto& move : moves) {
        if (should_stop()) {
            break;
        }

        UndoState undo;
        if (!root.make_move(move, undo)) {
            continue;
        }

        const int score = -negamax(root, search_depth - 1, -beta, -alpha);
        root.unmake_move(move, undo);
        if (stopped_) {
            break;
        }
        if (score > best_score) {
            best_score = score;
            result.bestmove = root.move_to_usi(move);
        }

        if (score > alpha) {
            alpha = score;
        }
    }

    result.score = best_score;
    result.nodes = nodes_;
    return result;
}

int Searcher::negamax(Position& position, int depth, int alpha, int beta) {
    ++nodes_;
    if (should_stop()) {
        return 0;
    }

    if (depth <= 0) {
        return score_for_side_to_move(position);
    }

    const auto moves = position.generate_legal_moves();
    if (moves.empty()) {
        return score_for_side_to_move(position);
    }

    int best = -INF;
    for (const auto& move : moves) {
        if (should_stop()) {
            break;
        }

        UndoState undo;
        if (!position.make_move(move, undo)) {
            continue;
        }

        const int score = -negamax(position, depth - 1, -beta, -alpha);
        position.unmake_move(move, undo);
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
            break;
        }
    }

    return best;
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
