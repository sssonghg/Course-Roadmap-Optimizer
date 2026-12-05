#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build
cc -std=c11 -O2 -Wall -Wextra -Iinclude src/csv_io.c src/dataset.c src/profile.c src/lexicographic.c src/plan_validation.c team_slots/*.c -lm -o build/team_runner
./build/team_runner data/source data/examples/student_profile_demo_FAKE.csv data/examples/completed_courses_demo_FAKE.csv data/metrics
