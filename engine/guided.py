import time
from collections.abc import Callable
from dataclasses import dataclass, field
from threading import Lock

import cshogi
import numpy as np

from engine.evaluate import evaluate
from engine.features import encode_candidate_features
from engine.search import (
    DEFAULT_MAX_DEPTH,
    INF,
    InfoCallback,
    MoveOrdering,
    SearchInfo,
    SearchLimits,
    SearchResult,
    Searcher,
)


@dataclass(frozen=True)
class GuidedSearchConfig:
    root_width: int = 5
    branch_width: int = 2
    verify_depth: int = 2
    drop_threshold_cp: int = 300
    shallow_depth: int = 1
    shallow_preselect_width: int = 8
    shallow_time_limit: float = 0.03
    shallow_time_ratio: float = 0.02


@dataclass(frozen=True)
class ScoredMove:
    move: int
    score: int


@dataclass(frozen=True)
class GuidedLine:
    root_move: int
    score: int
    pv: list[int] = field(default_factory=list)
    pruned: bool = False


class MovePolicy:
    @property
    def nodes(self) -> int:
        return 0

    def reset_nodes(self) -> None:
        pass

    def rank_moves(
        self,
        board: cshogi.Board,
        moves: list[int],
        stop_requested: Callable[[], bool] | None = None,
    ) -> list[ScoredMove]:
        raise NotImplementedError


class ShallowSearchMovePolicy(MovePolicy):
    def __init__(
        self,
        shallow_depth: int = 1,
        preselect_width: int = 8,
        time_limit: float = 0.03,
        move_ordering: MoveOrdering | None = None,
    ):
        self.shallow_depth = max(0, shallow_depth)
        self.preselect_width = max(1, preselect_width)
        self.time_limit = max(0.005, time_limit)
        self.move_ordering = move_ordering or MoveOrdering()
        self._nodes = 0

    @property
    def nodes(self) -> int:
        return self._nodes

    def reset_nodes(self) -> None:
        self._nodes = 0

    def configure_search_budget(self, shallow_depth: int, time_limit: float) -> None:
        self.shallow_depth = max(0, shallow_depth)
        self.time_limit = max(0.005, time_limit)

    def rank_moves(
        self,
        board: cshogi.Board,
        moves: list[int],
        stop_requested: Callable[[], bool] | None = None,
    ) -> list[ScoredMove]:
        ordered = self.move_ordering.order(board, moves)
        preselected = ordered[: self.preselect_width]
        ranked: list[ScoredMove] = []

        for move in preselected:
            if stop_requested is not None and stop_requested():
                break

            board.push(move)
            score = self._score_after_move(board)
            board.pop()
            score += self.move_ordering.score(board, move)
            ranked.append(ScoredMove(move, score))

        for move in ordered[self.preselect_width :]:
            ranked.append(ScoredMove(move, self.move_ordering.score(board, move)))

        return sorted(ranked, key=lambda scored: scored.score, reverse=True)

    def _score_after_move(self, board: cshogi.Board) -> int:
        if board.is_game_over():
            return INF

        if self.shallow_depth <= 0:
            return -self._evaluate_for_side_to_move(board)

        searcher = Searcher(self.move_ordering)
        result = searcher.search(
            board,
            SearchLimits(time_limit=self.time_limit, max_depth=self.shallow_depth),
        )
        self._nodes += result.nodes
        return -result.score

    def _evaluate_for_side_to_move(self, board: cshogi.Board) -> int:
        score = evaluate(board)
        return score if board.turn == cshogi.BLACK else -score


class ModelMovePolicy(MovePolicy):
    def __init__(
        self,
        predictor: Callable[[np.ndarray], np.ndarray] | None = None,
        fallback: MovePolicy | None = None,
    ):
        self.predictor = predictor
        self.fallback = fallback or ShallowSearchMovePolicy(shallow_depth=0)

    @property
    def nodes(self) -> int:
        return self.fallback.nodes

    def reset_nodes(self) -> None:
        self.fallback.reset_nodes()

    def rank_moves(
        self,
        board: cshogi.Board,
        moves: list[int],
        stop_requested: Callable[[], bool] | None = None,
    ) -> list[ScoredMove]:
        if self.predictor is None:
            return self.fallback.rank_moves(board, moves, stop_requested)

        features = encode_candidate_features(board, moves)
        try:
            predictions = self.predictor(features)
        except Exception:
            return self.fallback.rank_moves(board, moves, stop_requested)

        scored_moves = [
            ScoredMove(move, int(score))
            for move, score in zip(moves, predictions, strict=False)
        ]
        if len(scored_moves) != len(moves):
            return self.fallback.rank_moves(board, moves, stop_requested)

        return sorted(scored_moves, key=lambda scored: scored.score, reverse=True)


class GuidedSearcher:
    def __init__(
        self,
        config: GuidedSearchConfig | None = None,
        policy: MovePolicy | None = None,
        verifier: Searcher | None = None,
        string_callback: Callable[[str], None] | None = None,
    ):
        self.config = config or GuidedSearchConfig()
        self.policy = policy or ShallowSearchMovePolicy(
            shallow_depth=self.config.shallow_depth,
            preselect_width=self.config.shallow_preselect_width,
            time_limit=self.config.shallow_time_limit,
        )
        self.verifier = verifier or Searcher()
        self.string_callback = string_callback
        self._lock = Lock()
        self._stop_requested = False
        self._start_time = 0.0
        self._deadline = 0.0
        self._nodes = 0

    @property
    def nodes(self) -> int:
        return self._nodes

    def request_stop(self) -> None:
        with self._lock:
            self._stop_requested = True
        self.verifier.request_stop()

    def search_best_move(
        self,
        board: cshogi.Board,
        time_limit: float = 1.0,
        info_callback: InfoCallback | None = None,
        max_depth: int = DEFAULT_MAX_DEPTH,
    ) -> int:
        result = self.search(
            board,
            SearchLimits(time_limit=time_limit, max_depth=max_depth),
            info_callback,
        )
        return result.best_move

    def search(
        self,
        board: cshogi.Board,
        limits: SearchLimits | None = None,
        info_callback: InfoCallback | None = None,
    ) -> SearchResult:
        limits = limits or SearchLimits()
        self._start_time = time.time()
        self._deadline = self._start_time + limits.time_limit
        self._nodes = 0

        with self._lock:
            self._stop_requested = False

        self.policy.reset_nodes()
        self._configure_policy_budget(limits)
        self._emit_string(
            "guided "
            f"root_width {self.config.root_width} "
            f"branch_width {self.config.branch_width} "
            f"verify_depth {self.config.verify_depth} "
            f"drop_threshold {self.config.drop_threshold_cp} "
            f"shallow_depth {self.config.shallow_depth}"
        )

        legal_moves = list(board.legal_moves)
        if not legal_moves:
            return SearchResult(
                best_move=cshogi.MOVE_NONE,
                nodes=self._nodes,
                elapsed_ms=self._elapsed_ms(),
            )

        root_moves = self.policy.rank_moves(board, legal_moves, self.should_stop)[
            : self.config.root_width
        ]
        self._emit_string(f"guided root_candidates {len(root_moves)}")
        if not root_moves:
            return SearchResult(
                best_move=legal_moves[0],
                nodes=self._nodes,
                elapsed_ms=self._elapsed_ms(),
            )

        lines: list[GuidedLine] = []
        best_line = GuidedLine(root_moves[0].move, -INF, [root_moves[0].move])
        root_turn = board.turn

        for scored_move in root_moves:
            if self.should_stop():
                break

            board.push(scored_move.move)
            line = self._trace_line(
                board,
                root_turn,
                limits.max_depth - 1,
                scored_move.score,
                [scored_move.move],
            )
            board.pop()

            if line.pruned:
                pv_text = " ".join(cshogi.move_to_usi(move) for move in line.pv)
                self._emit_string(f"guided prune score {line.score} pv {pv_text}")

            lines.append(
                GuidedLine(
                    root_move=scored_move.move,
                    score=line.score,
                    pv=line.pv,
                    pruned=line.pruned,
                )
            )

            if line.score > best_line.score:
                best_line = line

            if info_callback is not None:
                info_callback(
                    SearchInfo(
                        depth=len(best_line.pv),
                        score=best_line.score,
                        nodes=self._total_nodes(),
                        elapsed_ms=self._elapsed_ms(),
                        pv=best_line.pv,
                    )
                )

        result = self._verify_lines(board, lines or [best_line], limits)
        if info_callback is not None:
            info_callback(
                SearchInfo(
                    depth=result.depth,
                    score=result.score,
                    nodes=result.nodes,
                    elapsed_ms=result.elapsed_ms,
                    pv=result.pv,
                )
            )
        return result

    def should_stop(self) -> bool:
        with self._lock:
            if self._stop_requested:
                return True

        if time.time() >= self._deadline:
            with self._lock:
                self._stop_requested = True
            return True

        return False

    def _trace_line(
        self,
        board: cshogi.Board,
        root_turn: int,
        depth_remaining: int,
        previous_score: int,
        pv: list[int],
    ) -> GuidedLine:
        self._nodes += 1

        current_score = self._evaluate_for_root(board, root_turn)
        if previous_score - current_score >= self.config.drop_threshold_cp:
            return GuidedLine(pv[0], current_score, pv, pruned=True)

        if depth_remaining <= 0 or board.is_game_over() or self.should_stop():
            return GuidedLine(pv[0], current_score, pv)

        moves = list(board.legal_moves)
        if not moves:
            return GuidedLine(pv[0], -INF, pv)

        ranked = self.policy.rank_moves(board, moves, self.should_stop)[
            : self.config.branch_width
        ]
        if not ranked:
            return GuidedLine(pv[0], current_score, pv)

        best_line: GuidedLine | None = None

        for scored_move in ranked:
            if self.should_stop():
                break

            board.push(scored_move.move)
            child = self._trace_line(
                board,
                root_turn,
                depth_remaining - 1,
                current_score,
                [*pv, scored_move.move],
            )
            board.pop()

            if best_line is None:
                best_line = child
            elif board.turn == root_turn and child.score > best_line.score:
                best_line = child
            elif board.turn != root_turn and child.score < best_line.score:
                best_line = child

        return best_line or GuidedLine(pv[0], current_score, pv)

    def _verify_lines(
        self,
        board: cshogi.Board,
        lines: list[GuidedLine],
        limits: SearchLimits,
    ) -> SearchResult:
        moves: list[int] = []
        for line in sorted(lines, key=lambda item: item.score, reverse=True):
            if line.root_move not in moves:
                moves.append(line.root_move)

        for move in self._tactical_root_moves(board):
            if move not in moves:
                moves.append(move)

        legal_moves = set(board.legal_moves)
        moves = [move for move in moves if move in legal_moves]
        self._emit_string(f"guided verify candidates {len(moves)}")
        if not moves:
            return SearchResult(
                best_move=cshogi.MOVE_NONE,
                nodes=self._nodes,
                elapsed_ms=self._elapsed_ms(),
            )

        line_scores = {line.root_move: line.score for line in lines}
        best_move = moves[0]
        best_score = line_scores.get(best_move, 0)
        best_pv = [best_move]
        verify_nodes = 0

        verify_depth = min(self.config.verify_depth, max(1, limits.max_depth))

        for index, move in enumerate(moves):
            if self.should_stop():
                break

            remaining_time = self._deadline - time.time()
            if remaining_time <= 0:
                break

            remaining_moves = max(1, len(moves) - index)
            move_time_limit = max(0.005, remaining_time / remaining_moves)

            board.push(move)
            result = self.verifier.search(
                board,
                SearchLimits(
                    time_limit=move_time_limit,
                    max_depth=verify_depth,
                ),
            )
            board.pop()

            verify_nodes += result.nodes
            score = -result.score
            if score > best_score:
                best_score = score
                best_move = move
                best_pv = [move, *result.pv]

        return SearchResult(
            best_move=best_move,
            score=best_score,
            depth=verify_depth,
            nodes=self._total_nodes() + verify_nodes,
            elapsed_ms=self._elapsed_ms(),
            pv=best_pv,
        )

    def _tactical_root_moves(self, board: cshogi.Board) -> list[int]:
        moves: list[int] = []

        for move in board.legal_moves:
            if self._is_tactical_move(board, move):
                moves.append(move)

        return moves

    def _is_tactical_move(self, board: cshogi.Board, move: int) -> bool:
        if cshogi.move_is_promotion(move):
            return True

        if cshogi.move_is_drop(move):
            return self._gives_check(board, move)

        return board.piece(cshogi.move_to(move)) != cshogi.NONE or self._gives_check(
            board,
            move,
        )

    def _gives_check(self, board: cshogi.Board, move: int) -> bool:
        board.push(move)
        try:
            return board.is_check()
        finally:
            board.pop()

    def _configure_policy_budget(self, limits: SearchLimits) -> None:
        if not isinstance(self.policy, ShallowSearchMovePolicy):
            return

        shallow_depth = min(self.config.shallow_depth, max(0, limits.max_depth - 1))
        time_limit = min(
            self.config.shallow_time_limit,
            max(0.005, limits.time_limit * self.config.shallow_time_ratio),
        )
        self.policy.configure_search_budget(shallow_depth, time_limit)

    def _evaluate_for_root(self, board: cshogi.Board, root_turn: int) -> int:
        score = evaluate(board)
        return score if root_turn == cshogi.BLACK else -score

    def _elapsed_ms(self) -> int:
        return max(1, int((time.time() - self._start_time) * 1000))

    def _total_nodes(self) -> int:
        return self._nodes + self.policy.nodes

    def _emit_string(self, message: str) -> None:
        if self.string_callback is not None:
            self.string_callback(message)
