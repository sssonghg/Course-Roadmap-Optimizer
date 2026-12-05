#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build generated
cc -std=c11 -O2 -Wall -Wextra -Iinclude src/csv_io.c src/dataset.c src/profile.c src/main.c -lm -o build/dataset_builder
./build/dataset_builder data/source generated data/examples/student_profile_demo_FAKE.csv data/examples/completed_courses_demo_FAKE.csv generated/demo_profile
printf '\n[OK] C-only dataset generated.\n'
