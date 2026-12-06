#!/bin/sh
set -eu
cd "$(dirname "$0")"
mkdir -p build generated
CC=${CC:-cc}
COMMON='src/csv_io.c src/dataset.c src/profile.c src/lexicographic.c src/plan_validation.c'
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iinclude $COMMON tests/v13_test.c -lm -o build/v13_test
./build/v13_test
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iinclude src/csv_io.c src/dataset.c src/profile.c src/main.c -lm -o build/dataset_builder
./build/dataset_builder data/source generated data/examples/student_profile_demo_FAKE.csv data/examples/completed_courses_demo_FAKE.csv generated/demo_profile
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iinclude tools/profile_input_cli.c src/csv_io.c -o build/profile_input
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iinclude $COMMON tools/score_plan_cli.c -lm -o build/score_plan
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iinclude $COMMON tools/candidates_cli.c -lm -o build/candidates
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iinclude $COMMON team_slots/*.c -lm -o build/team_runner
./build/candidates data/source data/examples/student_profile_demo_FAKE.csv data/examples/completed_courses_demo_FAKE.csv data/metrics generated/demo_selected_candidates.csv
./build/score_plan data/source data/examples/student_profile_demo_FAKE.csv data/examples/completed_courses_demo_FAKE.csv data/metrics data/examples/lex/plan_valid_A_FAKE.csv data/examples/lex/plan_valid_B_FAKE.csv
./build/candidates data/source data/examples/student_profile_route_B_FAKE.csv data/examples/completed_courses_demo_FAKE.csv data/metrics generated/research_route_B_candidates_FAKE.csv
./build/score_plan data/source data/examples/student_profile_route_B_FAKE.csv data/examples/completed_courses_demo_FAKE.csv data/metrics data/examples/lex/plan_route_B_22cr_FAKE.csv
./build/candidates data/source data/examples/student_profile_route_B_completed_FAKE.csv data/examples/completed_research_DAI_FAKE.csv data/metrics generated/research_B_already_completed_candidates_FAKE.csv
./build/score_plan data/source data/examples/student_profile_route_B_completed_FAKE.csv data/examples/completed_research_DAI_FAKE.csv data/metrics data/examples/lex/plan_route_B_completed_DAI_FAKE.csv
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iinclude -Itests $COMMON team_slots/greedy.c team_slots/dp.c team_slots/backtracking.c tests/exhaustive_oracle.c tools/research_runner.c -lm -o build/research_runner
$CC -std=c11 -O2 -Wall -Wextra -Werror -Iinclude $COMMON tests/objective_regression.c -lm -o build/objective_regression
./build/objective_regression
python3 tests/test_research.py
$CC -std=c11 -O2 -Wall -Wextra -Werror -DDP_MAX_TRANSITIONS=1 -DDP_TRACE=0 -Iinclude $COMMON team_slots/dp.c tests/resource_limit_test.c -lm -o build/resource_limit_test
./build/resource_limit_test
printf '\n[PASS] v13 PDF-based C11 modules, loader, candidates, validation, scoring, algorithms slots built.\n'
