import importlib.util
import platform
import shutil
import subprocess
import sys
from pathlib import Path


ROOT_DIR = Path(__file__).resolve().parents[1]


def has_module(name: str) -> bool:
    return importlib.util.find_spec(name) is not None


def command_version(command: list[str]) -> str:
    try:
        process = subprocess.run(
            command,
            text=True,
            capture_output=True,
            timeout=5,
            check=False,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return f"unavailable ({exc})"
    output = (process.stdout or process.stderr).strip().splitlines()
    if not output:
        return f"exit={process.returncode}"
    return output[0]


def main() -> int:
    print("test environment")
    print(f"  platform: {platform.platform()}")
    print(f"  python:   {sys.executable}")
    print(f"  version:  {sys.version.split()[0]}")
    print(f"  cwd:      {ROOT_DIR}")

    print("python packages")
    for package in ("cshogi", "numpy"):
        print(f"  {package}: {'ok' if has_module(package) else 'missing'}")

    print("native tools")
    gpp = shutil.which("g++")
    make = shutil.which("make")
    print(f"  g++:  {gpp or 'missing'}")
    if gpp:
        print(f"        {command_version(['g++', '--version'])}")
    print(f"  make: {make or 'missing'}")

    print("cpp binaries")
    for relpath in ("cpp/cpp_search", "cpp/cpp_search.exe"):
        path = ROOT_DIR / relpath
        print(f"  {relpath}: {'exists' if path.exists() else 'missing'}")

    print("recommended commands")
    if platform.system() == "Windows":
        print("  run this from WSL for full tests:")
        print("  scripts/test_wsl.sh")
    else:
        if has_module("cshogi"):
            print("  scripts/test_wsl.sh")
        else:
            print("  scripts/setup_wsl_venv.sh")
            print("  scripts/test_wsl.sh")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
