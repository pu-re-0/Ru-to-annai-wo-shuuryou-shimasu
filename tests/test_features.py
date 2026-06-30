import unittest

import cshogi
import numpy as np

from engine.features import FEATURE_SIZE, encode_candidate_features, encode_move_features
from engine.guided import ModelMovePolicy


class FeatureEncodingTest(unittest.TestCase):
    def test_encode_move_features_has_fixed_shape(self) -> None:
        board = cshogi.Board()
        move = next(iter(board.legal_moves))

        features = encode_move_features(board, move)

        self.assertEqual(features.shape, (FEATURE_SIZE,))
        self.assertEqual(features.dtype, np.float32)

    def test_encode_candidate_features_matches_move_count(self) -> None:
        board = cshogi.Board()
        moves = list(board.legal_moves)[:5]

        features = encode_candidate_features(board, moves)

        self.assertEqual(features.shape, (5, FEATURE_SIZE))

    def test_drop_move_features_mark_drop(self) -> None:
        board = cshogi.Board()
        board.set_sfen("lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b R 1")
        drop = next(move for move in board.legal_moves if cshogi.move_is_drop(move))

        features = encode_move_features(board, drop)

        self.assertEqual(features[-2], 1.0)
        self.assertEqual(features[-1], 0.0)


class ModelMovePolicyTest(unittest.TestCase):
    def test_predictor_scores_rank_moves(self) -> None:
        board = cshogi.Board()
        moves = list(board.legal_moves)[:3]

        def predictor(features: np.ndarray) -> np.ndarray:
            return np.array([0, 100, 10], dtype=np.float32)

        ranked = ModelMovePolicy(predictor).rank_moves(board, moves)

        self.assertEqual(ranked[0].move, moves[1])


if __name__ == "__main__":
    unittest.main()
