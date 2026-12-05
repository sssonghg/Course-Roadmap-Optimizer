@echo off
chcp 65001 >nul
cd /d "%~dp0"
if not exist build mkdir build
gcc -std=c11 -O2 -Wall -Wextra -Iinclude src\csv_io.c src\dataset.c src\profile.c src\main.c -lm -o build\dataset_builder.exe && build\dataset_builder.exe data\source generated data\examples\student_profile_user.csv data\examples\completed_courses_user.csv generated\user_profile
if errorlevel 1 echo ERROR: install gcc (MinGW-w64) and add it to PATH.
pause
