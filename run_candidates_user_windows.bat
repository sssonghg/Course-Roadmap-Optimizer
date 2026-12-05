@echo off
chcp 65001 >nul
cd /d "%~dp0"
if not exist build mkdir build
gcc -std=c11 -O2 -Wall -Wextra -Iinclude src\csv_io.c src\dataset.c src\profile.c src\lexicographic.c src\plan_validation.c tools\candidates_cli.c -lm -o build\candidates.exe && build\candidates.exe data\source data\examples\student_profile_user.csv data\examples\completed_courses_user.csv data\metrics generated\user_selected_candidates.csv
if errorlevel 1 echo ERROR: GCC (MinGW-w64) and valid input CSV required.
pause
