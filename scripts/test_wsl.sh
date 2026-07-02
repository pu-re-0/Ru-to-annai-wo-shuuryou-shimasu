#!/usr/bin/env bash
set -eu

cd "$(dirname "$0")/.."

PYTHON="${RUTO_TEST_PYTHON:-.venv-wsl/bin/python}"
if [ ! -x "$PYTHON" ]; then
  PYTHON="python3"
fi

"$PYTHON" tools/check_test_env.py

if ! "$PYTHON" -c "import cshogi, numpy" >/dev/null 2>&1; then
  echo "missing Python dependencies for full tests"
  echo "run: scripts/setup_wsl_venv.sh"
  exit 1
fi

make -C cpp
"$PYTHON" -m unittest discover -s tests
