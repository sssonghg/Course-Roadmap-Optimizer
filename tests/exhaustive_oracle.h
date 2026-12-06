#ifndef EXHAUSTIVE_ORACLE_H
#define EXHAUSTIVE_ORACLE_H
#include "team_algorithms.h"
/* Independent small-instance oracle: no DP merge, no credit bound pruning.
 * Only opening and per-term capacity feasibility are used before leaf checks. */
TeamStatus oracle_run(const DS_Dataset*,const DS_Context*,const LexData*,DS_Plan*);
unsigned long long oracle_nodes(void);
#endif
