#ifndef COURSE_MODULE_OBJECTIVE_H
#define COURSE_MODULE_OBJECTIVE_H
#include "dataset.h"
#include <stddef.h>

/* PDF 10.1..10.4: system RGTO policy; comparison supports research permutations.
 R is an ordered vector of 1..16 user-selected module credit totals.
 G = satisfied / applicable direct+transitively inferred sequence pairs.
 T = MEAN absolute semester distance, minimized.
 O = MEAN normalized 2025/2026 offering section count for assigned term.
 Hard feasibility and credit excess are compared BEFORE RGTO. */

typedef struct { int year,from,to; char verification[96]; } LexEdge;
typedef struct { int year,to; char general_course_name[160]; char source[160]; } LexExternalEdge;
typedef struct { int policy,course,min_grade,max_grade,target_grade,target_term,exact_chart; } LexRecommendation;
typedef struct LexData {
 char module_name[DS_MODULE_COUNT+1][96];
 int *module_by_year_course; /* (entry_year-2025)*course_count + course */
 LexEdge *edges;size_t edge_count;
 LexExternalEdge *external_edges;size_t external_edge_count;
 LexRecommendation *recs;size_t rec_count;
 int *sections; /* course*4 + (year-2025)*2 + (term-1); exactly 2025/2026 */
 unsigned char *reach; /* (year-2025)*n*n + u*n + v: transitive closure */
 unsigned char *offering_mask; /* bit0=term1,bit1=term2 */
 size_t course_count;
 int module_link_count[2];
} LexData;
typedef struct {
 int module_priority_count;
 int module_credits_half[DS_MAX_MODULE_PREFERENCES];
 double G,T,O;
 int G_known,T_known,O_known;
 int G_links_satisfied,G_links_eligible;
 int T_covered_courses,T_required_courses;
 int O_covered_courses,O_required_courses;
} LexScore;
int lex_load(LexData *m,const DS_Dataset *d,const char *source_dir,const char *metrics_dir,char *error,size_t cap);
void lex_free(LexData *m);
int lex_module_for(const LexData *m,int entry_year,int course_index);
const char*lex_module_name(const LexData *m,int module_id);
int lex_score_plan(const DS_Dataset *d,const DS_Context *ctx,const DS_Plan *plan,const LexData *m,LexScore *out,char *error,size_t cap);
int lex_metric_priority_valid(const char *order);
/* 1=A wins; -1=B wins; 0=tie; 2=decisive metric unavailable/invalid. */
int lex_compare(const LexScore *a,const LexScore *b,const char *metric_priority);
void lex_print_priority_guide(const LexData *m,const DS_Profile *p);
void lex_print_score(const LexScore *score);
#endif
