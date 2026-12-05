#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build
cc -std=c11 -O2 -Wall -Wextra -Iinclude tools/profile_input_cli.c src/csv_io.c -o build/profile_input
./build/profile_input data/examples/student_profile_user.csv data/source/module_catalog_16.csv
