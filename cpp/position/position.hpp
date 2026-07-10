#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ruto {

constexpr int MaxMoves = 640;

class Searcher;
class MovePicker;

enum Color : std::uint8_t {
    Black = 0,
    White = 1,
};

enum PieceType : std::uint8_t {
    Empty = 0,
    Pawn = 1,
    Lance = 2,
    Knight = 3,
    Silver = 4,
    Bishop = 5,
    Rook = 6,
    Gold = 7,
    King = 8,
    PromPawn = 9,
    PromLance = 10,
    PromKnight = 11,
    PromSilver = 12,
    PromBishop = 13,
    PromRook = 14,
};

// 盤上の駒は色と種類を1バイトに詰めて保持する。
// 上位4bitを色、下位4bitを駒種にすることで配列コピーを軽くしている。
struct Piece {
    std::uint8_t code = 0;

    constexpr Piece(Color color_value = Black, PieceType type_value = Empty)
        : code(static_cast<std::uint8_t>(
              (static_cast<std::uint8_t>(color_value) << 4) |
              static_cast<std::uint8_t>(type_value))) {}

    constexpr Color color() const {
        return static_cast<Color>((code >> 4) & 0x01);
    }

    constexpr PieceType type() const {
        return static_cast<PieceType>(code & 0x0f);
    }

    void set_type(PieceType type_value) {
        code = static_cast<std::uint8_t>((code & 0xf0) | static_cast<std::uint8_t>(type_value));
    }
};

// from/toは0..80の盤内インデックス。drop_typeがEmpty以外なら持ち駒打ち。
struct Move {
    std::int8_t from;
    std::int8_t to;
    PieceType drop_type;
    bool promote;

    Move() = default;
    Move(int from_value, int to_value, PieceType drop_type_value, bool promote_value)
        : from(static_cast<std::int8_t>(from_value)),
          to(static_cast<std::int8_t>(to_value)),
          drop_type(drop_type_value),
          promote(promote_value) {}

    bool is_drop() const { return drop_type != Empty; }
};

// 探索中に大量に作るため、std::vectorではなく固定長配列で手リストを持つ。
struct MoveList {
    std::array<Move, MaxMoves> moves;
    int count;

    MoveList() : count(0) {}

    void push(const Move& move) {
        if (count < MaxMoves) {
            moves[count++] = move;
        }
    }

    bool empty() const { return count == 0; }
    int size() const { return count; }
    const Move& front() const { return moves[0]; }
    const Move* begin() const { return moves.data(); }
    const Move* end() const { return moves.data() + count; }
};

// make_moveで変更した状態をunmake_moveで戻すための退避データ。
struct UndoState {
    Piece from_piece{};
    Piece to_piece{};
    std::int8_t hand_index = -1;
    std::uint8_t hand_count = 0;
    bool hand_is_black = true;
    Color side_to_move = Black;
    std::int8_t black_king_square = -1;
    std::int8_t white_king_square = -1;
    int material_score = 0;
    std::uint64_t hash_key = 0;
};

class Position {
public:
    Position();

    void set_startpos();
    bool set_position_command(const std::string& command);
    bool set_sfen(const std::string& board_part, const std::string& side_part,
                  const std::string& hand_part);
    bool apply_usi_move(const std::string& move);
    bool apply_move(const Move& move);
    bool make_move(const Move& move, UndoState& undo);
    void unmake_move(const Move& move, const UndoState& undo);
    MoveList generate_pseudo_legal_moves() const;
    MoveList generate_tactical_pseudo_legal_moves() const;
    MoveList generate_quiet_pseudo_legal_moves() const;
    MoveList generate_evasion_pseudo_legal_moves() const;
    MoveList generate_legal_moves();
    std::string move_to_usi(const Move& move) const;

    int material_score() const;
    Color side_to_move() const { return side_to_move_; }

private:
    friend class Searcher;
    friend class MovePicker;

    // 王手状態とピンされている駒をまとめて返し、合法手判定を高速化する。
    struct KingSafety {
        bool in_check = false;
        std::array<bool, 81> pinned{};
    };

    // 盤はSFEN/USIの9x9をrank*9+fileで一次元化して持つ。
    std::array<Piece, 81> board_{};
    // 持ち駒は歩,香,桂,銀,金,角,飛の順。王は持ち駒にならない。
    std::array<std::uint8_t, 8> black_hand_{};
    std::array<std::uint8_t, 8> white_hand_{};
    Color side_to_move_ = Black;
    std::int8_t black_king_square_ = -1;
    std::int8_t white_king_square_ = -1;
    int material_score_ = 0;
    // 局面ハッシュは探索の置換表で同一局面を見つけるために使う。
    std::uint64_t hash_key_ = 0;

    // 入出力・盤面初期化。
    void clear();
    void refresh_hash_key();
    bool parse_board(const std::string& board_part);
    bool parse_hands(const std::string& hand_part);
    bool apply_normal_move(const std::string& move);
    bool apply_drop_move(const std::string& move);
    // 指し手生成。疑似合法手を作ってから王手放置などを取り除く。
    void add_step_move(MoveList& moves, int from, int file_delta,
                       int rank_delta) const;
    void add_slide_moves(MoveList& moves, int from, int file_delta,
                         int rank_delta) const;
    void add_move_with_optional_promotion(MoveList& moves, int from,
                                          int to) const;
    void add_tactical_step_move(MoveList& moves, int from, int file_delta,
                                int rank_delta) const;
    void add_tactical_slide_moves(MoveList& moves, int from, int file_delta,
                                  int rank_delta) const;
    void add_tactical_move(MoveList& moves, int from, int to) const;
    void add_quiet_step_move(MoveList& moves, int from, int file_delta,
                             int rank_delta) const;
    void add_quiet_slide_moves(MoveList& moves, int from, int file_delta,
                               int rank_delta) const;
    void add_quiet_move(MoveList& moves, int from, int to) const;
    void generate_tactical_pseudo_legal_moves(
        MoveList& moves,
        std::array<std::int8_t, 81>& piece_squares,
        int& piece_count
    ) const;
    void generate_quiet_pseudo_legal_moves_from_squares(
        MoveList& moves,
        const std::array<std::int8_t, 81>& piece_squares,
        int piece_count
    ) const;
    void add_evasion_piece_moves(MoveList& moves, int from,
                                 const std::array<bool, 81>& response_squares) const;
    void add_evasion_step_move(MoveList& moves, int from, int file_delta,
                               int rank_delta,
                               const std::array<bool, 81>& response_squares) const;
    void add_evasion_slide_moves(MoveList& moves, int from, int file_delta,
                                 int rank_delta,
                                 const std::array<bool, 81>& response_squares) const;
    void add_evasion_move(MoveList& moves, int from, int to,
                          const std::array<bool, 81>& response_squares) const;
    void add_evasion_drop_moves(MoveList& moves,
                                const std::array<bool, 81>& response_squares) const;
    void add_drop_moves(MoveList& moves) const;
    MoveList generate_legal_moves(bool enforce_pawn_drop_mate);
    // 反則・王手・攻撃判定。
    bool is_legal_candidate(const Move& move, bool enforce_pawn_drop_mate);
    bool is_legal_candidate_fast(const Move& move, bool enforce_pawn_drop_mate,
                                 const std::array<bool, 81>& pinned);
    bool is_legal_king_move(const Move& move, Piece moving, Piece target);
    bool violates_drop_rules(const Move& move) const;
    bool must_promote(PieceType type, Color color, int to) const;
    bool is_pawn_drop_mate(const Move& move) const;
    KingSafety king_safety(Color color) const;
    bool is_pinned_move_aligned(int from, int to, Color color) const;
    bool is_pin_slider(PieceType type, Color attacker, int file_delta,
                       int rank_delta) const;
    bool is_in_check(Color color) const;
    bool is_square_attacked(int square, Color by_color) const;
    bool attacks_square_from(int from, Piece piece, int target) const;
    bool move_gives_direct_check(const Move& move) const;
    bool attacks_step(int from, int target, int file_delta, int rank_delta) const;
    bool attacks_slide(int from, int target, int file_delta, int rank_delta) const;
    int king_square(Color color) const;
    bool can_promote(PieceType type) const;
    bool is_promotion_zone(Color color, int square) const;
    bool is_inside(int file, int rank) const;

    // USI/SFEN表記と内部表現の変換。
    int square_from_usi(const std::string& square) const;
    std::string square_to_usi(int square) const;
    int hand_index(PieceType type) const;
    PieceType piece_type_from_sfen(char piece) const;
    PieceType piece_type_from_drop(char piece) const;
    PieceType promote(PieceType type) const;
    PieceType unpromote(PieceType type) const;
    int piece_value(PieceType type) const;
};

std::vector<std::string> split_tokens(const std::string& text);

}  // namespace ruto
