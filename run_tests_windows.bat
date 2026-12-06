@echo off
chcp 65001 >nul
cd /d "%~dp0"
if not exist build mkdir build
set COMMON=src\csv_io.c src\dataset.c src\profile.c src\lexicographic.c src\plan_validation.c
gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude %COMMON% tests\v13_test.c -lm -o build\v13_test.exe
if errorlevel 1 goto failed
build\v13_test.exe
if errorlevel 1 goto failed
gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude src\csv_io.c src\dataset.c src\profile.c src\main.c -lm -o build\dataset_builder.exe
if errorlevel 1 goto failed
build\dataset_builder.exe data\source generated data\examples\student_profile_demo_FAKE.csv data\examples\completed_courses_demo_FAKE.csv generated\demo_profile
if errorlevel 1 goto failed
gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude %COMMON% tools\score_plan_cli.c -lm -o build\score_plan.exe
if errorlevel 1 goto failed
gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude %COMMON% tools\candidates_cli.c -lm -o build\candidates.exe
if errorlevel 1 goto failed
gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude %COMMON% team_slots\*.c -lm -o build\team_runner.exe
if errorlevel 1 goto failed
build\candidates.exe data\source data\examples\student_profile_demo_FAKE.csv data\examples\completed_courses_demo_FAKE.csv data\metrics generated\demo_selected_candidates.csv
if errorlevel 1 goto failed
build\score_plan.exe data\source data\examples\student_profile_demo_FAKE.csv data\examples\completed_courses_demo_FAKE.csv data\metrics data\examples\lex\plan_valid_A_FAKE.csv data\examples\lex\plan_valid_B_FAKE.csv
if errorlevel 1 goto failed
build\candidates.exe data\source data\examples\student_profile_route_B_FAKE.csv data\examples\completed_courses_demo_FAKE.csv data\metrics generated\research_route_B_candidates_FAKE.csv
if errorlevel 1 goto failed
build\score_plan.exe data\source data\examples\student_profile_route_B_FAKE.csv data\examples\completed_courses_demo_FAKE.csv data\metrics data\examples\lex\plan_route_B_22cr_FAKE.csv
if errorlevel 1 goto failed
build\candidates.exe data\source data\examples\student_profile_route_B_completed_FAKE.csv data\examples\completed_research_DAI_FAKE.csv data\metrics generated\research_B_already_completed_candidates_FAKE.csv
if errorlevel 1 goto failed
build\score_plan.exe data\source data\examples\student_profile_route_B_completed_FAKE.csv data\examples\completed_research_DAI_FAKE.csv data\metrics data\examples\lex\plan_route_B_completed_DAI_FAKE.csv
if errorlevel 1 goto failed
gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude -Itests %COMMON% team_slots\greedy.c team_slots\dp.c team_slots\backtracking.c tests\exhaustive_oracle.c tools\research_runner.c -lm -o build\research_runner.exe
if errorlevel 1 goto failed
gcc -std=c11 -O2 -Wall -Wextra -Werror -Iinclude %COMMON% tests\objective_regression.c -lm -o build\objective_regression.exe
if errorlevel 1 goto failed
build\objective_regression.exe
if errorlevel 1 goto failed
python tests\test_research.py
if errorlevel 1 goto failed
gcc -std=c11 -O2 -Wall -Wextra -Werror -DDP_MAX_TRANSITIONS=1 -DDP_TRACE=0 -Iinclude %COMMON% team_slots\dp.c tests\resource_limit_test.c -lm -o build\resource_limit_test.exe
if errorlevel 1 goto failed
build\resource_limit_test.exe
if errorlevel 1 goto failed
echo [PASS] v13 C tests, independent oracle, policy and diagnostics.
goto done
:failed
echo [FAIL] Check GCC installation, source paths, or input CSV.
:done
pause
