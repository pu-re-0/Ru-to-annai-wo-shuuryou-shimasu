import argparse
import random
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path


ROOT_DIR = Path(__file__).resolve().parents[1]
if str(ROOT_DIR) not in sys.path:
    sys.path.insert(0, str(ROOT_DIR))

import cshogi

from engine.evaluate import evaluate


EVAL_RE = re.compile(r"^info string eval (?P<eval>-?\d+)$")


@dataclass(frozen=True)
class EvalCheckResult:
    position: str
    python_eval: int
    cpp_eval: int

    @property
    def ok(self) -> bool:
        return self.python_eval == self.cpp_eval


class CppEvalProcess:
    def __init__(self, command: list[str]):
        self.process = subprocess.Popen(
            command,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            bufsize=1,
        )
        if self.process.stdin is None or self.process.stdout is None:
            raise RuntimeError("failed to open cpp_search pipes")

    def close(self) -> None:
        if self.process.poll() is None:
            try:
                self.process.stdin.write("quit\n")
                self.process.stdin.flush()
                self.process.wait(timeout=2.0)
            except (BrokenPipeError, OSError, subprocess.TimeoutExpired):
                self.process.kill()
                self.process.wait(timeout=2.0)

    def eval(self, position_command: str) -> int:
        assert self.process.stdin is not None
        assert self.process.stdout is not None

        self.process.stdin.write(f"position {position_command}\n")
        self.process.stdin.write("debug eval\n")
        self.process.stdin.flush()

        while True:
            line = self.process.stdout.readline()
            if line == "":
                stderr = ""
                if self.process.stderr is not None:
                    stderr = self.process.stderr.read()
                raise RuntimeError(f"cpp_search exited unexpectedly:\n{stderr}")
            match = EVAL_RE.match(line.strip())
            if match is not None:
                return int(match.group("eval"))


def cpp_command(value: str | None) -> list[str]:
    if value:
        return value.split()
    return [str(ROOT_DIR / "cpp" / "cpp_search")]


def check_board(process: CppEvalProcess, board: cshogi.Board) -> EvalCheckResult:
    position = "sfen " + board.sfen()
    return EvalCheckResult(
        position=position,
        python_eval=evaluate(board),
        cpp_eval=process.eval(position),
    )


def print_result(result: EvalCheckResult) -> None:
    status = "OK" if result.ok else "NG"
    print(
        f"{status} python={result.python_eval} cpp={result.cpp_eval} "
        f"position='{result.position}'"
    )


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Compare Python material evaluation with C++ debug eval."
    )
    parser.add_argument(
        "--position",
        action="append",
        default=[],
        help="Position command without leading 'position'. Can be repeated.",
    )
    parser.add_argument("--random-games", type=int, default=20)
    parser.add_argument("--plies", type=int, default=80)
    parser.add_argument("--seed", type=int, default=20260701)
    parser.add_argument("--command", default=None, help="cpp_search command override.")
    args = parser.parse_args()

    if args.random_games < 0:
        parser.error("--random-games must be >= 0")
    if args.plies < 0:
        parser.error("--plies must be >= 0")

    rng = random.Random(args.seed)
    checked = 0
    failures = 0
    process = CppEvalProcess(cpp_command(args.command))
    try:
        for position in args.position:
            board = cshogi.Board()
            board.set_position(position)
            result = check_board(process, board)
            print_result(result)
            checked += 1
            failures += 0 if result.ok else 1

        for _ in range(args.random_games):
            board = cshogi.Board()
            for _ in range(args.plies + 1):
                result = check_board(process, board)
                checked += 1
                if not result.ok:
                    print_result(result)
                    failures += 1
                    break

                legal_moves = list(board.legal_moves)
                if not legal_moves:
                    break
                board.push(rng.choice(legal_moves))
    finally:
        process.close()

    print(f"checked={checked} failures={failures}")
    return 0 if failures == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
