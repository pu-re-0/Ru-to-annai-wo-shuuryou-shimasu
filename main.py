import os
import sys
import threading
from dataclasses import dataclass

import cshogi

from engine.cpp_search import CppSearcher, default_cpp_search_command
from engine.guided import (
    GuidedSearchConfig,
    GuidedSearcher,
    ModelMovePolicy,
    MovePolicy,
    ShallowSearchMovePolicy,
)
from engine.model import ModelLoadError, load_linear_predictor
from engine.search import SearchInfo, Searcher


ENGINE_NAME = "Ru-to-annai-wo-shuuryou-shimasu"
ENGINE_AUTHOR = "pure"
VALID_SEARCH_BACKENDS = {"python", "cpp"}
DEFAULT_SEARCH_BACKEND = os.environ.get("RUTO_SEARCH_BACKEND", "python").lower()
if DEFAULT_SEARCH_BACKEND not in VALID_SEARCH_BACKENDS:
    DEFAULT_SEARCH_BACKEND = "python"
DEFAULT_CPP_SEARCH_PATH = os.environ.get("RUTO_CPP_SEARCH_PATH", "")
DEFAULT_GO_DEPTH = 16
DEFAULT_TIME_LIMIT = 1.0
DEPTH_ONLY_TIME_LIMIT = 300.0
INFINITE_TIME_LIMIT = 24 * 60 * 60.0
MAX_TIME_CONTROL_LIMIT = 10.0
MIN_TIME_LIMIT = 0.1
TIME_SAFETY_MARGIN_MS = 50
TIME_DIVISOR = 30


@dataclass(frozen=True)
class GoLimits:
    time_limit: float
    max_depth: int
    depth_specified: bool = False


def _int_after(tokens: list[str], key: str) -> tuple[bool, int | None]:
    """USIコマンドの key の有無と、直後にある整数を読む。"""
    try:
        i = tokens.index(key)
    except ValueError:
        return False, None

    try:
        return True, int(tokens[i + 1])
    except (ValueError, IndexError):
        return True, None


def _parse_go_numbers(tokens: list[str], keys: list[str]) -> dict[str, int | None] | None:
    values: dict[str, int | None] = {}

    for key in keys:
        exists, value = _int_after(tokens, key)
        if exists and value is None:
            return None
        values[key] = value

    return values


def _seconds_from_ms(milliseconds: int) -> float:
    usable_ms = max(0, milliseconds - TIME_SAFETY_MARGIN_MS)
    return max(MIN_TIME_LIMIT, usable_ms / 1000.0)


def _time_control_limit(
    remaining_ms: int | None,
    increment_ms: int | None,
    byoyomi_ms: int | None,
) -> float:
    increment_ms = max(0, increment_ms or 0)
    byoyomi_ms = max(0, byoyomi_ms or 0)

    if remaining_ms is None:
        if byoyomi_ms > 0:
            return _seconds_from_ms(int(byoyomi_ms * 0.9))
        return DEFAULT_TIME_LIMIT

    remaining_ms = max(0, remaining_ms)
    base_ms = remaining_ms // TIME_DIVISOR
    extra_ms = int(increment_ms * 0.9 + byoyomi_ms * 0.9)
    planned_ms = base_ms + extra_ms
    cap_ms = max(1000, remaining_ms // 5 + extra_ms)

    return _seconds_from_ms(min(planned_ms, cap_ms, int(MAX_TIME_CONTROL_LIMIT * 1000)))


def parse_go_limits(command: str, board: cshogi.Board) -> GoLimits | None:
    """
    USIのgoコマンドから思考条件を決める。
    最初は安全重視で短めにする。
    """
    tokens = command.split()
    max_depth = DEFAULT_GO_DEPTH
    values = _parse_go_numbers(
        tokens,
        ["depth", "movetime", "byoyomi", "btime", "wtime", "binc", "winc"],
    )
    if values is None:
        return None

    depth = values["depth"]
    depth_specified = depth is not None
    if depth is not None:
        max_depth = max(1, depth)

    movetime_ms = values["movetime"]
    if movetime_ms is not None:
        if movetime_ms < 0:
            return None
        return GoLimits(_seconds_from_ms(movetime_ms), max_depth, depth_specified)

    if "infinite" in tokens:
        return GoLimits(INFINITE_TIME_LIMIT, max_depth, depth_specified)

    has_time_control = any(
        values[key] is not None
        for key in ["byoyomi", "btime", "wtime", "binc", "winc"]
    )
    if depth is not None and not has_time_control:
        return GoLimits(DEPTH_ONLY_TIME_LIMIT, max_depth, depth_specified)

    if board.turn == cshogi.BLACK:
        remaining_ms = values["btime"]
        increment_ms = values["binc"]
    else:
        remaining_ms = values["wtime"]
        increment_ms = values["winc"]

    if remaining_ms is not None and remaining_ms < 0:
        return None
    if increment_ms is not None and increment_ms < 0:
        return None
    if values["byoyomi"] is not None and values["byoyomi"] < 0:
        return None

    time_limit = _time_control_limit(remaining_ms, increment_ms, values["byoyomi"])
    return GoLimits(time_limit, max_depth, depth_specified)


def print_search_info(info: SearchInfo) -> None:
    pv_text = " ".join(cshogi.move_to_usi(move) for move in info.pv)
    nps = int(info.nodes * 1000 / max(1, info.elapsed_ms))
    print(
        "info "
        f"depth {info.depth} "
        f"score cp {info.score} "
        f"nodes {info.nodes} "
        f"time {info.elapsed_ms} "
        f"nps {nps} "
        f"pv {pv_text}",
        flush=True,
    )


def _option_value(tokens: list[str]) -> tuple[str | None, str | None]:
    if "name" not in tokens:
        return None, None

    name_index = tokens.index("name") + 1
    if name_index >= len(tokens):
        return None, None

    if "value" in tokens:
        value_marker = tokens.index("value")
        name = " ".join(tokens[name_index:value_marker])
        value_index = value_marker + 1
        value = " ".join(tokens[value_index:]) if value_index < len(tokens) else None
        return name, value

    return " ".join(tokens[name_index:]), None


def _parse_spin_value(value: str | None, minimum: int, maximum: int) -> int | None:
    if value is None:
        return None

    try:
        parsed = int(value)
    except ValueError:
        return None

    return max(minimum, min(maximum, parsed))


def main():
    board = cshogi.Board()
    search_mode = "normal"
    search_backend = DEFAULT_SEARCH_BACKEND
    cpp_search_path = DEFAULT_CPP_SEARCH_PATH
    guided_policy_name = "shallow"
    model_path = ""
    cached_model_path: str | None = None
    cached_predictor = None
    cached_cpp_searcher: CppSearcher | None = None
    cached_cpp_command: tuple[str, ...] | None = None
    guided_config = GuidedSearchConfig()
    active_searcher: Searcher | GuidedSearcher | CppSearcher | None = None
    search_thread: threading.Thread | None = None
    state_lock = threading.Lock()
    print_lock = threading.Lock()

    def emit_search_info(info: SearchInfo) -> None:
        with print_lock:
            print_search_info(info)

    def emit_info_string(message: str) -> None:
        with print_lock:
            print(f"info string {message}", flush=True)

    def emit_best_move(best_move: int) -> None:
        with print_lock:
            if best_move == cshogi.MOVE_NONE:
                print("bestmove resign", flush=True)
            else:
                print(f"bestmove {cshogi.move_to_usi(best_move)}", flush=True)

    def make_shallow_policy() -> ShallowSearchMovePolicy:
        return ShallowSearchMovePolicy(
            shallow_depth=guided_config.shallow_depth,
            preselect_width=guided_config.shallow_preselect_width,
            time_limit=guided_config.shallow_time_limit,
        )

    def make_guided_policy() -> MovePolicy:
        nonlocal cached_model_path, cached_predictor

        fallback = make_shallow_policy()
        if guided_policy_name != "model":
            return fallback

        if not model_path:
            emit_info_string("guided model path empty; using shallow policy")
            return fallback

        if cached_model_path != model_path or cached_predictor is None:
            try:
                cached_predictor = load_linear_predictor(model_path)
                cached_model_path = model_path
                emit_info_string(f"guided model loaded {model_path}")
            except ModelLoadError as exc:
                cached_predictor = None
                cached_model_path = None
                emit_info_string(f"guided model load failed: {exc}; using shallow policy")
                return fallback

        return ModelMovePolicy(cached_predictor, fallback)

    def close_cached_cpp_searcher() -> None:
        nonlocal cached_cpp_searcher, cached_cpp_command

        if cached_cpp_searcher is not None:
            cached_cpp_searcher.close()
        cached_cpp_searcher = None
        cached_cpp_command = None

    def make_cpp_searcher() -> CppSearcher:
        nonlocal cached_cpp_searcher, cached_cpp_command

        command = tuple([cpp_search_path] if cpp_search_path else default_cpp_search_command())
        if cached_cpp_searcher is None or cached_cpp_command != command:
            close_cached_cpp_searcher()
            cached_cpp_searcher = CppSearcher(
                command=list(command),
                string_callback=emit_info_string,
            )
            cached_cpp_command = command
        return cached_cpp_searcher

    def clear_active_search(searcher: Searcher | GuidedSearcher | CppSearcher) -> None:
        nonlocal active_searcher, search_thread

        with state_lock:
            if active_searcher is searcher:
                active_searcher = None
                search_thread = None

    def request_stop(wait: bool = False) -> None:
        with state_lock:
            searcher = active_searcher
            thread = search_thread

        if searcher is not None:
            searcher.request_stop()

        if wait and thread is not None and thread.is_alive():
            thread.join()

    def run_search(
        searcher: Searcher | GuidedSearcher | CppSearcher,
        search_board: cshogi.Board,
        limits: GoLimits,
    ) -> None:
        try:
            best_move = searcher.search_best_move(
                search_board,
                limits.time_limit,
                emit_search_info,
                limits.max_depth,
            )
            emit_best_move(best_move)
        finally:
            clear_active_search(searcher)

    while True:
        line = sys.stdin.readline()
        if not line:
            request_stop(wait=True)
            break

        command = line.strip()

        if command == "usi":
            print(f"id name {ENGINE_NAME}", flush=True)
            print(f"id author {ENGINE_AUTHOR}", flush=True)
            print("option name SearchMode type combo default normal var normal var guided", flush=True)
            print(f"option name SearchBackend type combo default {DEFAULT_SEARCH_BACKEND} var python var cpp", flush=True)
            print(f"option name CppSearchPath type string default {DEFAULT_CPP_SEARCH_PATH}", flush=True)
            print("option name GuidedPolicy type combo default shallow var shallow var model", flush=True)
            print("option name ModelPath type string default", flush=True)
            print("option name GuidedRootWidth type spin default 5 min 1 max 20", flush=True)
            print("option name GuidedBranchWidth type spin default 2 min 1 max 10", flush=True)
            print("option name GuidedVerifyDepth type spin default 2 min 1 max 8", flush=True)
            print("option name GuidedDropThreshold type spin default 300 min 0 max 3000", flush=True)
            print("option name GuidedShallowDepth type spin default 1 min 0 max 6", flush=True)
            print("option name GuidedShallowPreselectWidth type spin default 8 min 1 max 40", flush=True)
            print("usiok", flush=True)

        elif command == "isready":
            print("readyok", flush=True)

        elif command == "usinewgame":
            board.reset()

        elif command == "position" or command.startswith("position "):
            # cshogiは "startpos moves ..." や "sfen ..." を解釈できる。
            # 不正なpositionでエンジンプロセスを落とさないよう、成功時だけ反映する。
            position_command = command[len("position") :].strip()
            try:
                next_board = cshogi.Board()
                next_board.set_position(position_command)
                board = next_board
            except (RuntimeError, ValueError):
                emit_info_string("invalid position")

        elif command.startswith("setoption"):
            tokens = command.split()
            name, value = _option_value(tokens)

            if name == "SearchMode" and value in {"normal", "guided"}:
                search_mode = value
            elif name == "SearchBackend" and value in VALID_SEARCH_BACKENDS:
                if search_backend != value:
                    close_cached_cpp_searcher()
                search_backend = value
            elif name == "CppSearchPath":
                if cpp_search_path != (value or ""):
                    close_cached_cpp_searcher()
                cpp_search_path = value or ""
            elif name == "GuidedPolicy" and value in {"shallow", "model"}:
                guided_policy_name = value
            elif name == "ModelPath":
                model_path = value or ""
                cached_model_path = None
                cached_predictor = None
            elif name == "GuidedRootWidth":
                parsed = _parse_spin_value(value, 1, 20)
                if parsed is not None:
                    guided_config = GuidedSearchConfig(
                        root_width=parsed,
                        branch_width=guided_config.branch_width,
                        verify_depth=guided_config.verify_depth,
                        drop_threshold_cp=guided_config.drop_threshold_cp,
                        shallow_depth=guided_config.shallow_depth,
                        shallow_preselect_width=guided_config.shallow_preselect_width,
                        shallow_time_limit=guided_config.shallow_time_limit,
                        shallow_time_ratio=guided_config.shallow_time_ratio,
                    )
            elif name == "GuidedBranchWidth":
                parsed = _parse_spin_value(value, 1, 10)
                if parsed is not None:
                    guided_config = GuidedSearchConfig(
                        root_width=guided_config.root_width,
                        branch_width=parsed,
                        verify_depth=guided_config.verify_depth,
                        drop_threshold_cp=guided_config.drop_threshold_cp,
                        shallow_depth=guided_config.shallow_depth,
                        shallow_preselect_width=guided_config.shallow_preselect_width,
                        shallow_time_limit=guided_config.shallow_time_limit,
                        shallow_time_ratio=guided_config.shallow_time_ratio,
                    )
            elif name == "GuidedVerifyDepth":
                parsed = _parse_spin_value(value, 1, 8)
                if parsed is not None:
                    guided_config = GuidedSearchConfig(
                        root_width=guided_config.root_width,
                        branch_width=guided_config.branch_width,
                        verify_depth=parsed,
                        drop_threshold_cp=guided_config.drop_threshold_cp,
                        shallow_depth=guided_config.shallow_depth,
                        shallow_preselect_width=guided_config.shallow_preselect_width,
                        shallow_time_limit=guided_config.shallow_time_limit,
                        shallow_time_ratio=guided_config.shallow_time_ratio,
                    )
            elif name == "GuidedDropThreshold":
                parsed = _parse_spin_value(value, 0, 3000)
                if parsed is not None:
                    guided_config = GuidedSearchConfig(
                        root_width=guided_config.root_width,
                        branch_width=guided_config.branch_width,
                        verify_depth=guided_config.verify_depth,
                        drop_threshold_cp=parsed,
                        shallow_depth=guided_config.shallow_depth,
                        shallow_preselect_width=guided_config.shallow_preselect_width,
                        shallow_time_limit=guided_config.shallow_time_limit,
                        shallow_time_ratio=guided_config.shallow_time_ratio,
                    )
            elif name == "GuidedShallowDepth":
                parsed = _parse_spin_value(value, 0, 6)
                if parsed is not None:
                    guided_config = GuidedSearchConfig(
                        root_width=guided_config.root_width,
                        branch_width=guided_config.branch_width,
                        verify_depth=guided_config.verify_depth,
                        drop_threshold_cp=guided_config.drop_threshold_cp,
                        shallow_depth=parsed,
                        shallow_preselect_width=guided_config.shallow_preselect_width,
                        shallow_time_limit=guided_config.shallow_time_limit,
                        shallow_time_ratio=guided_config.shallow_time_ratio,
                    )
            elif name == "GuidedShallowPreselectWidth":
                parsed = _parse_spin_value(value, 1, 40)
                if parsed is not None:
                    guided_config = GuidedSearchConfig(
                        root_width=guided_config.root_width,
                        branch_width=guided_config.branch_width,
                        verify_depth=guided_config.verify_depth,
                        drop_threshold_cp=guided_config.drop_threshold_cp,
                        shallow_depth=guided_config.shallow_depth,
                        shallow_preselect_width=parsed,
                        shallow_time_limit=guided_config.shallow_time_limit,
                        shallow_time_ratio=guided_config.shallow_time_ratio,
                    )

        elif command.startswith("go"):
            limits = parse_go_limits(command, board)
            if limits is None:
                print("bestmove resign", flush=True)
                continue

            request_stop(wait=True)
            use_guided = search_mode == "guided" or "guided" in command.split()
            if use_guided:
                searcher = GuidedSearcher(
                    guided_config,
                    policy=make_guided_policy(),
                    string_callback=emit_info_string,
                )
            elif search_backend == "cpp":
                searcher = make_cpp_searcher()
            else:
                searcher = Searcher()
            thread = threading.Thread(
                target=run_search,
                args=(searcher, board.copy(), limits),
                daemon=True,
            )
            with state_lock:
                active_searcher = searcher
                search_thread = thread
            thread.start()

        elif command == "stop":
            request_stop()

        elif command == "quit":
            request_stop(wait=True)
            close_cached_cpp_searcher()
            break


if __name__ == "__main__":
    main()
