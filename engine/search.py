import time
from collections.abc import Callable
from dataclasses import dataclass, field
from threading import Lock

import cshogi

from engine.evaluate import PIECE_SCORES, PIECE_VALUES, evaluate


INF = 10**9
MATE_SCORE = 10**8
DEFAULT_MAX_DEPTH = 8
TIME_CHECK_INTERVAL = 2048
PROMOTED_PIECE_OFFSET = 8
UNPROMOTED_PIECE_TYPES = {
    cshogi.PROM_PAWN: cshogi.PAWN,
    cshogi.PROM_LANCE: cshogi.LANCE,
    cshogi.PROM_KNIGHT: cshogi.KNIGHT,
    cshogi.PROM_SILVER: cshogi.SILVER,
    cshogi.PROM_BISHOP: cshogi.BISHOP,
    cshogi.PROM_ROOK: cshogi.ROOK,
}


@dataclass(frozen=True)
class SearchLimits:
    """探索を止める条件。将来ノード数や無限探索の指定もここに集約する。"""

    time_limit: float = 1.0
    max_depth: int = DEFAULT_MAX_DEPTH


@dataclass(frozen=True)
class SearchInfo:
    depth: int
    score: int
    nodes: int
    elapsed_ms: int
    pv: list[int] = field(default_factory=list)


@dataclass(frozen=True)
class SearchResult:
    best_move: int
    score: int = 0
    depth: int = 0
    nodes: int = 0
    elapsed_ms: int = 0
    pv: list[int] = field(default_factory=list)


@dataclass(frozen=True)
class RootCandidate:
    move: int
    score: int
    depth: int
    nodes: int
    elapsed_ms: int
    pv: list[int] = field(default_factory=list)


TT_EXACT = 0
TT_LOWER = 1
TT_UPPER = 2


@dataclass(frozen=True)
class TranspositionEntry:
    depth: int
    score: int
    bound: int
    best_move: int


class SearchContext:
    def __init__(self, limits: SearchLimits):
        self.limits = limits
        self.start_time = time.perf_counter()
        self.deadline = self.start_time + limits.time_limit
        self.nodes = 0
        self.stop = False

    def elapsed_ms(self) -> int:
        return max(1, int((time.perf_counter() - self.start_time) * 1000))

    def should_stop(self, force: bool = False) -> bool:
        if self.stop:
            return True

        if not force and self.nodes % TIME_CHECK_INTERVAL != 0:
            return False

        if time.perf_counter() >= self.deadline:
            self.stop = True
            return True

        return False


class MoveOrdering:
    TT_MOVE_SCORE = 1_000_000
    CAPTURE_MOVE_SCORE = 10_000
    PROMOTION_MOVE_SCORE = 1_000
    KILLER_MOVE_SCORE = 500

    def order(
        self,
        board: cshogi.Board,
        moves: list[int],
        tt_move: int | None = None,
        killer_moves: tuple[int, ...] = (),
    ) -> list[int]:
        return sorted(
            moves,
            key=lambda move: self.score(board, move, tt_move, killer_moves),
            reverse=True,
        )

    def score(
        self,
        board: cshogi.Board,
        move: int,
        tt_move: int | None = None,
        killer_moves: tuple[int, ...] = (),
    ) -> int:
        score = 0

        if tt_move is not None and move == tt_move:
            score += self.TT_MOVE_SCORE

        if cshogi.move_is_promotion(move):
            score += self.PROMOTION_MOVE_SCORE

        captured = self.captured_piece(board, move)
        if captured != cshogi.NONE:
            captured_type = cshogi.piece_to_piece_type(captured)
            score += self.CAPTURE_MOVE_SCORE + captured_type
        elif move in killer_moves:
            score += self.KILLER_MOVE_SCORE

        return score

    def captured_piece(self, board: cshogi.Board, move: int) -> int:
        if cshogi.move_is_drop(move):
            return cshogi.NONE
        return board.piece(cshogi.move_to(move))

    def is_quiet(self, board: cshogi.Board, move: int) -> bool:
        return (
            not cshogi.move_is_promotion(move)
            and self.captured_piece(board, move) == cshogi.NONE
        )


InfoCallback = Callable[[SearchInfo], None]


class Searcher:
    def __init__(
        self,
        move_ordering: MoveOrdering | None = None,
    ):
        self.move_ordering = move_ordering or MoveOrdering()
        self.context: SearchContext | None = None
        self.transposition_table: dict[int, TranspositionEntry] = {}
        self.killer_moves: dict[int, list[int]] = {}
        self._lock = Lock()
        self._stop_requested = False

    @property
    def nodes(self) -> int:
        return self.context.nodes if self.context is not None else 0

    @property
    def stop(self) -> bool:
        return self.context.stop if self.context is not None else False

    def request_stop(self) -> None:
        with self._lock:
            self._stop_requested = True
            if self.context is not None:
                self.context.stop = True

    def search_best_move(
        self,
        board: cshogi.Board,
        time_limit: float = 1.0,
        info_callback: InfoCallback | None = None,
        max_depth: int = DEFAULT_MAX_DEPTH,
    ) -> int:
        """
        互換用API。USI側からは従来どおりbestmoveだけ取得できる。
        詳細な探索結果が必要になったら search() を使う。
        """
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
        context = SearchContext(limits)

        with self._lock:
            self.context = context
            if self._stop_requested:
                context.stop = True

        try:
            legal_moves = list(board.legal_moves)
            if not legal_moves:
                return SearchResult(
                    best_move=cshogi.MOVE_NONE,
                    nodes=context.nodes,
                    elapsed_ms=context.elapsed_ms(),
                )

            best = SearchResult(best_move=legal_moves[0], nodes=0, elapsed_ms=1)

            for depth in range(1, limits.max_depth + 1):
                if context.should_stop(force=True):
                    break

                result = self._search_root(board, depth, context)
                if context.stop or result is None:
                    break

                best = result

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

            return best
        finally:
            with self._lock:
                if self.context is context:
                    self.context = None
                self._stop_requested = False

    def search_root_candidates(
        self,
        board: cshogi.Board,
        limits: SearchLimits | None = None,
        candidate_count: int = 5,
        info_callback: InfoCallback | None = None,
    ) -> list[RootCandidate]:
        limits = limits or SearchLimits()
        context = SearchContext(limits)

        with self._lock:
            self.context = context
            if self._stop_requested:
                context.stop = True

        try:
            legal_moves = list(board.legal_moves)
            if not legal_moves:
                return []

            best_candidates: list[RootCandidate] = [
                RootCandidate(
                    move=move,
                    score=0,
                    depth=0,
                    nodes=0,
                    elapsed_ms=1,
                    pv=[move],
                )
                for move in legal_moves[:candidate_count]
            ]

            for depth in range(1, limits.max_depth + 1):
                if context.should_stop(force=True):
                    break

                candidates = self._search_root_candidates(
                    board,
                    depth,
                    context,
                    candidate_count,
                )
                if context.stop or not candidates:
                    break

                best_candidates = candidates
                best = candidates[0]

                if info_callback is not None:
                    info_callback(
                        SearchInfo(
                            depth=best.depth,
                            score=best.score,
                            nodes=best.nodes,
                            elapsed_ms=best.elapsed_ms,
                            pv=best.pv,
                        )
                    )

            return best_candidates
        finally:
            with self._lock:
                if self.context is context:
                    self.context = None
                self._stop_requested = False

    def _search_root(
        self,
        board: cshogi.Board,
        depth: int,
        context: SearchContext,
    ) -> SearchResult | None:
        best_score = -INF
        best_move = cshogi.MOVE_NONE

        moves = self._ordered_moves(board, list(board.legal_moves), ply=0)
        position_score = evaluate(board)
        best_delta = 0

        for move in moves:
            if context.should_stop(force=True):
                break

            delta = self._move_material_delta(board, move)
            board.push(move)
            score = -self._negamax(
                board,
                depth - 1,
                -INF,
                INF,
                context,
                position_score + delta,
                1,
            )
            board.pop()

            if context.stop:
                break

            if score > best_score:
                best_score = score
                best_move = move
                best_delta = delta

        if best_move == cshogi.MOVE_NONE:
            return None

        self._store_best_move(board, best_move)
        board.push(best_move)
        child_pv = self._principal_variation(
            board,
            depth - 1,
            context,
            position_score + best_delta,
            1,
        )
        board.pop()

        return SearchResult(
            best_move=best_move,
            score=best_score,
            depth=depth,
            nodes=context.nodes,
            elapsed_ms=context.elapsed_ms(),
            pv=[best_move, *child_pv],
        )

    def _search_root_candidates(
        self,
        board: cshogi.Board,
        depth: int,
        context: SearchContext,
        candidate_count: int,
    ) -> list[RootCandidate]:
        candidates: list[RootCandidate] = []
        moves = self._ordered_moves(board, list(board.legal_moves), ply=0)
        position_score = evaluate(board)

        for move in moves:
            if context.should_stop(force=True):
                break

            delta = self._move_material_delta(board, move)
            board.push(move)
            score = -self._negamax(
                board,
                depth - 1,
                -INF,
                INF,
                context,
                position_score + delta,
                1,
            )
            board.pop()

            if context.stop:
                break

            candidates.append(
                RootCandidate(
                    move=move,
                    score=score,
                    depth=depth,
                    nodes=context.nodes,
                    elapsed_ms=context.elapsed_ms(),
                    pv=[move],
                )
            )

        candidates = sorted(
            candidates,
            key=lambda candidate: candidate.score,
            reverse=True,
        )[:candidate_count]
        if candidates:
            self._store_best_move(board, candidates[0].move)
        return candidates

    def _negamax(
        self,
        board: cshogi.Board,
        depth: int,
        alpha: int,
        beta: int,
        context: SearchContext,
        position_score: int,
        ply: int,
    ) -> int:
        context.nodes += 1

        if context.should_stop():
            return 0

        if board.is_game_over():
            return -MATE_SCORE

        alpha_orig = alpha
        tt_entry = self._tt_entry(board)
        if tt_entry is not None and tt_entry.depth >= depth:
            if tt_entry.bound == TT_EXACT:
                return tt_entry.score
            if tt_entry.bound == TT_LOWER and tt_entry.score >= beta:
                return tt_entry.score
            if tt_entry.bound == TT_UPPER and tt_entry.score <= alpha:
                return tt_entry.score

        if depth == 0:
            return self._score_for_side_to_move(board, position_score)

        best = -INF
        best_move = cshogi.MOVE_NONE
        moves = self._ordered_moves(
            board,
            list(board.legal_moves),
            ply,
            use_guides=depth >= 2,
        )
        if not moves:
            return -MATE_SCORE

        for move in moves:
            delta = self._move_material_delta(board, move)
            board.push(move)
            score = -self._negamax(
                board,
                depth - 1,
                -beta,
                -alpha,
                context,
                position_score + delta,
                ply + 1,
            )
            board.pop()

            if context.stop:
                return 0

            if score > best:
                best = score
                best_move = move

            if score > alpha:
                alpha = score

            if alpha >= beta:
                if depth >= 2 and self.move_ordering.is_quiet(board, best_move):
                    self._store_killer_move(ply, best_move)
                break

        if best_move != cshogi.MOVE_NONE:
            if best >= beta:
                bound = TT_LOWER
            elif best <= alpha_orig:
                bound = TT_UPPER
            else:
                bound = TT_EXACT
            self._store_tt_entry(board, depth, best, bound, best_move)

        return best

    def _principal_variation(
        self,
        board: cshogi.Board,
        depth: int,
        context: SearchContext,
        position_score: int,
        ply: int = 0,
    ) -> list[int]:
        if depth <= 0 or context.stop or context.should_stop(force=True):
            return []

        if board.is_game_over():
            return []

        best_score = -INF
        best_move = cshogi.MOVE_NONE
        best_delta = 0
        moves = self._ordered_moves(
            board,
            list(board.legal_moves),
            ply,
            use_guides=depth >= 2,
        )
        if not moves:
            return []

        for move in moves:
            if context.should_stop(force=True):
                break

            delta = self._move_material_delta(board, move)
            board.push(move)
            score = -self._negamax(
                board,
                depth - 1,
                -INF,
                INF,
                context,
                position_score + delta,
                ply + 1,
            )
            board.pop()

            if context.stop:
                return []

            if score > best_score:
                best_score = score
                best_move = move
                best_delta = delta

        if best_move == cshogi.MOVE_NONE:
            return []

        board.push(best_move)
        child_pv = self._principal_variation(
            board,
            depth - 1,
            context,
            position_score + best_delta,
            ply + 1,
        )
        board.pop()

        return [best_move, *child_pv]

    def _ordered_moves(
        self,
        board: cshogi.Board,
        moves: list[int],
        ply: int,
        use_guides: bool = True,
    ) -> list[int]:
        tt_move = self._tt_best_move(board) if use_guides else None
        killer_moves = self._killer_moves_at(ply) if use_guides else ()
        return self.move_ordering.order(board, moves, tt_move, killer_moves)

    def _position_key(self, board: cshogi.Board) -> int:
        return board.zobrist_hash()

    def _tt_entry(self, board: cshogi.Board) -> TranspositionEntry | None:
        if not self.transposition_table:
            return None
        return self.transposition_table.get(self._position_key(board))

    def _tt_best_move(self, board: cshogi.Board) -> int | None:
        entry = self._tt_entry(board)
        return entry.best_move if entry is not None else None

    def _store_best_move(self, board: cshogi.Board, move: int) -> None:
        key = self._position_key(board)
        entry = self.transposition_table.get(key)
        if entry is None:
            self.transposition_table[key] = TranspositionEntry(0, 0, TT_UPPER, move)
        else:
            self.transposition_table[key] = TranspositionEntry(
                entry.depth,
                entry.score,
                entry.bound,
                move,
            )

    def _store_tt_entry(
        self,
        board: cshogi.Board,
        depth: int,
        score: int,
        bound: int,
        best_move: int,
    ) -> None:
        key = self._position_key(board)
        current = self.transposition_table.get(key)
        if current is not None and current.depth > depth:
            return
        self.transposition_table[key] = TranspositionEntry(
            depth,
            score,
            bound,
            best_move,
        )

    def _killer_moves_at(self, ply: int) -> tuple[int, ...]:
        return tuple(self.killer_moves.get(ply, ()))

    def _store_killer_move(self, ply: int, move: int) -> None:
        moves = self.killer_moves.setdefault(ply, [])
        if move in moves:
            return
        moves.insert(0, move)
        del moves[2:]

    def _move_material_delta(self, board: cshogi.Board, move: int) -> int:
        delta = 0
        side_sign = 1 if board.turn == cshogi.BLACK else -1

        if not cshogi.move_is_drop(move):
            captured = board.piece(cshogi.move_to(move))
            if captured != cshogi.NONE:
                captured_type = cshogi.piece_to_piece_type(captured)
                hand_piece_type = UNPROMOTED_PIECE_TYPES.get(
                    captured_type,
                    captured_type,
                )
                delta -= PIECE_SCORES[captured]
                delta += side_sign * PIECE_VALUES[hand_piece_type]

            if cshogi.move_is_promotion(move):
                moving_piece = board.piece(cshogi.move_from(move))
                promoted_piece = moving_piece + PROMOTED_PIECE_OFFSET
                delta += PIECE_SCORES[promoted_piece] - PIECE_SCORES[moving_piece]

        return delta

    def _score_for_side_to_move(self, board: cshogi.Board, position_score: int) -> int:
        return position_score if board.turn == cshogi.BLACK else -position_score
