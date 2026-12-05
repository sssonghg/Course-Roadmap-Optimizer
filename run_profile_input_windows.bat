@echo off
chcp 65001 >nul
cd /d "%~dp0"
if not exist build mkdir build
gcc -std=c11 -O2 -Wall -Wextra -Iinclude tools\profile_input_cli.c src\csv_io.c -o build\profile_input.exe && build\profile_input.exe data\examples\student_profile_user.csv data\source\module_catalog_16.csv
if errorlevel 1 echo ERROR: install gcc (MinGW-w64) and add it to PATH.
pause
