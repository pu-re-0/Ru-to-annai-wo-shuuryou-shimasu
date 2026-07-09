#include "search.hpp"

#include <algorithm>

namespace ruto {

void Searcher::update_history(const Position& position, const Move& move, int depth) {
    // 深い探索で枝刈りした静かな手ほどhistory値を大きく増やす。
#ifdef RUTO_ORDERING_STATS
    count_history_update();
#endif
    const int side = static_cast<int>(position.side_to_move());
    const int from = history_from_index(move);
    int& value = history_[side][from][move.to];
    value = std::min(50'000, value + depth * depth);
}

bool Searcher::is_quiet_move(const Position& position, const Move& move) const {
    // 捕獲でも成りでもない手を静かな手としてhistoryの対象にする。
    if (move.promote) {
        return false;
    }
    if (move.is_drop()) {
        return true;
    }
    return position.board_[move.to].type() == Empty;
}

}  // namespace ruto
