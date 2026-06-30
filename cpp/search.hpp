#pragma once

#include <chrono>
#include <string>

#include "position.hpp"

namespace ruto {

struct SearchResult {
    std::string bestmove = "resign";
    int score = 0;
    int depth = 1;
    int nodes = 0;
    int elapsed_ms = 1;
};

class Searcher {
public:
    SearchResult search(const Position& position, int depth, int time_limit_ms = 0);

private:
    int nodes_ = 0;
    int time_check_countdown_ = 0;
    bool timed_search_ = false;
    bool stopped_ = false;
    std::chrono::steady_clock::time_point deadline_{};

    int negamax(Position& position, int depth, int alpha, int beta);
    SearchResult search_depth(const Position& position, int depth);
    bool should_stop();
    int score_for_side_to_move(const Position& position) const;
};

}  // namespace ruto
