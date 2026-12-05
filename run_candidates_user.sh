#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build generated
cc -std=c11 -O2 -Wall -Wextra -Iinclude src/csv_io.c src/dataset.c src/profile.c src/lexicographic.c src/plan_validation.c tools/candidates_cli.c -lm -o build/candidates
./build/candidates data/source data/examples/student_profile_user.csv data/examples/completed_courses_user.csv data/metrics generated/user_selected_candidates.csv
