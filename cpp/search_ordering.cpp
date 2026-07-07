#include "search.hpp"

#include <algorithm>

namespace ruto {

const Move* Searcher::killer_at(int ply, int slot) const {
    // 指定plyのkiller手が登録済みなら返す。範囲外や未登録なら使わない。
    if (ply < 0 || ply >= MaxSearchPly || slot < 0 || slot >= 2) {
        return nullptr;
    }
    if (!killer_valid_[ply][slot]) {
        return nullptr;
    }
    return &killers_[ply][slot];
}

void Searcher::store_killer(int ply, const Move& move) {
    // beta cutを起こした静かな手を、同じplyで優先するkiller手として保存する。
    if (ply < 0 || ply >= MaxSearchPly) {
        return;
    }
#ifdef RUTO_ORDERING_STATS
    count_killer_store();
#endif
    if (killer_valid_[ply][0] && same_move(killers_[ply][0], move)) {
        // 既に第1候補なら更新不要。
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
    // 新しいkillerを第1候補にし、古い第1候補を第2候補へ押し出す。
    killer_valid_[ply][1] = killer_valid_[ply][0];
    killers_[ply][0] = move;
    killer_valid_[ply][0] = true;
}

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
    // 捕獲でも成りでもない手を静かな手としてkiller/historyの対象にする。
    if (move.promote) {
        return false;
    }
    if (move.is_drop()) {
        return true;
    }
    return position.board_[move.to].type() == Empty;
}

}  // namespace ruto
