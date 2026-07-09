#include "search.hpp"

#include "position_common.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace ruto {

namespace {

int chebyshev_distance(int left, int right) {
    const int left_file = left % 9;
    const int left_rank = left / 9;
    const int right_file = right % 9;
    const int right_rank = right / 9;
    return std::max(std::abs(left_file - right_file), std::abs(left_rank - right_rank));
}

bool is_slider_for_line(PieceType type, Color attacker, int file_delta, int rank_delta) {
    const bool diagonal = file_delta != 0 && rank_delta != 0;
    if (diagonal) {
        return type == Bishop || type == PromBishop;
    }
    if (type == Rook || type == PromRook) {
        return true;
    }
    const int forward = attacker == Black ? -1 : 1;
    return file_delta == 0 && rank_delta == -forward && type == Lance;
}

}  // namespace

int Searcher::static_score_for_side_to_move(const Position& position) const {
    return score_for_side_to_move(position);
}

int Searcher::king_stability(const Position& position, Color defender) const {
    // W(K)は玉2マス圏、逃走候補、主要ライン上の遮断点だけに限定する。
    const int king = position.king_square(defender);
    if (king < 0) {
        return 4;
    }

    std::array<bool, 81> candidate{};
    const int king_file = king % 9;
    const int king_rank = king / 9;
    for (int rank_delta = -2; rank_delta <= 2; ++rank_delta) {
        for (int file_delta = -2; file_delta <= 2; ++file_delta) {
            const int file = king_file + file_delta;
            const int rank = king_rank + rank_delta;
            if (position.is_inside(file, rank)) {
                candidate[rank * 9 + file] = true;
            }
        }
    }

    const int directions[][2] = {
        {-1, -1}, {-1, 0}, {-1, 1},
        {0, -1}, {0, 1},
        {1, -1}, {1, 0}, {1, 1},
    };
    for (const auto& direction : directions) {
        int blockers = 0;
        int file = king_file + direction[0];
        int rank = king_rank + direction[1];
        while (position.is_inside(file, rank)) {
            const int square = rank * 9 + file;
            const Piece piece = position.board_[square];
            if (piece.type() != Empty) {
                if (piece.color() == defender) {
                    candidate[square] = true;
                    ++blockers;
                    if (blockers > 2) {
                        break;
                    }
                } else {
                    if (is_slider_for_line(piece.type(), piece.color(),
                                           direction[0], direction[1])) {
                        candidate[square] = true;
                    }
                    break;
                }
            }
            file += direction[0];
            rank += direction[1];
        }
    }

    int best = 4;
    for (int square = 0; square < 81; ++square) {
        if (candidate[square]) {
            best = std::min(best, vital_square_cost(position, defender, square));
        }
    }
    return best;
}

int Searcher::vital_square_cost(const Position& position, Color defender, int square) const {
    const Color attacker = opposite(defender);
    const int enemy_attacks = attack_count(position, square, attacker);
    const int defender_attacks = attack_count(position, square, defender);
    if (enemy_attacks > defender_attacks || (square == position.king_square(defender) &&
                                             enemy_attacks > 0)) {
        return 0;
    }
    if (enemy_attacks > 0) {
        return 1;
    }

    const Piece target = position.board_[square];
    if (target.type() == Empty && has_any_drop_to_square(position, attacker, square)) {
        return 1;
    }
    if (can_add_attack_in_one(position, attacker, square)) {
        return 1;
    }
    if (target.type() != Empty && target.color() == defender &&
        attack_count(position, square, attacker) > 0) {
        return 2;
    }

    const int line_cost = line_open_cost(position, defender, square);
    if (line_cost < 4) {
        return line_cost;
    }
    if (chebyshev_distance(square, position.king_square(defender)) <= 2) {
        return 3;
    }
    return 4;
}

int Searcher::attack_count(const Position& position, int square, Color attacker) const {
    int count = 0;
    for (int from = 0; from < 81; ++from) {
        const Piece piece = position.board_[from];
        if (piece.type() != Empty && piece.color() == attacker &&
            position.attacks_square_from(from, piece, square)) {
            ++count;
        }
    }
    return count;
}

bool Searcher::has_drop_to_square(const Position& position, Color attacker, PieceType type,
                                  int square) const {
    if (position.board_[square].type() != Empty) {
        return false;
    }
    const int index = position.hand_index(type);
    if (index < 0) {
        return false;
    }
    const auto& hand = attacker == Black ? position.black_hand_ : position.white_hand_;
    if (hand[index] == 0) {
        return false;
    }

    const int rank = square / 9;
    if ((type == Pawn || type == Lance) &&
        ((attacker == Black && rank == 0) || (attacker == White && rank == 8))) {
        return false;
    }
    if (type == Knight &&
        ((attacker == Black && rank <= 1) || (attacker == White && rank >= 7))) {
        return false;
    }
    if (type != Pawn) {
        return true;
    }

    const int file = square % 9;
    for (int scan_rank = 0; scan_rank < 9; ++scan_rank) {
        const Piece piece = position.board_[scan_rank * 9 + file];
        if (piece.type() == Pawn && piece.color() == attacker) {
            return false;
        }
    }
    return true;
}

bool Searcher::has_any_drop_to_square(const Position& position, Color attacker,
                                      int square) const {
    constexpr PieceType hand_types[] = {Pawn, Lance, Knight, Silver, Gold, Bishop, Rook};
    for (PieceType type : hand_types) {
        if (has_drop_to_square(position, attacker, type, square)) {
            return true;
        }
    }
    return false;
}

bool Searcher::can_add_attack_in_one(const Position& position, Color attacker,
                                     int square) const {
    // 1手でそのマスへ利きを足せる足場を、候補マス近傍だけで近似する。
    const int square_file = square % 9;
    const int square_rank = square / 9;
    constexpr PieceType hand_types[] = {Pawn, Lance, Knight, Silver, Gold, Bishop, Rook};
    for (int rank_delta = -2; rank_delta <= 2; ++rank_delta) {
        for (int file_delta = -2; file_delta <= 2; ++file_delta) {
            const int file = square_file + file_delta;
            const int rank = square_rank + rank_delta;
            if (!position.is_inside(file, rank)) {
                continue;
            }
            const int anchor = rank * 9 + file;
            if (anchor == square || position.board_[anchor].type() != Empty) {
                continue;
            }

            for (PieceType type : hand_types) {
                if (has_drop_to_square(position, attacker, type, anchor) &&
                    position.attacks_square_from(anchor, Piece{attacker, type}, square)) {
                    return true;
                }
            }
        }
    }
    return false;
}

int Searcher::line_open_cost(const Position& position, Color defender, int square) const {
    const int king = position.king_square(defender);
    if (king < 0) {
        return 4;
    }
    const int king_file = king % 9;
    const int king_rank = king / 9;
    const int square_file = square % 9;
    const int square_rank = square / 9;
    const int file_delta = (square_file > king_file) - (square_file < king_file);
    const int rank_delta = (square_rank > king_rank) - (square_rank < king_rank);
    if (file_delta == 0 && rank_delta == 0) {
        return 4;
    }
    if (file_delta != 0 && rank_delta != 0 &&
        std::abs(square_file - king_file) != std::abs(square_rank - king_rank)) {
        return 4;
    }
    if (file_delta == 0 && square_file != king_file) {
        return 4;
    }
    if (rank_delta == 0 && square_rank != king_rank) {
        return 4;
    }

    int blockers = 0;
    bool square_on_line = false;
    int file = king_file + file_delta;
    int rank = king_rank + rank_delta;
    while (position.is_inside(file, rank)) {
        const int scan = rank * 9 + file;
        const Piece piece = position.board_[scan];
        if (scan == square) {
            square_on_line = true;
        }
        if (piece.type() != Empty) {
            if (piece.color() == defender) {
                ++blockers;
                if (blockers > 2) {
                    return 4;
                }
            } else {
                if (square_on_line &&
                    is_slider_for_line(piece.type(), piece.color(), file_delta, rank_delta)) {
                    return blockers <= 1 ? 2 : 3;
                }
                return 4;
            }
        }
        file += file_delta;
        rank += rank_delta;
    }
    return 4;
}

bool Searcher::is_stability_extension_move(Position& position, const Move& move,
                                           int own_before, int opponent_before) const {
    const Color mover = position.side_to_move();
    const int opponent_king = position.king_square(opposite(mover));
    if (opponent_king < 0) {
        return false;
    }
    bool near_or_line = chebyshev_distance(move.to, opponent_king) <= 2;
    if (!near_or_line && !move.is_drop()) {
        const Piece moving = position.board_[move.from];
        const int king_file = opponent_king % 9;
        const int king_rank = opponent_king / 9;
        const int to_file = move.to % 9;
        const int to_rank = move.to / 9;
        const int file_delta = (to_file > king_file) - (to_file < king_file);
        const int rank_delta = (to_rank > king_rank) - (to_rank < king_rank);
        const bool aligned = (file_delta == 0 && to_file == king_file) ||
            (rank_delta == 0 && to_rank == king_rank) ||
            (file_delta != 0 && rank_delta != 0 &&
             std::abs(to_file - king_file) == std::abs(to_rank - king_rank));
        near_or_line = aligned &&
            is_slider_for_line(moving.type(), mover, file_delta, rank_delta);
    }
    if (!near_or_line) {
        return false;
    }

    if (own_before < 0) {
        own_before = king_stability(position, mover);
    }
    if (opponent_before < 0) {
        opponent_before = king_stability(position, opposite(mover));
    }

    UndoState undo;
    if (!position.make_move(move, undo)) {
        return false;
    }
    const int opponent_after = king_stability(position, opposite(mover));
    const int own_after = king_stability(position, mover);
    position.unmake_move(move, undo);

    const int delta_opponent = opponent_before - opponent_after;
    const int delta_own = own_before - own_after;
    return delta_opponent >= 1 && delta_own <= 1;
}

}  // namespace ruto
