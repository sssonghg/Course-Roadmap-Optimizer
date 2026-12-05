#ifndef COURSE_DATASET_H
#define COURSE_DATASET_H
#include <stddef.h>
#include <stdint.h>
#define DS_MODULE_COUNT 16
#define DS_MAX_MODULE_PREFERENCES 16
#define DS_MAX_PLAN 128
#define DS_MAX_COMPLETED 256
#define DS_UNKNOWN (-1)

typedef struct {
 char id[40], subject_id[16], name[256], credit_status[80];
 int credits_half; /* 3 credits = 6; -1 means unknown. */
 int is_design_course; /* only four user-confirmed design course groups */
 int design_credits_half; /* for planned courses: ALL course credits, 0 for non-design */
 unsigned historical_term_mask; /* bit0=term1, bit1=term2, observed in 2023-2026 ONLY. */
} DS_Course;

typedef struct {
 int entry_year, major_min_half, professional_min_pct, design_min_half;
 int required_credit_min_half, elective_credit_min_half, required_course_count;
 char transfer[24], program[24], scope[40], policy_id[80], route_status[100], thesis_rule[100], required_course_rule[120];
} DS_Policy;

typedef struct {
 int policy_index;
 char name[220], source_code[40], equivalent_code[40], validation[100];
} DS_Required;

typedef struct {
 int policy_index;
 char course_code[40], course_name[220], category[64], eligible[100];
 char general_requirement[64], advanced_requirement[64], curriculum_term[32];
 int recommended_year, recommended_term;
} DS_Curriculum;

typedef struct {
 int year, term;
 char canonical_code[40], source_codes[256], flag[80];
} DS_Offering;

typedef struct {
 char old_code[40], new_code[40], rule[80];
 int normalization_allowed;
} DS_Equivalence;


typedef struct {
 int policy_index;
 char option_id[16], path_group[100], must_complete[256], ordering[100], status[100];
} DS_Pathway;

typedef struct {
 int policy_index;
 char rule_id[100], rule_value[220], validation[100];
} DS_AdditionalRule;

typedef struct {
 int policy_index;
 char prefix[60], recognition_rule[160];
} DS_Recognition;

typedef struct { char code[40], name[256], subject_id[16]; } DS_SpecialAlias;

typedef struct {
 DS_Course *courses; size_t course_count;
 DS_SpecialAlias *special_aliases; size_t special_alias_count;
 DS_Policy *policies; size_t policy_count;
 DS_Required *required; size_t required_count;
 DS_Curriculum *curriculum; size_t curriculum_count;
 DS_Offering *offerings; size_t offering_count;
 DS_Equivalence *equivalences; size_t equivalence_count;
 DS_Pathway *pathways; size_t pathway_count;
 DS_AdditionalRule *additional_rules; size_t additional_rule_count;
 DS_Recognition *recognition; size_t recognition_count;
} DS_Dataset;

typedef struct {
 char student_id[80], transfer[24], program[24], scope[40], pathway_option[16];
 int module_priority[DS_MAX_MODULE_PREFERENCES]; /* ordered unique IDs 1..16, one or more */
 int module_priority_count;
 int remaining_major_half; /* user-entered NEW major credit target; independent of recorded completions */
 char metric_priority[5]; /* user-chosen permutation of RGTO, e.g. "GROT"; NUL terminated */
 int entry_year, current_grade, start_year, start_term, semester_count, max_credits_half; /* allows grade >=5; cohort selects curriculum */
} DS_Profile;

typedef struct {
 char course_code[40], name[220];
 int passed, general_education_only, earned_half, recognized_major_half, recognized_prof_half, recognized_design_half;
} DS_Completed;

typedef struct {
 DS_Profile profile;
 DS_Completed completed[DS_MAX_COMPLETED]; size_t completed_count;
 int policy_index;
 /* Same indices as dataset.courses. One means in selected source curriculum, not confirmed registrable. */
 unsigned char *in_curriculum;
 unsigned char *already_completed;
 int prior_major_half;   /* sum of explicitly recognized major credits */
 int prior_prof_half;    /* verified professional major credits */
 int prior_prof_unknown; /* true if completed major has no official professional credit recognition */
 int prior_credit_unknown; /* 1 means one or more recognition values are missing */
} DS_Context;

typedef struct { int course_index, semester_offset; } DS_PlanChoice;
typedef struct { DS_PlanChoice choices[DS_MAX_PLAN]; size_t count; } DS_Plan;
typedef struct {
 int errors, unknowns, warnings;
 int planned_half, total_major_half, required_missing;
} DS_Check;

int ds_find_course(const DS_Dataset *d,const char *code);
int ds_find_subject(const DS_Dataset *d,const char *subject_id); /* stable logical guide subject ID */
int ds_find_policy(const DS_Dataset *d,int entry_year,const char *transfer,const char *program,const char *scope);
int ds_canonical_equivalent(const DS_Dataset *d,const char *code,char *out,size_t cap); /* only general_equivalent + allowed; does NOT approve personal credit */
int ds_load(DS_Dataset *d,const char *source_dir,char *err,size_t cap);
void ds_free(DS_Dataset *d);
int ds_export(const DS_Dataset *d,const char *output_dir,char *err,size_t cap);
int ds_load_profile(const char *path,DS_Profile *p,char *err,size_t cap);
int ds_load_completed(const char *path,const char *student_id,DS_Context *ctx,char *err,size_t cap);
int ds_build_context(const DS_Dataset *d,DS_Context *ctx,char *err,size_t cap);
void ds_free_context(DS_Context *ctx);
int ds_export_context(const DS_Dataset *d,const DS_Context *ctx,const char *outdir,char *err,size_t cap);
#endif
