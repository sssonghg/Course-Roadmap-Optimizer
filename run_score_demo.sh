#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build
cc -std=c11 -O2 -Wall -Wextra -Iinclude src/csv_io.c src/dataset.c src/profile.c src/lexicographic.c src/plan_validation.c tools/score_plan_cli.c -lm -o build/score_plan
./build/score_plan data/source data/examples/student_profile_demo_FAKE.csv data/examples/completed_courses_demo_FAKE.csv data/metrics data/examples/lex/plan_valid_A_FAKE.csv data/examples/lex/plan_valid_B_FAKE.csv
