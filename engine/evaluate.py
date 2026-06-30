import cshogi

WHITE_PIECE_OFFSET = 16

PIECE_VALUES = {
    cshogi.PAWN: 100,
    cshogi.LANCE: 300,
    cshogi.KNIGHT: 300,
    cshogi.SILVER: 500,
    cshogi.GOLD: 600,
    cshogi.BISHOP: 800,
    cshogi.ROOK: 1000,
    cshogi.KING: 0,
    cshogi.PROM_PAWN: 600,
    cshogi.PROM_LANCE: 600,
    cshogi.PROM_KNIGHT: 600,
    cshogi.PROM_SILVER: 600,
    cshogi.PROM_BISHOP: 1100,
    cshogi.PROM_ROOK: 1300,
}

PIECE_SCORES = [0] * len(cshogi.PIECES)
for piece in cshogi.PIECES:
    if piece == cshogi.NONE:
        continue

    piece_type = cshogi.piece_to_piece_type(piece)
    value = PIECE_VALUES.get(piece_type, 0)
    PIECE_SCORES[piece] = -value if piece > WHITE_PIECE_OFFSET else value

HAND_PIECE_VALUES = [
    PIECE_VALUES[cshogi.hand_piece_to_piece_type(hand_piece)]
    for hand_piece in cshogi.HAND_PIECES
]

PIECE_SCORES = tuple(PIECE_SCORES)
HAND_PIECE_VALUES = tuple(HAND_PIECE_VALUES)


def evaluate(board: cshogi.Board) -> int:
    """先手有利なら正、後手有利なら負。駒得だけを見る軽量評価。"""
    score = 0
    piece_scores = PIECE_SCORES

    for piece in board.pieces:
        score += piece_scores[piece]

    black_hand, white_hand = board.pieces_in_hand
    hand_values = HAND_PIECE_VALUES
    for hand_piece, value in enumerate(hand_values):
        score += black_hand[hand_piece] * value
        score -= white_hand[hand_piece] * value

    return score
