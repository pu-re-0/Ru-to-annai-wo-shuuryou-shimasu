import argparse
import re
import subprocess
from dataclasses import dataclass
from pathlib import Path

from benchmark_cpp_nodes import CASES, PositionCase, selected_cases


ROOT_DIR = Path(__file__).resolve().parents[1]
KEY_VALUE_RE = re.compile(r"(\w+)=([^\s]+)")


@dataclass(frozen=True)
class QuiescenceProfile:
    case_name: str
    nodes: int
    qnodes: int
    total_nodes: int
    elapsed_ms: int
    q_root_ms: float
    q_calls_per_node: float
    q_calls_per_total_node: float
    q_calls_per_root: float
    tactical_generated: int
    tactical_searched: int
    tactical_waste_rate: float
    quiet_generated: int
    quiet_accepted: int
    quiet_reject_rate: float
    stand_pat_cutoff_rate: float


def default_profile_command() -> list[str]:
    profile_binary = Path("/tmp/ruto_cpp_search_profile")
    if profile_binary.exists():
        return [str(profile_binary)]
    return [str(ROOT_DIR / "cpp" / "cpp_search")]


def parse_key_values(line: str) -> dict[str, str]:
    return {match.group(1): match.group(2) for match in KEY_VALUE_RE.finditer(line)}


class CppProfileProcess:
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
                assert self.process.stdin is not None
                self.process.stdin.write("quit\n")
                self.process.stdin.flush()
                self.process.wait(timeout=2.0)
            except (BrokenPipeError, OSError, subprocess.TimeoutExpired):
                self.process.kill()
                self.process.wait(timeout=2.0)

    def profile(self, case: PositionCase, depth: int) -> QuiescenceProfile:
        assert self.process.stdin is not None
        assert self.process.stdout is not None
        self.process.stdin.write(f"position {case.position}\n")
        self.process.stdin.write(f"debug searchprofile depth {depth}\n")
        self.process.stdin.write("quit\n")
        self.process.stdin.flush()

        search_summary: dict[str, str] | None = None
        q_summary: dict[str, str] | None = None
        q_moves: dict[str, str] | None = None
        while True:
            line = self.process.stdout.readline()
            if line == "":
                break
            line = line.strip()
            if line.startswith("info string search_profile_summary"):
                search_summary = parse_key_values(line)
            elif line.startswith("info string quiescence_profile_summary"):
                q_summary = parse_key_values(line)
            elif line.startswith("info string quiescence_move_summary"):
                q_moves = parse_key_values(line)

        if search_summary is None or q_summary is None or q_moves is None:
            raise RuntimeError(
                "missing quiescence profile output; rebuild cpp_search with "
                "CXXFLAGS='-std=c++17 -O2 -Wall -Wextra -pedantic -DRUTO_SEARCH_PROFILE'"
            )

        return QuiescenceProfile(
            case_name=case.name,
            nodes=int(search_summary["nodes"]),
            qnodes=int(search_summary.get("qnodes", q_summary["q_calls"])),
            total_nodes=int(search_summary.get("total_nodes", search_summary["nodes"])),
            elapsed_ms=int(search_summary["elapsed_ms"]),
            q_root_ms=float(q_summary["q_root_ms"]),
            q_calls_per_node=float(q_summary["q_calls_per_node"]),
            q_calls_per_total_node=float(q_summary.get("q_calls_per_total_node", "0")),
            q_calls_per_root=float(q_summary["q_calls_per_root"]),
            tactical_generated=int(q_moves["tactical_generated"]),
            tactical_searched=int(q_moves["tactical_searched"]),
            tactical_waste_rate=float(q_moves["tactical_waste_rate"]),
            quiet_generated=int(q_moves["quiet_generated"]),
            quiet_accepted=int(q_moves["quiet_accepted"]),
            quiet_reject_rate=float(q_moves["quiet_reject_rate"]),
            stand_pat_cutoff_rate=float(q_summary["q_stand_pat_cutoff_rate"]),
        )


def run_profiles(command: list[str], cases: list[PositionCase], depth: int) -> list[QuiescenceProfile]:
    rows = []
    for case in cases:
        profiler = CppProfileProcess(command)
        try:
            rows.append(profiler.profile(case, depth))
        finally:
            profiler.close()
    return rows


def print_table(rows: list[QuiescenceProfile], depth: int) -> None:
    print(f"depth={depth}")
    print(
        "case,nodes,qnodes,total_nodes,elapsed_ms,q_root_ms,"
        "q_calls_per_node,q_calls_per_total_node,q_calls_per_root,"
        "tactical_generated,tactical_searched,tactical_waste_rate,"
        "quiet_generated,quiet_accepted,quiet_reject_rate,stand_pat_cutoff_rate"
    )
    total_nodes = 0
    total_qnodes = 0
    total_all_nodes = 0
    total_elapsed_ms = 0
    total_q_root_ms = 0.0
    for row in rows:
        total_nodes += row.nodes
        total_qnodes += row.qnodes
        total_all_nodes += row.total_nodes
        total_elapsed_ms += row.elapsed_ms
        total_q_root_ms += row.q_root_ms
        print(
            f"{row.case_name},{row.nodes},{row.qnodes},{row.total_nodes},"
            f"{row.elapsed_ms},{row.q_root_ms:.3f},"
            f"{row.q_calls_per_node:.3f},{row.q_calls_per_total_node:.3f},"
            f"{row.q_calls_per_root:.3f},"
            f"{row.tactical_generated},{row.tactical_searched},"
            f"{row.tactical_waste_rate:.3f},{row.quiet_generated},"
            f"{row.quiet_accepted},{row.quiet_reject_rate:.3f},"
            f"{row.stand_pat_cutoff_rate:.3f}"
        )
    print(
        f"aggregate,{total_nodes},{total_qnodes},{total_all_nodes},"
        f"{total_elapsed_ms},{total_q_root_ms:.3f},,,,,,,,,,"
    )


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Run debug searchprofile and print quiescence-specific counters."
    )
    parser.add_argument("--depth", type=int, default=6)
    parser.add_argument(
        "--case",
        action="append",
        default=[],
        choices=[case.name for case in CASES],
        help="Run only a named case. Can be specified multiple times.",
    )
    parser.add_argument(
        "--command",
        nargs="+",
        default=None,
        help="Profile cpp_search command. Defaults to /tmp/ruto_cpp_search_profile if present.",
    )
    args = parser.parse_args()

    if args.depth < 1:
        parser.error("--depth must be >= 1")
    cases = selected_cases(args.case)
    rows = run_profiles(args.command or default_profile_command(), cases, args.depth)
    print_table(rows, args.depth)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
