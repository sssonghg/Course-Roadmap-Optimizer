# v12 changes (vs v11)

- Adopted 24-page PDF project specification, except retained **USER-SELECTED RGTO order** as explicitly requested.
- Restricted active source academic rules to 2025/2026 **general** (2 routes); archived advanced records in `references/archived_v11_source/`.
- Remapped 16 modules: four required major courses removed from module R; new `설계` module contains adventure design/open-source project. Each cohort: 36 module courses + 7 individually managed = 43 groups.
- Changed profile to variable `module_priority_ids` (1..16), user `remaining_major_credits`, `current_grade>=5`, configurable RGTO permutation and max term major credits <=18.
- Derived true 2025/2026 sections by course x year x term: `data/metrics/O_sections_2025_2026_43x4.csv`; 2023/24 rows in historical source are ignored by O.
- New `lexicographic.c`: R credit vector, G transitive closure ratio, T mean absolute semester distance, O normalized mean section choice.
- Reworked `plan_validation.c`: PDF H1..H9 (including selected modules and observed offering terms); user remaining credit target (not fixed 60/72); mandatory 4 core + A/B; excess credit first comparator.
- Added `plan_course_allowed()`, `plan_precheck()`, `tools/candidates_cli.c` and demo of 2 **valid** equal-credit plans.
- Retained Greedy/DP/Backtracking stubs intentionally empty; no claim of full recommendation solver.
- Known gap: research pathway B requires individual research topic code/credit/section linkage. G zero denominator uses provisional G=0 policy subject to sensitivity analysis.
