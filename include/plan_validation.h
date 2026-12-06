#ifndef COURSE_PLAN_VALIDATION_H
#define COURSE_PLAN_VALIDATION_H
#include "dataset.h"
#include "lexicographic.h"
#include <stddef.h>
/* MAJOR requirements only. No university-wide graduation certificate.
   UNKNOWN_DATA and FAIL cannot be ranked as final valid solutions. */
typedef enum { PLAN_PASS=0,PLAN_FAIL=1,PLAN_UNKNOWN_DATA=2 } PlanHardStatus;
typedef struct {
 int fail_count,unknown_count,term_limit_failures,required_missing;
 int planned_half,required_min_half,excess_half;
 int offering_failures,selection_failures;
 char first_fail[256],first_unknown[256];
 PlanHardStatus status;
} PlanHardCheck;
PlanHardStatus plan_validate_hard(const DS_Dataset *d,const DS_Context *c,const DS_Plan *p,
                                  const LexData *metrics,PlanHardCheck *out);
/* Candidate selection and quick necessary feasibility checks, not a solver/proof. */
int plan_course_allowed(const DS_Dataset *d,const DS_Context *c,const LexData *m,int course_index);
typedef struct {
 int candidate_half,semester_capacity_half,shortfall_half;
 int missing_mandatory_count,unverified_research,unknown_credit_count;
 int obviously_infeasible;char explanation[256],suggestion[256];
} PlanPrecheck;
void plan_precheck(const DS_Dataset *d,const DS_Context *c,const LexData *m,PlanPrecheck *out);
void plan_print_precheck(const PlanPrecheck *out);
/* Best-effort display only; never certified as a final solution. */
void plan_make_provisional(const DS_Dataset*,const DS_Context*,const LexData*,DS_Plan*);
void plan_print_choices(const DS_Dataset*,const DS_Context*,const DS_Plan*);
const char *plan_hard_status_name(PlanHardStatus status);
void plan_print_hard(const PlanHardCheck *check);
/* Feasibility then minimum extra credits then system/research RGTO. 2=blocked. */
int plan_compare_valid(const PlanHardCheck *a_hard,const LexScore *a,
                       const PlanHardCheck *b_hard,const LexScore *b,
                       const char *metric_priority);
#endif
