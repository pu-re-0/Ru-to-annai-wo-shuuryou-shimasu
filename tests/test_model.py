import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

import cshogi
import numpy as np

from engine.features import FEATURE_SIZE, encode_candidate_features
from engine.guided import ModelMovePolicy
from engine.model import ModelLoadError, load_linear_predictor


class LinearModelTest(unittest.TestCase):
    def test_load_linear_predictor_scores_candidate_features(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            model_path = Path(tmpdir) / "model.npz"
            weights = np.zeros(FEATURE_SIZE, dtype=np.float32)
            weights[-4] = 100.0
            np.savez(model_path, weights=weights, bias=np.array(3.0, dtype=np.float32))

            board = cshogi.Board()
            moves = list(board.legal_moves)[:3]
            features = encode_candidate_features(board, moves)
            predictor = load_linear_predictor(model_path)

            scores = predictor(features)

            self.assertEqual(scores.shape, (3,))
            np.testing.assert_allclose(scores, features[:, -4] * 100.0 + 3.0)

    def test_invalid_weight_shape_raises_model_load_error(self) -> None:
        with tempfile.TemporaryDirectory() as tmpdir:
            model_path = Path(tmpdir) / "bad_model.npz"
            np.savez(model_path, weights=np.zeros(3, dtype=np.float32))

            with self.assertRaises(ModelLoadError):
                load_linear_predictor(model_path)

    def test_model_policy_falls_back_when_predictor_fails(self) -> None:
        board = cshogi.Board()
        moves = list(board.legal_moves)[:3]

        def broken_predictor(features: np.ndarray) -> np.ndarray:
            raise RuntimeError("broken")

        ranked = ModelMovePolicy(broken_predictor).rank_moves(board, moves)

        self.assertEqual(len(ranked), len(moves))
        self.assertTrue(all(scored.move in moves for scored in ranked))


class UsiModelOptionTest(unittest.TestCase):
    def test_usi_prints_guided_model_options(self) -> None:
        process = subprocess.run(
            [sys.executable, "main.py"],
            input="usi\nquit\n",
            text=True,
            capture_output=True,
            check=True,
            timeout=5,
        )

        self.assertIn(
            "option name GuidedPolicy type combo default shallow var shallow var model",
            process.stdout,
        )
        self.assertIn("option name ModelPath type string default", process.stdout)


if __name__ == "__main__":
    unittest.main()
