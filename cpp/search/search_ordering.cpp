#include "search.hpp"

#include <algorithm>

namespace ruto {

void Searcher::update_history(const Position& position, const Move& move, int bonus) {
    // cutoff手は加点し、それより先に失敗したquiet手は同じ尺度で減点する。
#ifdef RUTO_ORDERING_STATS
    count_history_update();
#endif
    const int side = static_cast<int>(position.side_to_move());
    const int from = history_from_index(move);
    int& value = history_[side][from][move.to];
    value = std::clamp(value + bonus, 0, 50'000);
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
