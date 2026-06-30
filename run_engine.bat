@echo off
cd /d %~dp0
set RUTO_SEARCH_BACKEND=cpp
.venv\Scripts\python.exe main.py
