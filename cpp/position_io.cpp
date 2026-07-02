#include "position.hpp"

#include <cctype>
#include <sstream>
#include <vector>

namespace ruto {

std::vector<std::string> split_tokens(const std::string& text) {
    std::istringstream stream(text);
    std::vector<std::string> tokens;
    std::string token;
    while (stream >> token) {
        tokens.push_back(token);
    }
    return tokens;
}

bool Position::set_position_command(const std::string& command) {
    const auto tokens = split_tokens(command);
    if (tokens.empty()) {
        return false;
    }

    Position next;
    next.clear();

    std::size_t move_index = 0;
    if (tokens[0] == "startpos") {
        next.set_startpos();
        move_index = 1;
    } else if (tokens[0] == "sfen") {
        if (tokens.size() < 5) {
            return false;
        }
        if (!next.set_sfen(tokens[1], tokens[2], tokens[3])) {
            return false;
        }
        move_index = 5;
    } else {
        return false;
    }

    if (move_index < tokens.size()) {
        if (tokens[move_index] != "moves") {
            return false;
        }
        ++move_index;
        for (; move_index < tokens.size(); ++move_index) {
            if (!next.apply_usi_move(tokens[move_index])) {
                return false;
            }
        }
    }

    *this = next;
    return true;
}

bool Position::set_sfen(const std::string& board_part, const std::string& side_part,
                        const std::string& hand_part) {
    clear();
    if (!parse_board(board_part)) {
        return false;
    }
    if (side_part == "b") {
        side_to_move_ = Black;
    } else if (side_part == "w") {
        side_to_move_ = White;
    } else {
        return false;
    }
    return parse_hands(hand_part);
}

bool Position::parse_board(const std::string& board_part) {
    int rank = 0;
    int file_index = 0;
    bool promoted = false;

    for (char ch : board_part) {
        if (ch == '/') {
            if (file_index != 9) {
                return false;
            }
            ++rank;
            file_index = 0;
            if (rank >= 9) {
                return false;
            }
            continue;
        }

        if (ch == '+') {
            promoted = true;
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(ch))) {
            file_index += ch - '0';
            promoted = false;
            if (file_index > 9) {
                return false;
            }
            continue;
        }

        PieceType type = piece_type_from_sfen(ch);
        if (type == Empty || file_index >= 9) {
            return false;
        }
        if (promoted) {
            type = promote(type);
        }

        const Color color = std::isupper(static_cast<unsigned char>(ch)) ? Black : White;
        board_[rank * 9 + file_index] = Piece{color, type};
        material_score_ += (color == Black ? 1 : -1) * piece_value(type);
        if (type == King) {
            if (color == Black) {
                black_king_square_ = rank * 9 + file_index;
            } else {
                white_king_square_ = rank * 9 + file_index;
            }
        }
        ++file_index;
        promoted = false;
    }

    return rank == 8 && file_index == 9;
}

bool Position::parse_hands(const std::string& hand_part) {
    if (hand_part == "-") {
        return true;
    }

    int count = 0;
    for (char ch : hand_part) {
        if (std::isdigit(static_cast<unsigned char>(ch))) {
            count = count * 10 + (ch - '0');
            continue;
        }

        PieceType type = piece_type_from_sfen(ch);
        int index = hand_index(type);
        if (type == Empty || index < 0) {
            return false;
        }
        int amount = count == 0 ? 1 : count;
        if (std::isupper(static_cast<unsigned char>(ch))) {
            if (amount < 0 || black_hand_[index] + amount > 255) {
                return false;
            }
            black_hand_[index] = static_cast<std::uint8_t>(black_hand_[index] + amount);
            material_score_ += amount * piece_value(type);
        } else {
            if (amount < 0 || white_hand_[index] + amount > 255) {
                return false;
            }
            white_hand_[index] = static_cast<std::uint8_t>(white_hand_[index] + amount);
            material_score_ -= amount * piece_value(type);
        }
        count = 0;
    }

    return count == 0;
}

bool Position::apply_usi_move(const std::string& move) {
    if (move.size() < 4) {
        return false;
    }
    if (move[1] == '*') {
        return apply_drop_move(move);
    }
    return apply_normal_move(move);
}

bool Position::apply_normal_move(const std::string& move) {
    const int from = square_from_usi(move.substr(0, 2));
    const int to = square_from_usi(move.substr(2, 2));
    if (from < 0 || to < 0) {
        return false;
    }

    Piece moving = board_[from];
    if (moving.type() == Empty || moving.color() != side_to_move_) {
        return false;
    }

    return apply_move(Move{from, to, Empty, move.size() == 5 && move[4] == '+'});
}

bool Position::apply_drop_move(const std::string& move) {
    const PieceType type = piece_type_from_drop(move[0]);
    const int to = square_from_usi(move.substr(2, 2));
    const int index = hand_index(type);
    if (type == Empty || to < 0 || index < 0 || board_[to].type() != Empty) {
        return false;
    }

    auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
    if (hand[index] <= 0) {
        return false;
    }

    return apply_move(Move{-1, to, type, false});
}

int Position::square_from_usi(const std::string& square) const {
    if (square.size() != 2) {
        return -1;
    }
    if (square[0] < '1' || square[0] > '9' || square[1] < 'a' || square[1] > 'i') {
        return -1;
    }
    const int file = square[0] - '0';
    const int rank = square[1] - 'a';
    return rank * 9 + (9 - file);
}

std::string Position::square_to_usi(int square) const {
    if (square < 0 || square >= 81) {
        return "??";
    }
    const int file_index = square % 9;
    const int rank = square / 9;
    const char file = static_cast<char>('9' - file_index);
    const char rank_char = static_cast<char>('a' + rank);
    return std::string{file, rank_char};
}

std::string Position::move_to_usi(const Move& move) const {
    if (move.is_drop()) {
        char piece = 'P';
        switch (move.drop_type) {
            case Pawn: piece = 'P'; break;
            case Lance: piece = 'L'; break;
            case Knight: piece = 'N'; break;
            case Silver: piece = 'S'; break;
            case Gold: piece = 'G'; break;
            case Bishop: piece = 'B'; break;
            case Rook: piece = 'R'; break;
            default: piece = '?'; break;
        }
        return std::string(1, piece) + "*" + square_to_usi(move.to);
    }

    std::string usi = square_to_usi(move.from) + square_to_usi(move.to);
    if (move.promote) {
        usi += "+";
    }
    return usi;
}


}  // namespace ruto
