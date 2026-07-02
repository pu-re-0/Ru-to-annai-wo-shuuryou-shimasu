@echo off
setlocal

set "ROOT_DIR=%~dp0.."
cd /d "%ROOT_DIR%"

if exist ".venv\Scripts\python.exe" (
    ".venv\Scripts\python.exe" tools\benchmark_cpp_nodes.py %*
) else if exist ".venv-wsl\bin\python" (
    where wsl.exe >nul 2>nul
    if not errorlevel 1 (
        wsl.exe --cd "%CD%" --exec .venv-wsl/bin/python tools/benchmark_cpp_nodes.py %*
    ) else (
        python tools\benchmark_cpp_nodes.py %*
    )
) else (
    where py >nul 2>nul
    if not errorlevel 1 (
        py -3 tools\benchmark_cpp_nodes.py %*
    ) else (
        python tools\benchmark_cpp_nodes.py %*
    )
)
