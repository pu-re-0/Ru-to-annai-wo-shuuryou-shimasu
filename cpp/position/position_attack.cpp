#include "position.hpp"

#include "position_common.hpp"

#include <cstdlib>

namespace ruto {

Position::KingSafety Position::king_safety(Color color) const {
    // 指定色の王が王手されているか、また王と敵飛び駒の間でピンされる自駒を調べる。
    KingSafety safety;
    const int king = king_square(color);
    if (king < 0) {
        return safety;
    }

    const Color attacker = opposite(color);
    const int king_file = king % 9;
    const int king_rank = king / 9;
    const int forward = attacker == Black ? -1 : 1;

    auto piece_at = [&](int file, int rank) -> Piece {
        // 盤外は空駒として扱い、周辺マス確認を簡単にする。
        if (!is_inside(file, rank)) {
            return Piece{};
        }
        return board_[rank * 9 + file];
    };

    auto has_attacker = [&](int attack_file_delta, int attack_rank_delta,
                            auto matches) -> bool {
        // targetから逆算した位置に、条件に合う敵駒がいるかを見る。
        const Piece piece = piece_at(
            king_file - attack_file_delta,
            king_rank - attack_rank_delta
        );
        return piece.type() != Empty && piece.color() == attacker && matches(piece.type());
    };

    auto is_gold_like = [](PieceType type) {
        return type == Gold || type == PromPawn || type == PromLance ||
               type == PromKnight || type == PromSilver;
    };

    if (has_attacker(0, forward, [](PieceType type) { return type == Pawn; }) ||
        has_attacker(-1, forward * 2, [](PieceType type) { return type == Knight; }) ||
        has_attacker(1, forward * 2, [](PieceType type) { return type == Knight; })) {
        // 歩と桂は特殊な近接利きなので個別に確認する。
        safety.in_check = true;
    }

    const int silver_deltas[][2] = {
        {-1, forward}, {0, forward}, {1, forward},
        {-1, -forward}, {1, -forward},
    };
    for (const auto& delta : silver_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == Silver; })) {
            safety.in_check = true;
        }
    }

    const int gold_deltas[][2] = {
        {-1, forward}, {0, forward}, {1, forward},
        {-1, 0}, {1, 0}, {0, -forward},
    };
    for (const auto& delta : gold_deltas) {
        if (has_attacker(delta[0], delta[1], is_gold_like)) {
            safety.in_check = true;
        }
    }

    const int king_deltas[][2] = {
        {-1, -1}, {-1, 0}, {-1, 1},
        {0, -1}, {0, 1},
        {1, -1}, {1, 0}, {1, 1},
    };
    for (const auto& delta : king_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == King; })) {
            safety.in_check = true;
        }
    }

    const int horse_step_deltas[][2] = {
        {-1, 0}, {1, 0}, {0, -1}, {0, 1},
    };
    for (const auto& delta : horse_step_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == PromBishop; })) {
            safety.in_check = true;
        }
    }

    const int dragon_step_deltas[][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1},
    };
    for (const auto& delta : dragon_step_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == PromRook; })) {
            safety.in_check = true;
        }
    }

    const int directions[][2] = {
        {-1, -1}, {-1, 0}, {-1, 1},
        {0, -1}, {0, 1},
        {1, -1}, {1, 0}, {1, 1},
    };

    for (const auto& direction : directions) {
        // 王から8方向へ伸ばし、敵の飛び駒による王手・ピンを同時に検出する。
        const int file_delta = direction[0];
        const int rank_delta = direction[1];
        int file = king_file + file_delta;
        int rank = king_rank + rank_delta;
        int candidate = -1;

        while (is_inside(file, rank)) {
            const int square = rank * 9 + file;
            const Piece piece = board_[square];
            if (piece.type() != Empty) {
                if (piece.color() == color) {
                    if (candidate >= 0) {
                        break;
                    }
                    candidate = square;
                } else {
                    const bool slider = is_pin_slider(
                        piece.type(), piece.color(), file_delta, rank_delta
                    );
                    if (slider) {
                        if (candidate >= 0) {
                            safety.pinned[candidate] = true;
                        } else {
                            safety.in_check = true;
                        }
                    }
                    break;
                }
            }

            file += file_delta;
            rank += rank_delta;
        }
    }

    return safety;
}

bool Position::is_pinned_move_aligned(int from, int to, Color color) const {
    // ピンされた駒は王と同じ直線上に残る移動だけ許される。
    const int king = king_square(color);
    if (king < 0) {
        return false;
    }

    const int king_file = king % 9;
    const int king_rank = king / 9;
    const int from_file = from % 9;
    const int from_rank = from / 9;
    const int to_file = to % 9;
    const int to_rank = to / 9;
    const int from_file_delta = from_file - king_file;
    const int from_rank_delta = from_rank - king_rank;
    const int to_file_delta = to_file - king_file;
    const int to_rank_delta = to_rank - king_rank;

    const int file_direction = (from_file_delta > 0) - (from_file_delta < 0);
    const int rank_direction = (from_rank_delta > 0) - (from_rank_delta < 0);
    if (file_direction == 0 && rank_direction == 0) {
        return false;
    }

    if (file_direction == 0) {
        return to_file_delta == 0 &&
               ((to_rank_delta > 0) - (to_rank_delta < 0)) == rank_direction;
    }
    if (rank_direction == 0) {
        return to_rank_delta == 0 &&
               ((to_file_delta > 0) - (to_file_delta < 0)) == file_direction;
    }
    return std::abs(to_file_delta) == std::abs(to_rank_delta) &&
           ((to_file_delta > 0) - (to_file_delta < 0)) == file_direction &&
           ((to_rank_delta > 0) - (to_rank_delta < 0)) == rank_direction;
}

bool Position::is_pin_slider(PieceType type, Color attacker, int file_delta,
                             int rank_delta) const {
    // その方向から王を狙える飛び駒かどうかを判定する。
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

bool Position::is_in_check(Color color) const {
    // 王のマスが相手の利きに含まれるかを調べる。
    const int king = king_square(color);
    if (king < 0) {
        return false;
    }
    return is_square_attacked(king, opposite(color));
}

bool Position::is_square_attacked(int square, Color by_color) const {
    // 任意のマスが指定色の駒から攻撃されているかを判定する。
    const int target_file = square % 9;
    const int target_rank = square / 9;
    const int forward = by_color == Black ? -1 : 1;

    auto piece_at = [&](int file, int rank) -> Piece {
        if (!is_inside(file, rank)) {
            return Piece{};
        }
        return board_[rank * 9 + file];
    };

    auto has_attacker = [&](int attack_file_delta, int attack_rank_delta,
                            auto matches) -> bool {
        const Piece piece = piece_at(
            target_file - attack_file_delta,
            target_rank - attack_rank_delta
        );
        return piece.type() != Empty && piece.color() == by_color && matches(piece.type());
    };

    auto is_gold_like = [](PieceType type) {
        return type == Gold || type == PromPawn || type == PromLance ||
               type == PromKnight || type == PromSilver;
    };

    if (has_attacker(0, forward, [](PieceType type) { return type == Pawn; })) {
        return true;
    }

    if (has_attacker(-1, forward * 2, [](PieceType type) { return type == Knight; }) ||
        has_attacker(1, forward * 2, [](PieceType type) { return type == Knight; })) {
        return true;
    }

    const int silver_deltas[][2] = {
        {-1, forward}, {0, forward}, {1, forward},
        {-1, -forward}, {1, -forward},
    };
    for (const auto& delta : silver_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == Silver; })) {
            return true;
        }
    }

    const int gold_deltas[][2] = {
        {-1, forward}, {0, forward}, {1, forward},
        {-1, 0}, {1, 0}, {0, -forward},
    };
    for (const auto& delta : gold_deltas) {
        if (has_attacker(delta[0], delta[1], is_gold_like)) {
            return true;
        }
    }

    const int king_deltas[][2] = {
        {-1, -1}, {-1, 0}, {-1, 1},
        {0, -1}, {0, 1},
        {1, -1}, {1, 0}, {1, 1},
    };
    for (const auto& delta : king_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == King; })) {
            return true;
        }
    }

    const int horse_step_deltas[][2] = {
        {-1, 0}, {1, 0}, {0, -1}, {0, 1},
    };
    for (const auto& delta : horse_step_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == PromBishop; })) {
            return true;
        }
    }

    const int dragon_step_deltas[][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1},
    };
    for (const auto& delta : dragon_step_deltas) {
        if (has_attacker(delta[0], delta[1], [](PieceType type) { return type == PromRook; })) {
            return true;
        }
    }

    auto scan = [&](int file_delta, int rank_delta) -> bool {
        // 飛び駒は対象マスから各方向へ最初に見つかる駒だけを見ればよい。
        int file = target_file + file_delta;
        int rank = target_rank + rank_delta;
        while (is_inside(file, rank)) {
            const Piece piece = board_[rank * 9 + file];
            if (piece.type() != Empty) {
                if (piece.color() != by_color) {
                    return false;
                }

                const bool diagonal = file_delta != 0 && rank_delta != 0;
                if (diagonal) {
                    return piece.type() == Bishop || piece.type() == PromBishop;
                }

                if (piece.type() == Rook || piece.type() == PromRook) {
                    return true;
                }

                const bool lance_direction = file_delta == 0 && rank_delta == -forward;
                return lance_direction && piece.type() == Lance;
            }

            file += file_delta;
            rank += rank_delta;
        }
        return false;
    };

    const int slide_deltas[][2] = {
        {-1, -1}, {-1, 1}, {1, -1}, {1, 1},
        {-1, 0}, {1, 0}, {0, -1}, {0, 1},
    };
    for (const auto& delta : slide_deltas) {
        if (scan(delta[0], delta[1])) {
            return true;
        }
    }

    return false;
}

bool Position::attacks_square_from(int from, Piece piece, int target) const {
    // 指定した駒がfromからtargetへ利いているかを駒種別に判定する。
    const int forward = piece.color() == Black ? -1 : 1;
    switch (piece.type()) {
        case Pawn:
            return attacks_step(from, target, 0, forward);
        case Lance:
            return attacks_slide(from, target, 0, forward);
        case Knight:
            return attacks_step(from, target, -1, forward * 2) ||
                   attacks_step(from, target, 1, forward * 2);
        case Silver:
            return attacks_step(from, target, -1, forward) ||
                   attacks_step(from, target, 0, forward) ||
                   attacks_step(from, target, 1, forward) ||
                   attacks_step(from, target, -1, -forward) ||
                   attacks_step(from, target, 1, -forward);
        case Gold:
        case PromPawn:
        case PromLance:
        case PromKnight:
        case PromSilver:
            return attacks_step(from, target, -1, forward) ||
                   attacks_step(from, target, 0, forward) ||
                   attacks_step(from, target, 1, forward) ||
                   attacks_step(from, target, -1, 0) ||
                   attacks_step(from, target, 1, 0) ||
                   attacks_step(from, target, 0, -forward);
        case Bishop:
            return attacks_slide(from, target, -1, -1) ||
                   attacks_slide(from, target, -1, 1) ||
                   attacks_slide(from, target, 1, -1) ||
                   attacks_slide(from, target, 1, 1);
        case PromBishop:
            return attacks_slide(from, target, -1, -1) ||
                   attacks_slide(from, target, -1, 1) ||
                   attacks_slide(from, target, 1, -1) ||
                   attacks_slide(from, target, 1, 1) ||
                   attacks_step(from, target, -1, 0) ||
                   attacks_step(from, target, 1, 0) ||
                   attacks_step(from, target, 0, -1) ||
                   attacks_step(from, target, 0, 1);
        case Rook:
            return attacks_slide(from, target, -1, 0) ||
                   attacks_slide(from, target, 1, 0) ||
                   attacks_slide(from, target, 0, -1) ||
                   attacks_slide(from, target, 0, 1);
        case PromRook:
            return attacks_slide(from, target, -1, 0) ||
                   attacks_slide(from, target, 1, 0) ||
                   attacks_slide(from, target, 0, -1) ||
                   attacks_slide(from, target, 0, 1) ||
                   attacks_step(from, target, -1, -1) ||
                   attacks_step(from, target, -1, 1) ||
                   attacks_step(from, target, 1, -1) ||
                   attacks_step(from, target, 1, 1);
        case King:
            return attacks_step(from, target, -1, -1) ||
                   attacks_step(from, target, -1, 0) ||
                   attacks_step(from, target, -1, 1) ||
                   attacks_step(from, target, 0, -1) ||
                   attacks_step(from, target, 0, 1) ||
                   attacks_step(from, target, 1, -1) ||
                   attacks_step(from, target, 1, 0) ||
                   attacks_step(from, target, 1, 1);
        default:
            return false;
    }
}

bool Position::move_gives_direct_check(const Move& move) const {
    // Ordering用の軽い直接王手判定。合法性や空き王手は後段の探索で扱う。
    const int target_king = king_square(opposite(side_to_move_));
    if (target_king < 0 || move.to < 0 || move.to >= 81) {
        return false;
    }

    if (move.is_drop()) {
        return attacks_square_from(move.to, Piece{side_to_move_, move.drop_type}, target_king);
    }
    if (move.from < 0 || move.from >= 81) {
        return false;
    }

    Piece moving = board_[move.from];
    if (moving.type() == Empty || moving.color() != side_to_move_) {
        return false;
    }
    if (move.promote) {
        moving.set_type(promote(moving.type()));
    }

    Position child = *this;
    child.board_[move.from] = Piece{};
    child.board_[move.to] = moving;
    return child.attacks_square_from(move.to, moving, target_king);
}

bool Position::attacks_step(int from, int target, int file_delta, int rank_delta) const {
    // 1マス利きの駒が指定差分でtargetに届くかを見る。
    const int file = from % 9 + file_delta;
    const int rank = from / 9 + rank_delta;
    return is_inside(file, rank) && target == rank * 9 + file;
}

bool Position::attacks_slide(int from, int target, int file_delta, int rank_delta) const {
    // 飛び利きは途中に駒があればそこで遮られる。
    int file = from % 9 + file_delta;
    int rank = from / 9 + rank_delta;
    while (is_inside(file, rank)) {
        const int square = rank * 9 + file;
        if (square == target) {
            return true;
        }
        if (board_[square].type() != Empty) {
            return false;
        }
        file += file_delta;
        rank += rank_delta;
    }
    return false;
}

int Position::king_square(Color color) const {
    return color == Black ? black_king_square_ : white_king_square_;
}

}  // namespace ruto
