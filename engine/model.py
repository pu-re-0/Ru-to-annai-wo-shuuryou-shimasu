from collections.abc import Callable
from pathlib import Path

import numpy as np

from engine.features import FEATURE_SIZE


class ModelLoadError(ValueError):
    pass


def load_linear_predictor(path: str | Path) -> Callable[[np.ndarray], np.ndarray]:
    model_path = Path(path)
    if not model_path:
        raise ModelLoadError("model path is empty")

    try:
        data = np.load(model_path)
    except (OSError, ValueError) as exc:
        raise ModelLoadError(f"could not load model: {model_path}") from exc

    try:
        if not hasattr(data, "files"):
            raise ModelLoadError("model must be a .npz file")
        if "weights" not in data.files:
            raise ModelLoadError("model must contain a weights array")

        weights = np.asarray(data["weights"], dtype=np.float32)
        if weights.shape == (FEATURE_SIZE, 1):
            weights = weights.reshape(FEATURE_SIZE)
        if weights.shape != (FEATURE_SIZE,):
            raise ModelLoadError(
                f"weights must have shape ({FEATURE_SIZE},), got {weights.shape}"
            )

        bias = np.asarray(data["bias"], dtype=np.float32) if "bias" in data else 0.0
    finally:
        if hasattr(data, "close"):
            data.close()

    if np.asarray(bias).shape not in {(), (1,)}:
        raise ModelLoadError("bias must be a scalar")
    bias_value = float(np.asarray(bias).reshape(-1)[0]) if np.asarray(bias).size else 0.0

    def predictor(features: np.ndarray) -> np.ndarray:
        if features.ndim != 2 or features.shape[1] != FEATURE_SIZE:
            raise ValueError(
                f"features must have shape (n, {FEATURE_SIZE}), got {features.shape}"
            )
        return features.astype(np.float32, copy=False) @ weights + bias_value

    return predictor
