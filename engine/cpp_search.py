import os
import re
import shutil
import subprocess
import threading
import time
from collections.abc import Callable
from pathlib import Path

import cshogi

from engine.search import SearchInfo, Searcher


ROOT_DIR = Path(__file__).resolve().parents[1]
BESTMOVE_RE = re.compile(r"^bestmove (?P<bestmove>\S+)$")
INFO_RE = re.compile(
    r"^info depth (?P<depth>\d+) score cp (?P<score>-?\d+) "
    r"nodes (?P<nodes>\d+) time (?P<time>\d+) pv (?P<pv>.*)$"
)

InfoCallback = Callable[[SearchInfo], None]
StringCallback = Callable[[str], None]


def _windows_path_to_wsl(path: Path) -> str:
    resolved = path.resolve()
    drive = resolved.drive.rstrip(":").lower()
    rest = resolved.as_posix().split(":", 1)[1]
    return f"/mnt/{drive}{rest}"


def default_cpp_search_command() -> list[str]:
    if os.name != "nt":
        return [str(ROOT_DIR / "cpp" / "cpp_search")]

    cpp_exe = ROOT_DIR / "cpp" / "cpp_search.exe"
    if cpp_exe.exists():
        return [str(cpp_exe)]

    if shutil.which("wsl.exe") is not None:
        root = _windows_path_to_wsl(ROOT_DIR)
        return ["wsl.exe", "bash", "-lc", f"cd '{root}/cpp' && ./cpp_search"]

    return [str(ROOT_DIR / "cpp" / "cpp_search")]


def _parse_info(line: str) -> SearchInfo | None:
    match = INFO_RE.match(line)
    if match is None:
        return None

    return SearchInfo(
        depth=int(match.group("depth")),
        score=int(match.group("score")),
        nodes=int(match.group("nodes")),
        elapsed_ms=max(1, int(match.group("time"))),
        pv=[],
    )


def _parse_pv(board: cshogi.Board, pv_text: str) -> list[int]:
    pv: list[int] = []
    pv_board = board.copy()
    for token in pv_text.split():
        try:
            move = pv_board.move_from_usi(token)
        except ValueError:
            break
        if move not in set(pv_board.legal_moves):
            break
        pv.append(move)
        pv_board.push(move)
    return pv


class CppSearcher:
    def __init__(
        self,
        command: list[str] | None = None,
        fallback: Searcher | None = None,
        string_callback: StringCallback | None = None,
    ):
        self.command = command or default_cpp_search_command()
        self.fallback = fallback or Searcher()
        self.string_callback = string_callback
        self._lock = threading.Lock()
        self._search_lock = threading.Lock()
        self._process: subprocess.Popen[str] | None = None
        self._stop_requested = False

    def request_stop(self) -> None:
        with self._lock:
            self._stop_requested = True
            process = self._process

        self.fallback.request_stop()
        if process is not None and process.poll() is None:
            process.terminate()

    def close(self) -> None:
        with self._lock:
            process = self._process
            self._process = None

        if process is None:
            return

        if process.poll() is None:
            try:
                if process.stdin is not None and not process.stdin.closed:
                    process.stdin.write("quit\n")
                    process.stdin.flush()
                process.wait(timeout=1.0)
            except (BrokenPipeError, OSError, subprocess.TimeoutExpired):
                process.terminate()
                try:
                    process.wait(timeout=1.0)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait(timeout=1.0)

        for stream in (process.stdin, process.stdout, process.stderr):
            if stream is not None and not stream.closed:
                try:
                    stream.close()
                except OSError:
                    pass

    def search_best_move(
        self,
        board: cshogi.Board,
        time_limit: float = 1.0,
        info_callback: InfoCallback | None = None,
        max_depth: int = 1,
    ) -> int:
        try:
            return self._search_cpp(board, max_depth, time_limit, info_callback)
        except Exception as exc:
            self._emit_string(f"cpp search failed: {exc}; falling back to python")
            return self.fallback.search_best_move(
                board,
                time_limit,
                info_callback,
                max_depth,
            )

    def _search_cpp(
        self,
        board: cshogi.Board,
        max_depth: int,
        time_limit: float,
        info_callback: InfoCallback | None,
    ) -> int:
        with self._search_lock:
            return self._search_cpp_locked(board, max_depth, time_limit, info_callback)

    def _search_cpp_locked(
        self,
        board: cshogi.Board,
        max_depth: int,
        time_limit: float,
        info_callback: InfoCallback | None,
    ) -> int:
        with self._lock:
            if self._stop_requested:
                return cshogi.MOVE_NONE
            process = self._ensure_process_locked()
            process = self._process

        assert process is not None
        assert process.stdin is not None
        assert process.stdout is not None

        started = time.perf_counter()
        try:
            movetime_ms = max(1, int(time_limit * 900))
            process.stdin.write(f"position sfen {board.sfen()}\n")
            process.stdin.write(f"go depth {max(1, max_depth)} movetime {movetime_ms}\n")
            process.stdin.flush()

            bestmove = "resign"
            seen_bestmove = False
            deadline = time.perf_counter() + max(5.0, time_limit + 5.0)
            while time.perf_counter() < deadline:
                raw_line = process.stdout.readline()
                if raw_line == "":
                    break

                line = raw_line.strip()
                info = _parse_info(line)
                if info is not None and info_callback is not None:
                    elapsed_ms = max(1, int((time.perf_counter() - started) * 1000))
                    pv = _parse_pv(board, INFO_RE.match(line).group("pv"))
                    info_callback(
                        SearchInfo(
                            depth=info.depth,
                            score=info.score,
                            nodes=info.nodes,
                            elapsed_ms=elapsed_ms,
                            pv=pv,
                        )
                    )
                    continue

                match = BESTMOVE_RE.match(line)
                if match is not None:
                    bestmove = match.group("bestmove")
                    seen_bestmove = True
                    break

            if process.poll() is not None:
                raise RuntimeError(f"process exited with {process.returncode}")

            if not seen_bestmove:
                raise RuntimeError("cpp returned no bestmove")

            if bestmove == "resign" and time.perf_counter() >= deadline:
                self._kill_process(process)
                raise TimeoutError("cpp search timed out")

            if bestmove == "resign":
                return cshogi.MOVE_NONE

            move = board.move_from_usi(bestmove)
            if move not in set(board.legal_moves):
                raise RuntimeError(f"cpp returned illegal move {bestmove}")
            return move
        finally:
            if process.poll() is not None:
                self._close_process(process)
            with self._lock:
                self._stop_requested = False

    def _ensure_process_locked(self) -> subprocess.Popen[str]:
        if self._process is not None and self._process.poll() is None:
            return self._process

        self._process = subprocess.Popen(
            self.command,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
            bufsize=1,
        )
        return self._process

    def _kill_process(self, process: subprocess.Popen[str]) -> None:
        if process.poll() is None:
            process.terminate()
            try:
                process.wait(timeout=1.0)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=1.0)
        with self._lock:
            if self._process is process:
                self._process = None
        self._close_process(process)

    def _close_process(self, process: subprocess.Popen[str]) -> None:
        with self._lock:
            if self._process is process:
                self._process = None
        for stream in (process.stdin, process.stdout, process.stderr):
            if stream is not None and not stream.closed:
                try:
                    stream.close()
                except OSError:
                    pass

    def _emit_string(self, message: str) -> None:
        if self.string_callback is not None:
            self.string_callback(message)
