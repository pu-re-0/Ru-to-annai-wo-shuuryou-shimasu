import argparse
import csv
import os
import re
import shutil
import subprocess
import sys
import time
from dataclasses import dataclass
from datetime import datetime
from pathlib import Path
from typing import TextIO


ROOT_DIR = Path(__file__).resolve().parents[1]
DEFAULT_HISTORY_PATH = ROOT_DIR / "logs" / "cpp_nodes_history.csv"
INFO_RE = re.compile(
    r"^info depth (?P<depth>\d+) score cp (?P<score>-?\d+) "
    r"nodes (?P<nodes>\d+) time (?P<time>\d+) pv (?P<pv>.*)$"
)
SEARCH_NODES_RE = re.compile(
    r"^info string search_nodes depth=(?P<depth>\d+) nodes=(?P<nodes>\d+) "
    r"qnodes=(?P<qnodes>\d+) total_nodes=(?P<total_nodes>\d+)$"
)
BESTMOVE_RE = re.compile(r"^bestmove (?P<bestmove>\S+)$")


@dataclass(frozen=True)
class PositionCase:
    name: str
    position: str


@dataclass(frozen=True)
class DepthNodeSample:
    depth: int
    cumulative_nodes: int
    depth_nodes: int


@dataclass(frozen=True)
class BenchmarkSample:
    case_name: str
    depth: int
    score: int
    nodes: int
    qnodes: int
    total_nodes: int
    reported_ms: int
    wall_ns: int
    bestmove: str
    pv: str
    depth_nodes: tuple[DepthNodeSample, ...]

    @property
    def nodes_per_ns(self) -> float:
        return self.nodes / max(1, self.wall_ns)

    @property
    def nodes_per_us(self) -> float:
        return self.nodes_per_ns * 1_000

    @property
    def nodes_per_sec(self) -> float:
        return self.nodes_per_ns * 1_000_000_000

    @property
    def million_nodes_per_sec(self) -> float:
        return self.nodes_per_sec / 1_000_000

    @property
    def total_nodes_per_ns(self) -> float:
        return self.total_nodes / max(1, self.wall_ns)

    @property
    def total_nodes_per_sec(self) -> float:
        return self.total_nodes_per_ns * 1_000_000_000

    @property
    def total_million_nodes_per_sec(self) -> float:
        return self.total_nodes_per_sec / 1_000_000

    @property
    def depth_nodes_text(self) -> str:
        return ";".join(
            f"{sample.depth}:{sample.depth_nodes}" for sample in self.depth_nodes
        )

    @property
    def cumulative_depth_nodes_text(self) -> str:
        return ";".join(
            f"{sample.depth}:{sample.cumulative_nodes}" for sample in self.depth_nodes
        )


CASES = [
    PositionCase("startpos", "startpos"),
    PositionCase("bishop_capture_after_pawn_pushes", "startpos moves 7g7f 3c3d"),
    PositionCase(
        "post_bishop_exchange_bad_66pawn",
        "startpos moves 9g9f 3c3d 7g7f 8c8d 8h2b 3a2b",
    ),
    PositionCase("rook_captures_loose_pawn", "sfen 4k4/9/9/9/9/9/9/4p4/4R4 b - 1"),
    PositionCase(
        "after_common_opening_moves",
        "startpos moves 7g7f 3c3d 2g2f 8c8d 2f2e",
    ),
]


def windows_path_to_wsl(path: Path) -> str:
    resolved = path.resolve()
    drive = resolved.drive.rstrip(":").lower()
    rest = resolved.as_posix().split(":", 1)[1]
    return f"/mnt/{drive}{rest}"


def default_cpp_command() -> list[str]:
    if os.name != "nt":
        return [str(ROOT_DIR / "cpp" / "cpp_search")]

    cpp_exe = ROOT_DIR / "cpp" / "cpp_search.exe"
    if cpp_exe.exists():
        return [str(cpp_exe)]

    if shutil.which("wsl.exe") is not None:
        root = windows_path_to_wsl(ROOT_DIR)
        return ["wsl.exe", "bash", "-lc", f"cd '{root}/cpp' && ./cpp_search"]

    return [str(ROOT_DIR / "cpp" / "cpp_search")]


class CppSearchProcess:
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

    def search(self, case: PositionCase, depth: int) -> BenchmarkSample:
        assert self.process.stdin is not None
        assert self.process.stdout is not None

        self.process.stdin.write(f"position {case.position}\n")
        self.process.stdin.write(f"go depth {depth}\n")
        self.process.stdin.flush()

        started = time.perf_counter_ns()
        info: dict[str, int | str] | None = None
        info_lines: list[dict[str, int | str]] = []
        node_details: dict[int, dict[str, int]] = {}
        bestmove = "resign"

        while True:
            line = self.process.stdout.readline()
            if line == "":
                stderr = ""
                if self.process.stderr is not None:
                    stderr = self.process.stderr.read()
                raise RuntimeError(f"cpp_search exited unexpectedly:\n{stderr}")

            line = line.strip()
            info_match = INFO_RE.match(line)
            if info_match is not None:
                info = {
                    "depth": int(info_match.group("depth")),
                    "score": int(info_match.group("score")),
                    "nodes": int(info_match.group("nodes")),
                    "reported_ms": int(info_match.group("time")),
                    "pv": info_match.group("pv"),
                }
                info_lines.append(info)
                continue

            search_nodes_match = SEARCH_NODES_RE.match(line)
            if search_nodes_match is not None:
                detail = {
                    "nodes": int(search_nodes_match.group("nodes")),
                    "qnodes": int(search_nodes_match.group("qnodes")),
                    "total_nodes": int(search_nodes_match.group("total_nodes")),
                }
                node_details[int(search_nodes_match.group("depth"))] = detail
                continue

            bestmove_match = BESTMOVE_RE.match(line)
            if bestmove_match is not None:
                bestmove = bestmove_match.group("bestmove")
                break

        wall_ns = max(1, time.perf_counter_ns() - started)
        if info is None:
            raise RuntimeError(f"cpp_search returned no info line for {case.name}")

        depth_nodes = []
        previous_nodes = 0
        for line in info_lines:
            cumulative_nodes = int(line["nodes"])
            depth_nodes.append(DepthNodeSample(
                depth=int(line["depth"]),
                cumulative_nodes=cumulative_nodes,
                depth_nodes=cumulative_nodes - previous_nodes,
            ))
            previous_nodes = cumulative_nodes

        final_depth = int(info["depth"])
        final_detail = node_details.get(final_depth, {})
        qnodes = int(final_detail.get("qnodes", 0))
        total_nodes = int(final_detail.get("total_nodes", int(info["nodes"]) + qnodes))

        return BenchmarkSample(
            case_name=case.name,
            depth=final_depth,
            score=int(info["score"]),
            nodes=int(info["nodes"]),
            qnodes=qnodes,
            total_nodes=total_nodes,
            reported_ms=int(info["reported_ms"]),
            wall_ns=wall_ns,
            bestmove=bestmove,
            pv=str(info["pv"]),
            depth_nodes=tuple(depth_nodes),
        )


def selected_cases(names: list[str]) -> list[PositionCase]:
    if not names:
        return CASES

    by_name = {case.name: case for case in CASES}
    missing = [name for name in names if name not in by_name]
    if missing:
        available = ", ".join(case.name for case in CASES)
        raise ValueError(f"unknown case(s): {', '.join(missing)}; available: {available}")
    return [by_name[name] for name in names]


def median_sample(samples: list[BenchmarkSample]) -> BenchmarkSample:
    return sorted(samples, key=lambda sample: sample.total_nodes_per_ns)[len(samples) // 2]


def write_csv(rows: list[BenchmarkSample], stream: TextIO) -> None:
    writer = csv.writer(stream)
    writer.writerow([
        "case",
        "depth",
        "nodes",
        "qnodes",
        "total_nodes",
        "Mnps",
        "total_Mnps",
        "depth_nodes",
    ])
    total_nodes = 0
    total_qnodes = 0
    total_all_nodes = 0
    total_ns = 0
    for row in rows:
        total_nodes += row.nodes
        total_qnodes += row.qnodes
        total_all_nodes += row.total_nodes
        total_ns += row.wall_ns
        writer.writerow([
            row.case_name,
            row.depth,
            row.nodes,
            row.qnodes,
            row.total_nodes,
            f"{row.million_nodes_per_sec:.2f}",
            f"{row.total_million_nodes_per_sec:.2f}",
            row.depth_nodes_text,
        ])
    aggregate_nodes_per_sec = total_nodes / max(1, total_ns) * 1_000_000_000
    aggregate_total_nodes_per_sec = total_all_nodes / max(1, total_ns) * 1_000_000_000
    writer.writerow([
        "aggregate",
        "",
        total_nodes,
        total_qnodes,
        total_all_nodes,
        f"{aggregate_nodes_per_sec / 1_000_000:.2f}",
        f"{aggregate_total_nodes_per_sec / 1_000_000:.2f}",
        "",
    ])


def git_value(args: list[str], default: str) -> str:
    try:
        result = subprocess.run(
            ["git", *args],
            cwd=ROOT_DIR,
            capture_output=True,
            text=True,
            check=True,
        )
    except (OSError, subprocess.CalledProcessError):
        return default
    return result.stdout.strip() or default


def git_dirty_state() -> str:
    status = git_value(["status", "--short"], "")
    return "dirty" if status else "clean"


def write_history_csv(
    rows: list[BenchmarkSample],
    path: Path,
    requested_depth: int,
    warmups: int,
    repeats: int,
) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    exists = path.exists() and path.stat().st_size > 0
    run_id = str(time.time_ns())
    timestamp = datetime.now().astimezone().isoformat(timespec="seconds")
    git_commit = git_value(["rev-parse", "--short", "HEAD"], "unknown")
    git_state = git_dirty_state()

    total_nodes = sum(row.nodes for row in rows)
    total_qnodes = sum(row.qnodes for row in rows)
    total_all_nodes = sum(row.total_nodes for row in rows)
    total_ns = sum(row.wall_ns for row in rows)
    aggregate_nodes_per_sec = total_nodes / max(1, total_ns) * 1_000_000_000
    aggregate_total_nodes_per_sec = total_all_nodes / max(1, total_ns) * 1_000_000_000

    with path.open("a", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        if not exists:
            writer.writerow([
                "run_id",
                "timestamp",
                "git_commit",
                "git_state",
                "requested_depth",
                "warmups",
                "repeats",
                "case",
                "depth",
                "nodes",
                "qnodes",
                "total_nodes",
                "Mnps",
                "total_Mnps",
                "depth_nodes",
            ])

        for row in rows:
            writer.writerow([
                run_id,
                timestamp,
                git_commit,
                git_state,
                requested_depth,
                warmups,
                repeats,
                row.case_name,
                row.depth,
                row.nodes,
                row.qnodes,
                row.total_nodes,
                f"{row.million_nodes_per_sec:.2f}",
                f"{row.total_million_nodes_per_sec:.2f}",
                row.depth_nodes_text,
            ])

        writer.writerow([
            run_id,
            timestamp,
            git_commit,
            git_state,
            requested_depth,
            warmups,
            repeats,
            "aggregate",
            "",
            total_nodes,
            total_qnodes,
            total_all_nodes,
            f"{aggregate_nodes_per_sec / 1_000_000:.2f}",
            f"{aggregate_total_nodes_per_sec / 1_000_000:.2f}",
            "",
        ])


def print_table(rows: list[BenchmarkSample], warmups: int, repeats: int) -> None:
    print(f"warmups={warmups} repeats={repeats}")
    print("case,depth,nodes,qnodes,total_nodes,Mnps,total_Mnps,depth_nodes")
    total_nodes = 0
    total_qnodes = 0
    total_all_nodes = 0
    total_ns = 0
    for row in rows:
        total_nodes += row.nodes
        total_qnodes += row.qnodes
        total_all_nodes += row.total_nodes
        total_ns += row.wall_ns
        print(
            f"{row.case_name},{row.depth},{row.nodes},{row.qnodes},{row.total_nodes},"
            f"{row.million_nodes_per_sec:.2f},{row.total_million_nodes_per_sec:.2f},"
            f"{row.depth_nodes_text}"
        )

    aggregate_nodes_per_sec = total_nodes / max(1, total_ns) * 1_000_000_000
    aggregate_total_nodes_per_sec = total_all_nodes / max(1, total_ns) * 1_000_000_000
    print(
        f"aggregate,,{total_nodes},{total_qnodes},{total_all_nodes},"
        f"{aggregate_nodes_per_sec / 1_000_000:.2f},"
        f"{aggregate_total_nodes_per_sec / 1_000_000:.2f},"
    )


def run_benchmark(
    command: list[str],
    cases: list[PositionCase],
    depth: int,
    warmups: int,
    repeats: int,
) -> list[BenchmarkSample]:
    searcher = CppSearchProcess(command)
    try:
        rows: list[BenchmarkSample] = []
        for case in cases:
            for _ in range(warmups):
                searcher.search(case, depth)
            samples = [searcher.search(case, depth) for _ in range(repeats)]
            rows.append(median_sample(samples))
        return rows
    finally:
        searcher.close()


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Benchmark cpp_search as nodes per wall-clock nanosecond."
    )
    parser.add_argument("--depth", type=int, default=5)
    parser.add_argument("--warmups", type=int, default=2)
    parser.add_argument("--repeats", type=int, default=9)
    parser.add_argument(
        "--case",
        action="append",
        default=[],
        help="Run only a named case. Can be specified multiple times.",
    )
    parser.add_argument(
        "--command",
        nargs="+",
        default=None,
        help="Override cpp_search command. Example: --command cpp/cpp_search",
    )
    parser.add_argument(
        "--csv",
        type=Path,
        default=None,
        help="Also write machine-readable CSV to this path.",
    )
    parser.add_argument(
        "--history",
        type=Path,
        default=DEFAULT_HISTORY_PATH,
        help=f"Append benchmark rows to this CSV history file. Default: {DEFAULT_HISTORY_PATH}",
    )
    parser.add_argument(
        "--no-history",
        action="store_true",
        help="Do not append to the benchmark history CSV.",
    )
    args = parser.parse_args()

    if args.depth < 1:
        parser.error("--depth must be >= 1")
    if args.warmups < 0:
        parser.error("--warmups must be >= 0")
    if args.repeats < 1:
        parser.error("--repeats must be >= 1")

    try:
        cases = selected_cases(args.case)
    except ValueError as exc:
        parser.error(str(exc))

    command = args.command or default_cpp_command()
    rows = run_benchmark(command, cases, args.depth, args.warmups, args.repeats)
    print_table(rows, args.warmups, args.repeats)

    if args.csv is not None:
        with args.csv.open("w", newline="", encoding="utf-8") as stream:
            write_csv(rows, stream)

    if not args.no_history:
        write_history_csv(
            rows,
            args.history,
            args.depth,
            args.warmups,
            args.repeats,
        )
        print(f"history={args.history}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
