#!/usr/bin/env bash
set -eu

cd "$(dirname "$0")/.."

python3 -m venv .venv-wsl
.venv-wsl/bin/python -m pip install -U pip
.venv-wsl/bin/python -m pip install -r requirements.txt

echo "WSL venv is ready: .venv-wsl/bin/python"
