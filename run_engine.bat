@echo off
setlocal

cd /d "%~dp0"

set "RUTO_SEARCH_BACKEND=cpp"

if exist ".venv\Scripts\python.exe" (
    ".venv\Scripts\python.exe" main.py
) else if exist ".venv-wsl\bin\python" (
    where wsl.exe >nul 2>nul
    if not errorlevel 1 (
        wsl.exe --cd "%CD%" --exec env RUTO_SEARCH_BACKEND=%RUTO_SEARCH_BACKEND% .venv-wsl/bin/python main.py
    ) else (
        python main.py
    )
) else (
    where py >nul 2>nul
    if not errorlevel 1 (
        py -3 main.py
    ) else (
        python main.py
    )
)
