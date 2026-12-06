#ifndef TEAM_ALGORITHMS_H
#define TEAM_ALGORITHMS_H
#include "dataset.h"
#include "lexicographic.h"
/* Shared solver contract. Teams implement Greedy, DP and Backtracking ONLY.
 Allowed candidates: uncompleted mandatory courses for route A/B plus courses in
 the user's selected modules. Hard constraints: selected set, opening term,
 remaining credits, 4 required courses, route A/B, max credits, no retakes,
 semester count. Compare valid whole plans via plan_compare_valid(), which first
 minimizes excess credits, then compares RGTO in the system policy order.
 NOTE: Greedy step-level / DP state-level scoring requires algorithm design. */
typedef enum { TEAM_OK=0, TEAM_NO_SOLUTION=1, TEAM_INPUT_INCOMPLETE=2,
               TEAM_NOT_IMPLEMENTED=3, TEAM_INTERNAL_ERROR=4, TEAM_RESOURCE_LIMIT=5 } TeamStatus;
TeamStatus team_run_greedy(const DS_Dataset*,const DS_Context*,const LexData*,DS_Plan*);
TeamStatus team_run_dp(const DS_Dataset*,const DS_Context*,const LexData*,DS_Plan*);
TeamStatus team_run_backtracking(const DS_Dataset*,const DS_Context*,const LexData*,DS_Plan*);
#endif
