#include "position.hpp"

#include "position_common.hpp"

#include <array>

namespace ruto {
namespace {

constexpr const char* STARTPOS_SFEN =
    "lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL";

// Zobrist hash用の乱数表。局面比較を高速に行うため、駒・持ち駒・手番をXORする。
using PieceHashTable = std::array<std::array<std::uint64_t, 32>, 81>;
using HandHashTable = std::array<std::array<std::array<std::uint64_t, 256>, 8>, 2>;

std::uint64_t splitmix64(std::uint64_t value) {
    // 固定seedから再現可能な擬似乱数を作る。実行ごとに同じハッシュ表になる。
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31);
}

PieceHashTable make_piece_hash_table() {
    PieceHashTable table{};
    // 各マスと各駒コードに一意な乱数を割り当てる。
    for (int square = 0; square < 81; ++square) {
        for (int code = 1; code < 32; ++code) {
            table[square][code] = splitmix64(
                0x100000ULL + static_cast<std::uint64_t>(square) * 32ULL +
                static_cast<std::uint64_t>(code)
            );
        }
    }
    return table;
}

HandHashTable make_hand_hash_table() {
    HandHashTable table{};
    // 持ち駒は色・駒種・枚数ごとに乱数を持つ。
    for (int color = 0; color < 2; ++color) {
        for (int index = 0; index < 8; ++index) {
            for (int count = 1; count < 256; ++count) {
                table[color][index][count] = splitmix64(
                    0x200000ULL +
                    static_cast<std::uint64_t>(color) * 4096ULL +
                    static_cast<std::uint64_t>(index) * 256ULL +
                    static_cast<std::uint64_t>(count)
                );
            }
        }
    }
    return table;
}

const PieceHashTable PIECE_HASH = make_piece_hash_table();
const HandHashTable HAND_HASH = make_hand_hash_table();
const std::uint64_t SIDE_HASH = splitmix64(0x300000ULL);

std::uint64_t piece_hash(int square, Piece piece) {
    return PIECE_HASH[square][piece.code];
}

std::uint64_t hand_hash(Color color, int index, int count) {
    return HAND_HASH[static_cast<int>(color)][index][count];
}

std::uint64_t side_hash() {
    return SIDE_HASH;
}

}  // namespace

Position::Position() {
    set_startpos();
}

void Position::clear() {
    // 盤、持ち駒、手番、王位置、評価値、ハッシュを空局面に戻す。
    for (auto& piece : board_) {
        piece = Piece{};
    }
    black_hand_.fill(0);
    white_hand_.fill(0);
    side_to_move_ = Black;
    black_king_square_ = -1;
    white_king_square_ = -1;
    material_score_ = 0;
    hash_key_ = 0;
}

void Position::set_startpos() {
    // 標準初期局面をSFENの盤面部から作る。
    clear();
    parse_board(STARTPOS_SFEN);
    side_to_move_ = Black;
    refresh_hash_key();
}

void Position::refresh_hash_key() {
    // 現在の盤面情報をすべてXORして局面ハッシュを作り直す。
    std::uint64_t hash = 0;
    for (int square = 0; square < 81; ++square) {
        hash ^= piece_hash(square, board_[square]);
    }
    for (int i = 0; i < 8; ++i) {
        hash ^= hand_hash(Black, i, black_hand_[i]);
        hash ^= hand_hash(White, i, white_hand_[i]);
    }
    if (side_to_move_ == White) {
        hash ^= side_hash();
    }
    hash_key_ = hash == 0 ? 1 : hash;
}

bool Position::apply_move(const Move& move) {
    const int side_sign = side_to_move_ == Black ? 1 : -1;

    if (move.is_drop()) {
        // 持ち駒打ちは手駒を1枚減らし、toの空きマスに新しい駒を置く。
        if (move.to < 0 || move.to >= 81 || board_[move.to].type() != Empty) {
            return false;
        }

        const int index = hand_index(move.drop_type);
        if (index < 0) {
            return false;
        }

        auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
        if (hand[index] <= 0) {
            return false;
        }

        hash_key_ ^= hand_hash(side_to_move_, index, hand[index]);
        --hand[index];
        hash_key_ ^= hand_hash(side_to_move_, index, hand[index]);
        const Piece dropped{side_to_move_, move.drop_type};
        board_[move.to] = dropped;
        hash_key_ ^= piece_hash(move.to, dropped);
        side_to_move_ = opposite(side_to_move_);
        hash_key_ ^= side_hash();
        return true;
    }

    if (move.from < 0 || move.from >= 81 || move.to < 0 || move.to >= 81) {
        return false;
    }

    Piece moving = board_[move.from];
    if (moving.type() == Empty || moving.color() != side_to_move_) {
        return false;
    }

    Piece captured = board_[move.to];
    if (captured.type() != Empty) {
        // 取った駒は成りを戻して、指した側の持ち駒へ加える。
        if (captured.color() == side_to_move_) {
            return false;
        }
        const PieceType hand_type = unpromote(captured.type());
        const int index = hand_index(hand_type);
        if (index < 0) {
            return false;
        }
        auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
        hash_key_ ^= hand_hash(side_to_move_, index, hand[index]);
        ++hand[index];
        hash_key_ ^= hand_hash(side_to_move_, index, hand[index]);
        hash_key_ ^= piece_hash(move.to, captured);
        material_score_ -= (captured.color() == Black ? 1 : -1) * piece_value(captured.type());
        material_score_ += side_sign * piece_value(hand_type);
    }

    hash_key_ ^= piece_hash(move.from, moving);
    if (move.promote) {
        // 成る場合は駒価値と駒種を更新する。
        material_score_ += side_sign * (piece_value(promote(moving.type())) - piece_value(moving.type()));
        moving.set_type(promote(moving.type()));
    }

    board_[move.from] = Piece{};
    board_[move.to] = moving;
    hash_key_ ^= piece_hash(move.to, moving);
    if (moving.type() == King) {
        if (moving.color() == Black) {
            black_king_square_ = move.to;
        } else {
            white_king_square_ = move.to;
        }
    }
    side_to_move_ = opposite(side_to_move_);
    hash_key_ ^= side_hash();
    return true;
}

bool Position::make_move(const Move& move, UndoState& undo) {
    if (move.is_drop()) {
        // 探索用の指し手適用。戻せるように変更前状態をundoへ保存する。
        if (move.to < 0 || move.to >= 81 || board_[move.to].type() != Empty) {
            return false;
        }
        const int index = hand_index(move.drop_type);
        if (index < 0) {
            return false;
        }
        auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
        if (hand[index] <= 0) {
            return false;
        }

        undo.from_piece = Piece{};
        undo.to_piece = board_[move.to];
        undo.hand_index = hand_index(move.drop_type);
        undo.hand_is_black = side_to_move_ == Black;
        undo.hand_count = hand[undo.hand_index];
        undo.side_to_move = side_to_move_;
        undo.black_king_square = black_king_square_;
        undo.white_king_square = white_king_square_;
        undo.material_score = material_score_;
        undo.hash_key = hash_key_;

        hash_key_ ^= hand_hash(side_to_move_, index, hand[index]);
        --hand[index];
        hash_key_ ^= hand_hash(side_to_move_, index, hand[index]);
        const Piece dropped{side_to_move_, move.drop_type};
        board_[move.to] = dropped;
        hash_key_ ^= piece_hash(move.to, dropped);
        side_to_move_ = opposite(side_to_move_);
        hash_key_ ^= side_hash();
        return true;
    }

    if (move.from < 0 || move.from >= 81 || move.to < 0 || move.to >= 81) {
        return false;
    }

    Piece moving = board_[move.from];
    if (moving.type() == Empty || moving.color() != side_to_move_) {
        return false;
    }

    const int side_sign = side_to_move_ == Black ? 1 : -1;
    Piece captured = board_[move.to];
    int captured_hand_index = -1;
    PieceType captured_hand_type = Empty;
    if (captured.type() != Empty) {
        // 捕獲先が自駒なら不正手。敵駒なら持ち駒化の準備をする。
        if (captured.color() == side_to_move_) {
            return false;
        }
        captured_hand_type = unpromote(captured.type());
        captured_hand_index = hand_index(captured_hand_type);
        if (captured_hand_index < 0) {
            return false;
        }
    }

    undo.from_piece = moving;
    undo.to_piece = captured;
    undo.hand_index = static_cast<std::int8_t>(captured_hand_index);
    undo.hand_is_black = side_to_move_ == Black;
    undo.hand_count = captured_hand_index >= 0
        ? (side_to_move_ == Black ? black_hand_ : white_hand_)[captured_hand_index]
        : 0;
    undo.side_to_move = side_to_move_;
    undo.black_king_square = black_king_square_;
    undo.white_king_square = white_king_square_;
    undo.material_score = material_score_;
    undo.hash_key = hash_key_;

    if (captured_hand_index >= 0) {
        auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
        hash_key_ ^= hand_hash(side_to_move_, captured_hand_index, hand[captured_hand_index]);
        ++hand[captured_hand_index];
        hash_key_ ^= hand_hash(side_to_move_, captured_hand_index, hand[captured_hand_index]);
        hash_key_ ^= piece_hash(move.to, captured);
        material_score_ -= (captured.color() == Black ? 1 : -1) * piece_value(captured.type());
        material_score_ += side_sign * piece_value(captured_hand_type);
    }

    hash_key_ ^= piece_hash(move.from, moving);
    if (move.promote) {
        material_score_ += side_sign * (piece_value(promote(moving.type())) - piece_value(moving.type()));
        moving.set_type(promote(moving.type()));
    }

    board_[move.from] = Piece{};
    board_[move.to] = moving;
    hash_key_ ^= piece_hash(move.to, moving);
    if (moving.type() == King) {
        if (moving.color() == Black) {
            black_king_square_ = move.to;
        } else {
            white_king_square_ = move.to;
        }
    }
    side_to_move_ = opposite(side_to_move_);
    hash_key_ ^= side_hash();
    return true;
}

void Position::unmake_move(const Move& move, const UndoState& undo) {
    // make_move前に退避した状態をそのまま戻し、探索木を1手戻る。
    side_to_move_ = undo.side_to_move;
    black_king_square_ = undo.black_king_square;
    white_king_square_ = undo.white_king_square;
    material_score_ = undo.material_score;
    hash_key_ = undo.hash_key;
    if (undo.hand_index >= 0) {
        auto& hand = undo.hand_is_black ? black_hand_ : white_hand_;
        hand[undo.hand_index] = undo.hand_count;
    }

    if (move.is_drop()) {
        if (move.to >= 0 && move.to < 81) {
            board_[move.to] = undo.to_piece;
        }
        return;
    }

    if (move.from >= 0 && move.from < 81) {
        board_[move.from] = undo.from_piece;
    }
    if (move.to >= 0 && move.to < 81) {
        board_[move.to] = undo.to_piece;
    }
}

int Position::material_score() const {
    return material_score_;
}

}  // namespace ruto
