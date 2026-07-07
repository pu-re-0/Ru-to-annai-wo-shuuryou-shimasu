#include "search.hpp"

namespace ruto {

#ifdef RUTO_SEARCH_PROFILE
extern SearchProfile profile;
#endif

const Searcher::TranspositionEntry* Searcher::probe_tt(std::uint64_t key) const {
    // ハッシュの下位bitで表の場所を決め、keyが一致した時だけ同一局面として扱う。
    const TranspositionEntry& entry = tt_[key & (TranspositionTableSize - 1)];
    if (!entry.valid || entry.key != key) {
        return nullptr;
    }
    return &entry;
}

void Searcher::store_tt(std::uint64_t key, int depth, int score, TranspositionFlag flag,
                        const Move* best_move) {
    // 置換表は1マス1エントリ。より有用な深い情報をなるべく残す。
    TranspositionEntry& entry = tt_[key & (TranspositionTableSize - 1)];
    if (entry.valid) {
        const bool same_key = entry.key == key;
        const bool current_generation = entry.generation == tt_generation_;
        // 同じ世代の深い探索結果は浅い結果で上書きしない。
        if (same_key && current_generation && entry.depth > depth) {
            return;
        }
        if (!same_key && current_generation && entry.depth > depth) {
            return;
        }
        if (!same_key && !current_generation && entry.depth > depth + 2) {
            // 古い別局面でも、かなり深い情報なら少し保護する。
            return;
        }
    }
    entry.key = key;
    entry.depth = depth;
    entry.score = score;
    entry.flag = flag;
    entry.generation = tt_generation_;
    entry.valid = true;
    if (best_move != nullptr) {
        // best_moveは次回同じ局面を読んだ時の手順序付けに使う。
        entry.best_move = *best_move;
        entry.best_move_valid = true;
    } else {
        entry.best_move = Move{};
        entry.best_move_valid = false;
    }
#ifdef RUTO_SEARCH_PROFILE
    ++profile.tt_stores;
#endif
}

}  // namespace ruto
