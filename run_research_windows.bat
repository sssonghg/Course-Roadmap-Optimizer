@echo off
cd /d "%~dp0"
set CC=gcc
python tools\run_research.py %*
exit /b %errorlevel%
