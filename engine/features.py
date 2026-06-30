import numpy as np
import cshogi


BOARD_FEATURE_SIZE = 81
HAND_FEATURE_SIZE = len(cshogi.HAND_PIECES) * 2
SIDE_TO_MOVE_FEATURE_SIZE = 1
MOVE_FEATURE_SIZE = 5
FEATURE_SIZE = (
    BOARD_FEATURE_SIZE
    + HAND_FEATURE_SIZE
    + SIDE_TO_MOVE_FEATURE_SIZE
    + MOVE_FEATURE_SIZE
)


def encode_move_features(board: cshogi.Board, move: int) -> np.ndarray:
    features = np.zeros(FEATURE_SIZE, dtype=np.float32)
    offset = 0

    for square, piece in enumerate(board.pieces):
        features[offset + square] = _normalize_piece(piece)
    offset += BOARD_FEATURE_SIZE

    black_hand, white_hand = board.pieces_in_hand
    for i, hand_piece in enumerate(cshogi.HAND_PIECES):
        max_count = cshogi.MAX_PIECES_IN_HAND[hand_piece]
        features[offset + i] = black_hand[hand_piece] / max_count
        features[offset + len(cshogi.HAND_PIECES) + i] = white_hand[hand_piece] / max_count
    offset += HAND_FEATURE_SIZE

    features[offset] = 1.0 if board.turn == cshogi.BLACK else -1.0
    offset += SIDE_TO_MOVE_FEATURE_SIZE

    if cshogi.move_is_drop(move):
        features[offset] = -1.0
        features[offset + 1] = _normalize_square(cshogi.move_to(move))
        features[offset + 2] = _normalize_hand_piece(cshogi.move_drop_hand_piece(move))
        features[offset + 3] = 1.0
        features[offset + 4] = 0.0
    else:
        features[offset] = _normalize_square(cshogi.move_from(move))
        features[offset + 1] = _normalize_square(cshogi.move_to(move))
        features[offset + 2] = 0.0
        features[offset + 3] = 0.0
        features[offset + 4] = 1.0 if cshogi.move_is_promotion(move) else 0.0

    return features


def encode_candidate_features(board: cshogi.Board, moves: list[int]) -> np.ndarray:
    if not moves:
        return np.zeros((0, FEATURE_SIZE), dtype=np.float32)

    return np.stack([encode_move_features(board, move) for move in moves])


def _normalize_piece(piece: int) -> float:
    if piece == cshogi.NONE:
        return 0.0

    return piece / max(cshogi.PIECES)


def _normalize_square(square: int) -> float:
    return square / 80.0


def _normalize_hand_piece(hand_piece: int) -> float:
    return hand_piece / max(cshogi.HAND_PIECES)
