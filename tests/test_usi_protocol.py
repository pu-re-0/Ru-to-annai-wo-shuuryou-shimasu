import re
import os
import subprocess
import sys
import threading
import time
import unittest
from pathlib import Path


ROOT_DIR = Path(__file__).resolve().parents[1]
BESTMOVE_RE = re.compile(r"^bestmove (resign|[1-9][a-i][1-9][a-i]\+?|[PLNSGBR]\*[1-9][a-i])$", re.MULTILINE)


def run_engine(commands: list[str], timeout: float = 5.0) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, "main.py"],
        input="\n".join(commands) + "\n",
        text=True,
        capture_output=True,
        cwd=ROOT_DIR,
        timeout=timeout,
        check=False,
    )


def run_engine_with_env(
    commands: list[str],
    env: dict[str, str],
    timeout: float = 5.0,
) -> subprocess.CompletedProcess[str]:
    process_env = os.environ.copy()
    process_env.update(env)
    return subprocess.run(
        [sys.executable, "main.py"],
        input="\n".join(commands) + "\n",
        text=True,
        capture_output=True,
        cwd=ROOT_DIR,
        timeout=timeout,
        check=False,
        env=process_env,
    )


class EngineProcess:
    def __init__(self) -> None:
        self.process = subprocess.Popen(
            [sys.executable, "main.py"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            cwd=ROOT_DIR,
        )
        self.stdout_lines: list[str] = []
        self._lock = threading.Lock()
        self._reader = threading.Thread(target=self._read_stdout, daemon=True)
        self._reader.start()

    def _read_stdout(self) -> None:
        assert self.process.stdout is not None
        for line in self.process.stdout:
            with self._lock:
                self.stdout_lines.append(line)

    def send(self, command: str) -> None:
        assert self.process.stdin is not None
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()

    def stdout(self) -> str:
        with self._lock:
            return "".join(self.stdout_lines)

    def wait_for_stdout(self, pattern: re.Pattern[str], timeout: float = 5.0) -> str:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            output = self.stdout()
            if pattern.search(output):
                return output
            if self.process.poll() is not None:
                break
            time.sleep(0.01)

        output = self.stdout()
        self.close()
        self.fail(f"timed out waiting for {pattern.pattern!r}; stdout was:\n{output}")

    def close(self) -> None:
        if self.process.poll() is None:
            try:
                self.send("quit")
                self.process.wait(timeout=2.0)
            except (BrokenPipeError, subprocess.TimeoutExpired):
                self.process.kill()
                self.process.wait(timeout=2.0)
        self._reader.join(timeout=1.0)
        for stream in (self.process.stdin, self.process.stdout, self.process.stderr):
            if stream is not None and not stream.closed:
                stream.close()

    def fail(self, message: str) -> None:
        raise AssertionError(message)


class UsiProtocolTest(unittest.TestCase):
    def test_usi_and_isready(self) -> None:
        process = run_engine(["usi", "isready", "quit"])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("id name Ru-to-annai-wo-shuuryou-shimasu", process.stdout)
        self.assertIn("option name SearchBackend type combo default python var python var cpp", process.stdout)
        self.assertIn("option name CppSearchPath type string default", process.stdout)
        self.assertIn("usiok", process.stdout)
        self.assertIn("readyok", process.stdout)

    def test_search_backend_default_can_be_set_from_environment(self) -> None:
        process = run_engine_with_env(
            ["usi", "isready", "quit"],
            {"RUTO_SEARCH_BACKEND": "cpp"},
        )

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("option name SearchBackend type combo default cpp var python var cpp", process.stdout)
        self.assertIn("readyok", process.stdout)

    def test_startpos_depth_search_returns_bestmove(self) -> None:
        process = run_engine(["position startpos", "go depth 1", "quit"])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertRegex(process.stdout, BESTMOVE_RE)

    def test_startpos_moves_depth_search_returns_bestmove(self) -> None:
        process = run_engine(["position startpos moves 7g7f", "go depth 1", "quit"])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertRegex(process.stdout, BESTMOVE_RE)

    def test_sfen_depth_search_returns_bestmove(self) -> None:
        process = run_engine(
            [
                "position sfen lnsgkgsnl/1r5b1/ppppppppp/9/9/9/PPPPPPPPP/1B5R1/LNSGKGSNL b - 1",
                "go depth 1",
                "quit",
            ]
        )

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertRegex(process.stdout, BESTMOVE_RE)

    def test_guided_depth_search_returns_bestmove(self) -> None:
        process = run_engine(["position startpos", "go guided depth 1", "quit"])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("info string guided ", process.stdout)
        self.assertRegex(process.stdout, BESTMOVE_RE)

    def test_cpp_backend_falls_back_when_path_is_invalid(self) -> None:
        process = run_engine([
            "setoption name SearchBackend value cpp",
            "setoption name CppSearchPath value missing_cpp_search_binary",
            "position startpos",
            "go depth 1",
            "quit",
        ])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("info string cpp search failed:", process.stdout)
        self.assertIn("falling back to python", process.stdout)
        self.assertRegex(process.stdout, BESTMOVE_RE)

    def test_malformed_go_returns_resign_and_keeps_running(self) -> None:
        process = run_engine(["go depth abc", "isready", "quit"])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("bestmove resign", process.stdout)
        self.assertIn("readyok", process.stdout)

    def test_malformed_position_does_not_crash(self) -> None:
        process = run_engine(["position sfen invalid", "isready", "quit"])

        self.assertEqual(process.returncode, 0, process.stderr)
        self.assertIn("info string invalid position", process.stdout)
        self.assertIn("readyok", process.stdout)

    def test_stop_during_infinite_search_returns_bestmove(self) -> None:
        engine = EngineProcess()
        try:
            engine.send("position startpos")
            engine.send("go infinite")
            time.sleep(0.05)
            engine.send("stop")

            output = engine.wait_for_stdout(BESTMOVE_RE)
            self.assertRegex(output, BESTMOVE_RE)
        finally:
            engine.close()

    def test_stop_during_guided_infinite_search_returns_bestmove(self) -> None:
        engine = EngineProcess()
        try:
            engine.send("position startpos")
            engine.send("go guided infinite")
            time.sleep(0.05)
            engine.send("stop")

            output = engine.wait_for_stdout(BESTMOVE_RE)
            self.assertIn("info string guided ", output)
            self.assertRegex(output, BESTMOVE_RE)
        finally:
            engine.close()


if __name__ == "__main__":
    unittest.main()
