#include "position.hpp"

#include "position_common.hpp"
#include "profile.hpp"

#include <array>
#ifdef RUTO_SEARCH_PROFILE
#include <chrono>
#endif
#include <cstdlib>

namespace ruto {

MoveList Position::generate_pseudo_legal_moves() const {
#ifdef RUTO_SEARCH_PROFILE
    const auto pseudo_started = std::chrono::steady_clock::now();
#endif
    MoveList moves;

    // 自分の盤上駒を走査し、駒種ごとの利き方向へ候補手を追加する。
    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty || piece.color() != side_to_move_) {
            continue;
        }

        const int forward = piece.color() == Black ? -1 : 1;
        switch (piece.type()) {
            case Pawn:
                add_step_move(moves, square, 0, forward);
                break;
            case Lance:
                add_slide_moves(moves, square, 0, forward);
                break;
            case Knight:
                add_step_move(moves, square, -1, forward * 2);
                add_step_move(moves, square, 1, forward * 2);
                break;
            case Silver:
                add_step_move(moves, square, -1, forward);
                add_step_move(moves, square, 0, forward);
                add_step_move(moves, square, 1, forward);
                add_step_move(moves, square, -1, -forward);
                add_step_move(moves, square, 1, -forward);
                break;
            case Gold:
            case PromPawn:
            case PromLance:
            case PromKnight:
            case PromSilver:
                add_step_move(moves, square, -1, forward);
                add_step_move(moves, square, 0, forward);
                add_step_move(moves, square, 1, forward);
                add_step_move(moves, square, -1, 0);
                add_step_move(moves, square, 1, 0);
                add_step_move(moves, square, 0, -forward);
                break;
            case Bishop:
            case PromBishop:
                add_slide_moves(moves, square, -1, -1);
                add_slide_moves(moves, square, -1, 1);
                add_slide_moves(moves, square, 1, -1);
                add_slide_moves(moves, square, 1, 1);
                if (piece.type() == PromBishop) {
                    add_step_move(moves, square, -1, 0);
                    add_step_move(moves, square, 1, 0);
                    add_step_move(moves, square, 0, -1);
                    add_step_move(moves, square, 0, 1);
                }
                break;
            case Rook:
            case PromRook:
                add_slide_moves(moves, square, -1, 0);
                add_slide_moves(moves, square, 1, 0);
                add_slide_moves(moves, square, 0, -1);
                add_slide_moves(moves, square, 0, 1);
                if (piece.type() == PromRook) {
                    add_step_move(moves, square, -1, -1);
                    add_step_move(moves, square, -1, 1);
                    add_step_move(moves, square, 1, -1);
                    add_step_move(moves, square, 1, 1);
                }
                break;
            case King:
                add_step_move(moves, square, -1, -1);
                add_step_move(moves, square, -1, 0);
                add_step_move(moves, square, -1, 1);
                add_step_move(moves, square, 0, -1);
                add_step_move(moves, square, 0, 1);
                add_step_move(moves, square, 1, -1);
                add_step_move(moves, square, 1, 0);
                add_step_move(moves, square, 1, 1);
                break;
            default:
                break;
        }
    }

    add_drop_moves(moves);
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pseudo_ns += profile_elapsed_ns(pseudo_started);
    ++movegen_profile_data.pseudo_calls;
    movegen_profile_data.pseudo_moves += moves.count;
#endif
    return moves;
}

MoveList Position::generate_tactical_pseudo_legal_moves() const {
#ifdef RUTO_SEARCH_PROFILE
    const auto pseudo_started = std::chrono::steady_clock::now();
#endif
    MoveList moves;

    // 静止探索用。捕獲と成りだけを旧生成順で集め、quiet/dropは通常探索側に任せる。
    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty || piece.color() != side_to_move_) {
            continue;
        }

        const int forward = piece.color() == Black ? -1 : 1;
        switch (piece.type()) {
            case Pawn:
                add_tactical_step_move(moves, square, 0, forward);
                break;
            case Lance:
                add_tactical_slide_moves(moves, square, 0, forward);
                break;
            case Knight:
                add_tactical_step_move(moves, square, -1, forward * 2);
                add_tactical_step_move(moves, square, 1, forward * 2);
                break;
            case Silver:
                add_tactical_step_move(moves, square, -1, forward);
                add_tactical_step_move(moves, square, 0, forward);
                add_tactical_step_move(moves, square, 1, forward);
                add_tactical_step_move(moves, square, -1, -forward);
                add_tactical_step_move(moves, square, 1, -forward);
                break;
            case Gold:
            case PromPawn:
            case PromLance:
            case PromKnight:
            case PromSilver:
                add_tactical_step_move(moves, square, -1, forward);
                add_tactical_step_move(moves, square, 0, forward);
                add_tactical_step_move(moves, square, 1, forward);
                add_tactical_step_move(moves, square, -1, 0);
                add_tactical_step_move(moves, square, 1, 0);
                add_tactical_step_move(moves, square, 0, -forward);
                break;
            case Bishop:
            case PromBishop:
                add_tactical_slide_moves(moves, square, -1, -1);
                add_tactical_slide_moves(moves, square, -1, 1);
                add_tactical_slide_moves(moves, square, 1, -1);
                add_tactical_slide_moves(moves, square, 1, 1);
                if (piece.type() == PromBishop) {
                    add_tactical_step_move(moves, square, -1, 0);
                    add_tactical_step_move(moves, square, 1, 0);
                    add_tactical_step_move(moves, square, 0, -1);
                    add_tactical_step_move(moves, square, 0, 1);
                }
                break;
            case Rook:
            case PromRook:
                add_tactical_slide_moves(moves, square, -1, 0);
                add_tactical_slide_moves(moves, square, 1, 0);
                add_tactical_slide_moves(moves, square, 0, -1);
                add_tactical_slide_moves(moves, square, 0, 1);
                if (piece.type() == PromRook) {
                    add_tactical_step_move(moves, square, -1, -1);
                    add_tactical_step_move(moves, square, -1, 1);
                    add_tactical_step_move(moves, square, 1, -1);
                    add_tactical_step_move(moves, square, 1, 1);
                }
                break;
            case King:
                add_tactical_step_move(moves, square, -1, -1);
                add_tactical_step_move(moves, square, -1, 0);
                add_tactical_step_move(moves, square, -1, 1);
                add_tactical_step_move(moves, square, 0, -1);
                add_tactical_step_move(moves, square, 0, 1);
                add_tactical_step_move(moves, square, 1, -1);
                add_tactical_step_move(moves, square, 1, 0);
                add_tactical_step_move(moves, square, 1, 1);
                break;
            default:
                break;
        }
    }

#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pseudo_ns += profile_elapsed_ns(pseudo_started);
    ++movegen_profile_data.pseudo_calls;
    movegen_profile_data.pseudo_moves += moves.count;
#endif
    return moves;
}

void Position::generate_tactical_pseudo_legal_moves(
    MoveList& moves,
    std::array<std::int8_t, 81>& piece_squares,
    int& piece_count
) const {
#ifdef RUTO_SEARCH_PROFILE
    const auto pseudo_started = std::chrono::steady_clock::now();
#endif
    moves = MoveList{};
    piece_count = 0;

    // MovePicker用。tactical生成時の盤面走査で自駒マスを保存し、quiet段で再走査を避ける。
    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty || piece.color() != side_to_move_) {
            continue;
        }
        piece_squares[piece_count++] = static_cast<std::int8_t>(square);

        const int forward = piece.color() == Black ? -1 : 1;
        switch (piece.type()) {
            case Pawn:
                add_tactical_step_move(moves, square, 0, forward);
                break;
            case Lance:
                add_tactical_slide_moves(moves, square, 0, forward);
                break;
            case Knight:
                add_tactical_step_move(moves, square, -1, forward * 2);
                add_tactical_step_move(moves, square, 1, forward * 2);
                break;
            case Silver:
                add_tactical_step_move(moves, square, -1, forward);
                add_tactical_step_move(moves, square, 0, forward);
                add_tactical_step_move(moves, square, 1, forward);
                add_tactical_step_move(moves, square, -1, -forward);
                add_tactical_step_move(moves, square, 1, -forward);
                break;
            case Gold:
            case PromPawn:
            case PromLance:
            case PromKnight:
            case PromSilver:
                add_tactical_step_move(moves, square, -1, forward);
                add_tactical_step_move(moves, square, 0, forward);
                add_tactical_step_move(moves, square, 1, forward);
                add_tactical_step_move(moves, square, -1, 0);
                add_tactical_step_move(moves, square, 1, 0);
                add_tactical_step_move(moves, square, 0, -forward);
                break;
            case Bishop:
            case PromBishop:
                add_tactical_slide_moves(moves, square, -1, -1);
                add_tactical_slide_moves(moves, square, -1, 1);
                add_tactical_slide_moves(moves, square, 1, -1);
                add_tactical_slide_moves(moves, square, 1, 1);
                if (piece.type() == PromBishop) {
                    add_tactical_step_move(moves, square, -1, 0);
                    add_tactical_step_move(moves, square, 1, 0);
                    add_tactical_step_move(moves, square, 0, -1);
                    add_tactical_step_move(moves, square, 0, 1);
                }
                break;
            case Rook:
            case PromRook:
                add_tactical_slide_moves(moves, square, -1, 0);
                add_tactical_slide_moves(moves, square, 1, 0);
                add_tactical_slide_moves(moves, square, 0, -1);
                add_tactical_slide_moves(moves, square, 0, 1);
                if (piece.type() == PromRook) {
                    add_tactical_step_move(moves, square, -1, -1);
                    add_tactical_step_move(moves, square, -1, 1);
                    add_tactical_step_move(moves, square, 1, -1);
                    add_tactical_step_move(moves, square, 1, 1);
                }
                break;
            case King:
                add_tactical_step_move(moves, square, -1, -1);
                add_tactical_step_move(moves, square, -1, 0);
                add_tactical_step_move(moves, square, -1, 1);
                add_tactical_step_move(moves, square, 0, -1);
                add_tactical_step_move(moves, square, 0, 1);
                add_tactical_step_move(moves, square, 1, -1);
                add_tactical_step_move(moves, square, 1, 0);
                add_tactical_step_move(moves, square, 1, 1);
                break;
            default:
                break;
        }
    }

#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pseudo_ns += profile_elapsed_ns(pseudo_started);
    ++movegen_profile_data.pseudo_calls;
    movegen_profile_data.pseudo_moves += moves.count;
#endif
}

MoveList Position::generate_quiet_pseudo_legal_moves() const {
#ifdef RUTO_SEARCH_PROFILE
    const auto pseudo_started = std::chrono::steady_clock::now();
#endif
    MoveList moves;

    // tacticalでcutしなかった後段用。0点quietとdropだけを旧生成順で集める。
    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty || piece.color() != side_to_move_) {
            continue;
        }

        const int forward = piece.color() == Black ? -1 : 1;
        switch (piece.type()) {
            case Pawn:
                add_quiet_step_move(moves, square, 0, forward);
                break;
            case Lance:
                add_quiet_slide_moves(moves, square, 0, forward);
                break;
            case Knight:
                add_quiet_step_move(moves, square, -1, forward * 2);
                add_quiet_step_move(moves, square, 1, forward * 2);
                break;
            case Silver:
                add_quiet_step_move(moves, square, -1, forward);
                add_quiet_step_move(moves, square, 0, forward);
                add_quiet_step_move(moves, square, 1, forward);
                add_quiet_step_move(moves, square, -1, -forward);
                add_quiet_step_move(moves, square, 1, -forward);
                break;
            case Gold:
            case PromPawn:
            case PromLance:
            case PromKnight:
            case PromSilver:
                add_quiet_step_move(moves, square, -1, forward);
                add_quiet_step_move(moves, square, 0, forward);
                add_quiet_step_move(moves, square, 1, forward);
                add_quiet_step_move(moves, square, -1, 0);
                add_quiet_step_move(moves, square, 1, 0);
                add_quiet_step_move(moves, square, 0, -forward);
                break;
            case Bishop:
            case PromBishop:
                add_quiet_slide_moves(moves, square, -1, -1);
                add_quiet_slide_moves(moves, square, -1, 1);
                add_quiet_slide_moves(moves, square, 1, -1);
                add_quiet_slide_moves(moves, square, 1, 1);
                if (piece.type() == PromBishop) {
                    add_quiet_step_move(moves, square, -1, 0);
                    add_quiet_step_move(moves, square, 1, 0);
                    add_quiet_step_move(moves, square, 0, -1);
                    add_quiet_step_move(moves, square, 0, 1);
                }
                break;
            case Rook:
            case PromRook:
                add_quiet_slide_moves(moves, square, -1, 0);
                add_quiet_slide_moves(moves, square, 1, 0);
                add_quiet_slide_moves(moves, square, 0, -1);
                add_quiet_slide_moves(moves, square, 0, 1);
                if (piece.type() == PromRook) {
                    add_quiet_step_move(moves, square, -1, -1);
                    add_quiet_step_move(moves, square, -1, 1);
                    add_quiet_step_move(moves, square, 1, -1);
                    add_quiet_step_move(moves, square, 1, 1);
                }
                break;
            case King:
                add_quiet_step_move(moves, square, -1, -1);
                add_quiet_step_move(moves, square, -1, 0);
                add_quiet_step_move(moves, square, -1, 1);
                add_quiet_step_move(moves, square, 0, -1);
                add_quiet_step_move(moves, square, 0, 1);
                add_quiet_step_move(moves, square, 1, -1);
                add_quiet_step_move(moves, square, 1, 0);
                add_quiet_step_move(moves, square, 1, 1);
                break;
            default:
                break;
        }
    }

    add_drop_moves(moves);
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pseudo_ns += profile_elapsed_ns(pseudo_started);
    ++movegen_profile_data.pseudo_calls;
    movegen_profile_data.pseudo_moves += moves.count;
#endif
    return moves;
}

MoveList Position::generate_evasion_pseudo_legal_moves() const {
#ifdef RUTO_SEARCH_PROFILE
    const auto pseudo_started = std::chrono::steady_clock::now();
#endif
    MoveList moves;
    const Color defender = side_to_move_;
    const Color attacker = opposite(defender);
    const int king = king_square(defender);
    if (king < 0) {
        return moves;
    }

    const int king_file = king % 9;
    const int king_rank = king / 9;
    add_step_move(moves, king, -1, -1);
    add_step_move(moves, king, -1, 0);
    add_step_move(moves, king, -1, 1);
    add_step_move(moves, king, 0, -1);
    add_step_move(moves, king, 0, 1);
    add_step_move(moves, king, 1, -1);
    add_step_move(moves, king, 1, 0);
    add_step_move(moves, king, 1, 1);

    std::array<std::int8_t, 2> checkers{};
    int checker_count = 0;
    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty || piece.color() != attacker) {
            continue;
        }
        if (!attacks_square_from(square, piece, king)) {
            continue;
        }
        if (checker_count < static_cast<int>(checkers.size())) {
            checkers[checker_count] = static_cast<std::int8_t>(square);
        }
        ++checker_count;
    }

    if (checker_count != 1) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pseudo_ns += profile_elapsed_ns(pseudo_started);
        ++movegen_profile_data.pseudo_calls;
        movegen_profile_data.pseudo_moves += moves.count;
#endif
        return moves;
    }

    std::array<bool, 81> response_squares{};
    const int checker = checkers[0];
    response_squares[checker] = true;
    const int checker_file = checker % 9;
    const int checker_rank = checker / 9;
    const int file_delta = (checker_file > king_file) - (checker_file < king_file);
    const int rank_delta = (checker_rank > king_rank) - (checker_rank < king_rank);
    const Piece checker_piece = board_[checker];
    const bool slider_check =
        (file_delta != 0 || rank_delta != 0) &&
        is_pin_slider(checker_piece.type(), checker_piece.color(), file_delta, rank_delta);
    if (slider_check) {
        int file = king_file + file_delta;
        int rank = king_rank + rank_delta;
        while (is_inside(file, rank)) {
            const int square = rank * 9 + file;
            if (square == checker) {
                break;
            }
            response_squares[square] = true;
            file += file_delta;
            rank += rank_delta;
        }
    }

    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty || piece.color() != defender || piece.type() == King) {
            continue;
        }
        add_evasion_piece_moves(moves, square, response_squares);
    }
    if (slider_check) {
        add_evasion_drop_moves(moves, response_squares);
    }

#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pseudo_ns += profile_elapsed_ns(pseudo_started);
    ++movegen_profile_data.pseudo_calls;
    movegen_profile_data.pseudo_moves += moves.count;
#endif
    return moves;
}

void Position::generate_quiet_pseudo_legal_moves_from_squares(
    MoveList& moves,
    const std::array<std::int8_t, 81>& piece_squares,
    int piece_count
) const {
#ifdef RUTO_SEARCH_PROFILE
    const auto pseudo_started = std::chrono::steady_clock::now();
#endif
    moves = MoveList{};

    // tactical生成時に保存した自駒マスだけをなぞり、81マスの再走査を避ける。
    for (int i = 0; i < piece_count; ++i) {
        const int square = piece_squares[i];
        const Piece piece = board_[square];
        if (piece.type() == Empty || piece.color() != side_to_move_) {
            continue;
        }

        const int forward = piece.color() == Black ? -1 : 1;
        switch (piece.type()) {
            case Pawn:
                add_quiet_step_move(moves, square, 0, forward);
                break;
            case Lance:
                add_quiet_slide_moves(moves, square, 0, forward);
                break;
            case Knight:
                add_quiet_step_move(moves, square, -1, forward * 2);
                add_quiet_step_move(moves, square, 1, forward * 2);
                break;
            case Silver:
                add_quiet_step_move(moves, square, -1, forward);
                add_quiet_step_move(moves, square, 0, forward);
                add_quiet_step_move(moves, square, 1, forward);
                add_quiet_step_move(moves, square, -1, -forward);
                add_quiet_step_move(moves, square, 1, -forward);
                break;
            case Gold:
            case PromPawn:
            case PromLance:
            case PromKnight:
            case PromSilver:
                add_quiet_step_move(moves, square, -1, forward);
                add_quiet_step_move(moves, square, 0, forward);
                add_quiet_step_move(moves, square, 1, forward);
                add_quiet_step_move(moves, square, -1, 0);
                add_quiet_step_move(moves, square, 1, 0);
                add_quiet_step_move(moves, square, 0, -forward);
                break;
            case Bishop:
            case PromBishop:
                add_quiet_slide_moves(moves, square, -1, -1);
                add_quiet_slide_moves(moves, square, -1, 1);
                add_quiet_slide_moves(moves, square, 1, -1);
                add_quiet_slide_moves(moves, square, 1, 1);
                if (piece.type() == PromBishop) {
                    add_quiet_step_move(moves, square, -1, 0);
                    add_quiet_step_move(moves, square, 1, 0);
                    add_quiet_step_move(moves, square, 0, -1);
                    add_quiet_step_move(moves, square, 0, 1);
                }
                break;
            case Rook:
            case PromRook:
                add_quiet_slide_moves(moves, square, -1, 0);
                add_quiet_slide_moves(moves, square, 1, 0);
                add_quiet_slide_moves(moves, square, 0, -1);
                add_quiet_slide_moves(moves, square, 0, 1);
                if (piece.type() == PromRook) {
                    add_quiet_step_move(moves, square, -1, -1);
                    add_quiet_step_move(moves, square, -1, 1);
                    add_quiet_step_move(moves, square, 1, -1);
                    add_quiet_step_move(moves, square, 1, 1);
                }
                break;
            case King:
                add_quiet_step_move(moves, square, -1, -1);
                add_quiet_step_move(moves, square, -1, 0);
                add_quiet_step_move(moves, square, -1, 1);
                add_quiet_step_move(moves, square, 0, -1);
                add_quiet_step_move(moves, square, 0, 1);
                add_quiet_step_move(moves, square, 1, -1);
                add_quiet_step_move(moves, square, 1, 0);
                add_quiet_step_move(moves, square, 1, 1);
                break;
            default:
                break;
        }
    }

#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pseudo_ns += profile_elapsed_ns(pseudo_started);
    ++movegen_profile_data.pseudo_calls;
    movegen_profile_data.pseudo_moves += moves.count;
#endif
}

MoveList Position::generate_legal_moves() {
    return generate_legal_moves(true);
}

MoveList Position::generate_legal_moves(bool enforce_pawn_drop_mate) {
#ifdef RUTO_SEARCH_PROFILE
    ++movegen_profile_data.legal_calls;
#endif
    MoveList legal_moves;
#ifdef RUTO_SEARCH_PROFILE
    const auto safety_started = std::chrono::steady_clock::now();
#endif
    const KingSafety safety = king_safety(side_to_move_);
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.king_safety_ns += profile_elapsed_ns(safety_started);
    ++movegen_profile_data.king_safety_calls;
#endif
    // まず王手放置などを含む疑似合法手を作り、後段で反則を落とす。
    const auto pseudo_moves =
#ifndef RUTO_DISABLE_EVASION_GENERATION
        safety.in_check ? generate_evasion_pseudo_legal_moves() :
#endif
        generate_pseudo_legal_moves();

    for (int i = 0; i < pseudo_moves.count; ++i) {
        const Move& move = pseudo_moves.moves[i];
#ifdef RUTO_SEARCH_PROFILE
        bool legal = false;
        if (safety.in_check) {
            const auto candidate_started = std::chrono::steady_clock::now();
            legal = is_legal_candidate(move, enforce_pawn_drop_mate);
            movegen_profile_data.candidate_full_ns += profile_elapsed_ns(candidate_started);
            ++movegen_profile_data.candidate_full_calls;
        } else {
            const auto candidate_started = std::chrono::steady_clock::now();
            legal = is_legal_candidate_fast(move, enforce_pawn_drop_mate, safety.pinned);
            movegen_profile_data.candidate_fast_ns += profile_elapsed_ns(candidate_started);
            ++movegen_profile_data.candidate_fast_calls;
        }
#else
        const bool legal = safety.in_check
            ? is_legal_candidate(move, enforce_pawn_drop_mate)
            : is_legal_candidate_fast(move, enforce_pawn_drop_mate, safety.pinned);
#endif
        // 王手中は全手を実際に指して確認し、非王手時はピン情報で高速に判定する。
        if (legal) {
            legal_moves.push(move);
        }
    }

#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.legal_moves += legal_moves.count;
#endif
    return legal_moves;
}

bool Position::is_legal_candidate(const Move& move, bool enforce_pawn_drop_mate) {
    // 厳密判定。実際に手を進め、指した側の王が取られていないか確認する。
    const Color mover = side_to_move_;
    if (!move.is_drop()) {
        if (move.to < 0 || move.to >= 81 || move.from < 0 || move.from >= 81) {
            return false;
        }

        const Piece moving = board_[move.from];
        const Piece target = board_[move.to];
        if (moving.type() == Empty || moving.color() != side_to_move_) {
            return false;
        }
        if (target.type() == King) {
            return false;
        }
        if (!move.promote && must_promote(moving.type(), moving.color(), move.to)) {
            // 歩・香・桂が行き所のない段に進む場合は成りが必須。
            return false;
        }
        if (moving.type() == King) {
            return is_legal_king_move(move, moving, target);
        }
    }

    UndoState undo;
    if (!make_move(move, undo)) {
        return false;
    }

    const bool leaves_king_in_check = is_in_check(mover);
    unmake_move(move, undo);
    if (leaves_king_in_check) {
        return false;
    }

    if (enforce_pawn_drop_mate && is_pawn_drop_mate(move)) {
        return false;
    }

    return true;
}

bool Position::is_legal_candidate_fast(const Move& move, bool enforce_pawn_drop_mate,
                                       const std::array<bool, 81>& pinned) {
    // 非王手時向けの簡易判定。主に王の移動、一歩、ピン外しを確認する。
    if (move.is_drop()) {
        if (enforce_pawn_drop_mate && move.drop_type == Pawn && is_pawn_drop_mate(move)) {
            return false;
        }
        return true;
    }

    const Piece moving = board_[move.from];
    const Piece target = board_[move.to];
    if (target.type() == King) {
        return false;
    }

    if (moving.type() == King) {
        return is_legal_king_move(move, moving, target);
    }

    if (pinned[move.from] && !is_pinned_move_aligned(move.from, move.to, side_to_move_)) {
        return false;
    }

    return true;
}

bool Position::is_legal_king_move(const Move& move, Piece moving, Piece target) {
    // 王の移動だけは移動後の王位置で敵の利きを確認する必要がある。
    if (move.is_drop() || move.from < 0 || move.from >= 81 ||
        move.to < 0 || move.to >= 81) {
        return false;
    }
    if (target.type() != Empty && target.color() == moving.color()) {
        return false;
    }
    if (target.type() == King) {
        return false;
    }

    const int old_black_king = black_king_square_;
    const int old_white_king = white_king_square_;
    board_[move.from] = Piece{};
    board_[move.to] = moving;
    if (moving.color() == Black) {
        black_king_square_ = move.to;
    } else {
        white_king_square_ = move.to;
    }

    const bool legal = !is_in_check(moving.color());

    board_[move.from] = moving;
    board_[move.to] = target;
    black_king_square_ = old_black_king;
    white_king_square_ = old_white_king;
    return legal;
}

bool Position::violates_drop_rules(const Move& move) const {
    // 打ち歩詰め以外の持ち駒打ち反則を確認する。
    if (!move.is_drop() || move.to < 0 || move.to >= 81) {
        return true;
    }

    const int rank = move.to / 9;
    if ((move.drop_type == Pawn || move.drop_type == Lance) &&
        ((side_to_move_ == Black && rank == 0) || (side_to_move_ == White && rank == 8))) {
        return true;
    }
    if (move.drop_type == Knight &&
        ((side_to_move_ == Black && rank <= 1) || (side_to_move_ == White && rank >= 7))) {
        return true;
    }

    if (move.drop_type != Pawn) {
        return false;
    }

    const int file = move.to % 9;
    // 同じ筋に自分の未成歩がある歩打ちは二歩。
    for (int scan_rank = 0; scan_rank < 9; ++scan_rank) {
        const Piece piece = board_[scan_rank * 9 + file];
        if (piece.color() == side_to_move_ && piece.type() == Pawn) {
            return true;
        }
    }

    return false;
}

bool Position::must_promote(PieceType type, Color color, int to) const {
    // 次に動けなくなる段へ進む歩・香・桂は必ず成る。
    const int rank = to / 9;
    switch (type) {
        case Pawn:
        case Lance:
            return color == Black ? rank == 0 : rank == 8;
        case Knight:
            return color == Black ? rank <= 1 : rank >= 7;
        default:
            return false;
    }
}

bool Position::is_pawn_drop_mate(const Move& move) const {
    // 打ち歩詰め判定。歩を打って王手になり、相手に合法手がなければ反則。
#ifdef RUTO_SEARCH_PROFILE
    const auto pawn_drop_started = std::chrono::steady_clock::now();
    ++movegen_profile_data.pawn_drop_mate_calls;
#endif
    if (!move.is_drop() || move.drop_type != Pawn) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pawn_drop_mate_ns += profile_elapsed_ns(pawn_drop_started);
#endif
        return false;
    }

    const int defender_king = king_square(opposite(side_to_move_));
    const int forward = side_to_move_ == Black ? -1 : 1;
    if (defender_king < 0 || move.to + forward * 9 != defender_king) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pawn_drop_mate_ns += profile_elapsed_ns(pawn_drop_started);
#endif
        return false;
    }

    Position child = *this;
    if (!child.apply_move(move)) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pawn_drop_mate_ns += profile_elapsed_ns(pawn_drop_started);
#endif
        return false;
    }

    const Color defender = child.side_to_move_;
    if (!child.is_in_check(defender)) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.pawn_drop_mate_ns += profile_elapsed_ns(pawn_drop_started);
#endif
        return false;
    }

#ifdef RUTO_SEARCH_PROFILE
    ++movegen_profile_data.pawn_drop_mate_recursive_calls;
#endif
    const bool mate = child.generate_legal_moves(false).empty();
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.pawn_drop_mate_ns += profile_elapsed_ns(pawn_drop_started);
#endif
    return mate;
}

void Position::add_step_move(MoveList& moves, int from, int file_delta,
                             int rank_delta) const {
    // 1マスだけ動く駒の候補手を追加する。
    const int file = from % 9;
    const int rank = from / 9;
    const int to_file = file + file_delta;
    const int to_rank = rank + rank_delta;
    if (!is_inside(to_file, to_rank)) {
        return;
    }

    const int to = to_rank * 9 + to_file;
    const Piece target = board_[to];
    if (target.type() != Empty && target.color() == side_to_move_) {
        return;
    }
    add_move_with_optional_promotion(moves, from, to);
}

void Position::add_slide_moves(MoveList& moves, int from, int file_delta,
                               int rank_delta) const {
    // 飛・角・香のように一直線へ進む駒の候補手を追加する。
    int file = from % 9 + file_delta;
    int rank = from / 9 + rank_delta;
    while (is_inside(file, rank)) {
        const int to = rank * 9 + file;
        const Piece target = board_[to];
        if (target.type() != Empty && target.color() == side_to_move_) {
            break;
        }

        add_move_with_optional_promotion(moves, from, to);
        if (target.type() != Empty) {
            break;
        }

        file += file_delta;
        rank += rank_delta;
    }
}

void Position::add_move_with_optional_promotion(MoveList& moves, int from,
                                                int to) const {
    // 成れる手は不成と成りの両方を候補にし、成り必須なら成りだけにする。
    const Piece moving = board_[from];
    const bool promotion_available = can_promote(moving.type()) &&
        (is_promotion_zone(moving.color(), from) || is_promotion_zone(moving.color(), to));
    const bool promotion_required = must_promote(moving.type(), moving.color(), to);

    if (!promotion_required) {
        moves.push(Move{from, to, Empty, false});
    }
    if (promotion_available) {
        moves.push(Move{from, to, Empty, true});
    }
}

void Position::add_tactical_step_move(MoveList& moves, int from, int file_delta,
                                      int rank_delta) const {
    const int file = from % 9;
    const int rank = from / 9;
    const int to_file = file + file_delta;
    const int to_rank = rank + rank_delta;
    if (!is_inside(to_file, to_rank)) {
        return;
    }

    const int to = to_rank * 9 + to_file;
    const Piece target = board_[to];
    if (target.type() != Empty && target.color() == side_to_move_) {
        return;
    }
    add_tactical_move(moves, from, to);
}

void Position::add_tactical_slide_moves(MoveList& moves, int from, int file_delta,
                                        int rank_delta) const {
    int file = from % 9 + file_delta;
    int rank = from / 9 + rank_delta;
    while (is_inside(file, rank)) {
        const int to = rank * 9 + file;
        const Piece target = board_[to];
        if (target.type() != Empty && target.color() == side_to_move_) {
            break;
        }

        add_tactical_move(moves, from, to);
        if (target.type() != Empty) {
            break;
        }

        file += file_delta;
        rank += rank_delta;
    }
}

void Position::add_tactical_move(MoveList& moves, int from, int to) const {
    const Piece moving = board_[from];
    const Piece target = board_[to];
    const bool is_capture = target.type() != Empty;
    const bool promotion_available = can_promote(moving.type()) &&
        (is_promotion_zone(moving.color(), from) || is_promotion_zone(moving.color(), to));
    const bool promotion_required = must_promote(moving.type(), moving.color(), to);

    if (is_capture && !promotion_required) {
        moves.push(Move{from, to, Empty, false});
    }
    if (promotion_available) {
        moves.push(Move{from, to, Empty, true});
    }
}

void Position::add_quiet_step_move(MoveList& moves, int from, int file_delta,
                                   int rank_delta) const {
    const int file = from % 9;
    const int rank = from / 9;
    const int to_file = file + file_delta;
    const int to_rank = rank + rank_delta;
    if (!is_inside(to_file, to_rank)) {
        return;
    }

    const int to = to_rank * 9 + to_file;
    const Piece target = board_[to];
    if (target.type() != Empty && target.color() == side_to_move_) {
        return;
    }
    add_quiet_move(moves, from, to);
}

void Position::add_quiet_slide_moves(MoveList& moves, int from, int file_delta,
                                     int rank_delta) const {
    int file = from % 9 + file_delta;
    int rank = from / 9 + rank_delta;
    while (is_inside(file, rank)) {
        const int to = rank * 9 + file;
        const Piece target = board_[to];
        if (target.type() != Empty && target.color() == side_to_move_) {
            break;
        }

        add_quiet_move(moves, from, to);
        if (target.type() != Empty) {
            break;
        }

        file += file_delta;
        rank += rank_delta;
    }
}

void Position::add_quiet_move(MoveList& moves, int from, int to) const {
    const Piece moving = board_[from];
    const Piece target = board_[to];
    if (target.type() != Empty || must_promote(moving.type(), moving.color(), to)) {
        return;
    }
    moves.push(Move{from, to, Empty, false});
}

void Position::add_evasion_piece_moves(MoveList& moves, int from,
                                       const std::array<bool, 81>& response_squares) const {
    // 王手中は王以外の手を「王手駒を取る」「利きを遮る」候補だけに絞る。
    const Piece piece = board_[from];
    const int forward = piece.color() == Black ? -1 : 1;
    switch (piece.type()) {
        case Pawn:
            add_evasion_step_move(moves, from, 0, forward, response_squares);
            break;
        case Lance:
            add_evasion_slide_moves(moves, from, 0, forward, response_squares);
            break;
        case Knight:
            add_evasion_step_move(moves, from, -1, forward * 2, response_squares);
            add_evasion_step_move(moves, from, 1, forward * 2, response_squares);
            break;
        case Silver:
            add_evasion_step_move(moves, from, -1, forward, response_squares);
            add_evasion_step_move(moves, from, 0, forward, response_squares);
            add_evasion_step_move(moves, from, 1, forward, response_squares);
            add_evasion_step_move(moves, from, -1, -forward, response_squares);
            add_evasion_step_move(moves, from, 1, -forward, response_squares);
            break;
        case Gold:
        case PromPawn:
        case PromLance:
        case PromKnight:
        case PromSilver:
            add_evasion_step_move(moves, from, -1, forward, response_squares);
            add_evasion_step_move(moves, from, 0, forward, response_squares);
            add_evasion_step_move(moves, from, 1, forward, response_squares);
            add_evasion_step_move(moves, from, -1, 0, response_squares);
            add_evasion_step_move(moves, from, 1, 0, response_squares);
            add_evasion_step_move(moves, from, 0, -forward, response_squares);
            break;
        case Bishop:
        case PromBishop:
            add_evasion_slide_moves(moves, from, -1, -1, response_squares);
            add_evasion_slide_moves(moves, from, -1, 1, response_squares);
            add_evasion_slide_moves(moves, from, 1, -1, response_squares);
            add_evasion_slide_moves(moves, from, 1, 1, response_squares);
            if (piece.type() == PromBishop) {
                add_evasion_step_move(moves, from, -1, 0, response_squares);
                add_evasion_step_move(moves, from, 1, 0, response_squares);
                add_evasion_step_move(moves, from, 0, -1, response_squares);
                add_evasion_step_move(moves, from, 0, 1, response_squares);
            }
            break;
        case Rook:
        case PromRook:
            add_evasion_slide_moves(moves, from, -1, 0, response_squares);
            add_evasion_slide_moves(moves, from, 1, 0, response_squares);
            add_evasion_slide_moves(moves, from, 0, -1, response_squares);
            add_evasion_slide_moves(moves, from, 0, 1, response_squares);
            if (piece.type() == PromRook) {
                add_evasion_step_move(moves, from, -1, -1, response_squares);
                add_evasion_step_move(moves, from, -1, 1, response_squares);
                add_evasion_step_move(moves, from, 1, -1, response_squares);
                add_evasion_step_move(moves, from, 1, 1, response_squares);
            }
            break;
        default:
            break;
    }
}

void Position::add_evasion_step_move(MoveList& moves, int from, int file_delta,
                                     int rank_delta,
                                     const std::array<bool, 81>& response_squares) const {
    const int file = from % 9 + file_delta;
    const int rank = from / 9 + rank_delta;
    if (!is_inside(file, rank)) {
        return;
    }
    add_evasion_move(moves, from, rank * 9 + file, response_squares);
}

void Position::add_evasion_slide_moves(MoveList& moves, int from, int file_delta,
                                       int rank_delta,
                                       const std::array<bool, 81>& response_squares) const {
    int file = from % 9 + file_delta;
    int rank = from / 9 + rank_delta;
    while (is_inside(file, rank)) {
        const int to = rank * 9 + file;
        const Piece target = board_[to];
        if (target.type() != Empty && target.color() == side_to_move_) {
            break;
        }
        add_evasion_move(moves, from, to, response_squares);
        if (target.type() != Empty) {
            break;
        }
        file += file_delta;
        rank += rank_delta;
    }
}

void Position::add_evasion_move(MoveList& moves, int from, int to,
                                const std::array<bool, 81>& response_squares) const {
    if (!response_squares[to]) {
        return;
    }
    const Piece target = board_[to];
    if (target.type() != Empty && target.color() == side_to_move_) {
        return;
    }
    add_move_with_optional_promotion(moves, from, to);
}

void Position::add_evasion_drop_moves(MoveList& moves,
                                      const std::array<bool, 81>& response_squares) const {
    const auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
    constexpr PieceType hand_types[] = {Pawn, Lance, Knight, Silver, Gold, Bishop, Rook};
    bool pawn_file[9] = {};
    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.color() == side_to_move_ && piece.type() == Pawn) {
            pawn_file[square % 9] = true;
        }
    }

    for (int i = 0; i < 7; ++i) {
        if (hand[i] <= 0) {
            continue;
        }
        const PieceType type = hand_types[i];
        for (int to = 0; to < 81; ++to) {
            if (!response_squares[to] || board_[to].type() != Empty) {
                continue;
            }
            const int rank = to / 9;
            if ((type == Pawn || type == Lance) &&
                ((side_to_move_ == Black && rank == 0) ||
                 (side_to_move_ == White && rank == 8))) {
                continue;
            }
            if (type == Knight &&
                ((side_to_move_ == Black && rank <= 1) ||
                 (side_to_move_ == White && rank >= 7))) {
                continue;
            }
            if (type == Pawn && pawn_file[to % 9]) {
                continue;
            }
            moves.push(Move{-1, to, type, false});
        }
    }
}

void Position::add_drop_moves(MoveList& moves) const {
#ifdef RUTO_SEARCH_PROFILE
    const auto drop_started = std::chrono::steady_clock::now();
    ++movegen_profile_data.drop_generation_calls;
#endif
    const auto& hand = side_to_move_ == Black ? black_hand_ : white_hand_;
    constexpr PieceType hand_types[] = {Pawn, Lance, Knight, Silver, Gold, Bishop, Rook};
    // 持ち駒がなければ打つ手は存在しない。
    bool has_hand = false;
    for (int i = 0; i < 7; ++i) {
        if (hand[i] > 0) {
            has_hand = true;
            break;
        }
    }
    if (!has_hand) {
#ifdef RUTO_SEARCH_PROFILE
        movegen_profile_data.drop_generation_ns += profile_elapsed_ns(drop_started);
#endif
        return;
    }

    std::array<std::int8_t, 81> empty_squares;
    int empty_count = 0;
    bool pawn_file[9] = {};

    // 空きマス一覧と二歩判定用の自歩の筋を先に集める。
    for (int square = 0; square < 81; ++square) {
        const Piece piece = board_[square];
        if (piece.type() == Empty) {
            empty_squares[empty_count++] = static_cast<std::int8_t>(square);
        } else if (piece.color() == side_to_move_ && piece.type() == Pawn) {
            pawn_file[square % 9] = true;
        }
    }

    for (int i = 0; i < 7; ++i) {
        if (hand[i] <= 0) {
            continue;
        }

        const PieceType type = hand_types[i];
        for (int j = 0; j < empty_count; ++j) {
            const int to = empty_squares[j];
            const int rank = to / 9;
            // 行き所のない段への歩・香・桂打ちは候補から除外する。
            if ((type == Pawn || type == Lance) &&
                ((side_to_move_ == Black && rank == 0) ||
                 (side_to_move_ == White && rank == 8))) {
                continue;
            }
            if (type == Knight &&
                ((side_to_move_ == Black && rank <= 1) ||
                 (side_to_move_ == White && rank >= 7))) {
                continue;
            }
            if (type == Pawn && pawn_file[to % 9]) {
                continue;
            }
            moves.push(Move{-1, to, type, false});
        }
    }
#ifdef RUTO_SEARCH_PROFILE
    movegen_profile_data.drop_generation_ns += profile_elapsed_ns(drop_started);
#endif
}


}  // namespace ruto
