#include "plan_validation.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
static void fail(PlanHardCheck *x,const char *why){x->fail_count++;if(!x->first_fail[0])snprintf(x->first_fail,sizeof x->first_fail,"%s",why);}
static void unknown(PlanHardCheck *x,const char *why){x->unknown_count++;if(!x->first_unknown[0])snprintf(x->first_unknown,sizeof x->first_unknown,"%s",why);}
static int exists(const DS_Context *ctx,const int *when,int idx){return idx>=0&&(ctx->already_completed[idx]||when[idx]!=INT_MIN);}
int plan_course_allowed(const DS_Dataset *d,const DS_Context *ctx,const LexData *m,int ci){
 const char *id=d->courses[ci].id;
 const char *required[]={"CSC2001","CSC2007","CSC2008","CSC2011"};
 for(int i=0;i<4;i++)if(!strcmp(id,required[i]))return 1;
 if(!strcmp(id,"CSC4018"))return 1;
 if(!strcmp(id,"CSC4019"))return !strcmp(ctx->profile.pathway_option,"A");
 if(!strcmp(id,"SPECIAL_RESEARCH"))return !strcmp(ctx->profile.pathway_option,"B");
 int module=lex_module_for(m,ctx->profile.entry_year,ci);
 for(int i=0;i<ctx->profile.module_priority_count;i++)if(ctx->profile.module_priority[i]==module&&module)return 1;
 return 0;
}
const char *plan_hard_status_name(PlanHardStatus s){return s==PLAN_PASS?"PASS":s==PLAN_FAIL?"FAIL":"UNKNOWN_DATA";}
PlanHardStatus plan_validate_hard(const DS_Dataset *d,const DS_Context *c,const DS_Plan *p,const LexData *m,PlanHardCheck *r){
 memset(r,0,sizeof *r);r->status=PLAN_UNKNOWN_DATA;
 if(!d||!c||!p||!m||!c->in_curriculum||!c->already_completed||c->policy_index<0||
 (size_t)c->policy_index>=d->policy_count||p->count>DS_MAX_PLAN||m->course_count!=d->course_count||
 c->profile.remaining_major_half<0||c->profile.semester_count<1||c->profile.max_credits_half<1||c->profile.max_credits_half>36||
 strcmp(c->profile.program,"general")){
  fail(r,"invalid input, major goal, or unsupported program (PDF general curriculum only)");r->status=PLAN_FAIL;return r->status;
 }
 int *when=malloc(d->course_count*sizeof(int));int *byterm=calloc((size_t)c->profile.semester_count,sizeof(int));
 if(!when||!byterm){free(when);free(byterm);unknown(r,"out of memory");return r->status;}
 for(size_t i=0;i<d->course_count;i++)when[i]=INT_MIN;
 r->required_min_half=c->profile.remaining_major_half;
 for(size_t i=0;i<p->count;i++){
  int ci=p->choices[i].course_index,off=p->choices[i].semester_offset;
  if(ci<0||(size_t)ci>=d->course_count||off<0||off>=c->profile.semester_count){fail(r,"invalid course index or term offset");continue;}
  if(!c->in_curriculum[ci])fail(r,"course outside active 2025/2026 general curriculum");
  if(c->already_completed[ci]||when[ci]!=INT_MIN)fail(r,"retaken or duplicate planned course");
  when[ci]=off;
  if(!plan_course_allowed(d,c,m,ci)){r->selection_failures++;fail(r,"course outside chosen modules and required subjects (PDF H8)");}
  int cr=d->courses[ci].credits_half;
  if(cr<0){unknown(r,"planned course credit unknown");continue;}
  r->planned_half+=cr;byterm[off]+=cr;
  int term=(c->profile.start_term-1+off)%2+1;
  if(!(m->offering_mask[ci]&(1u<<(term-1)))){
   r->offering_failures++;fail(r,"course scheduled in unobserved 2025/2026 opening term (PDF H9)");
  }
 }
 for(int i=0;i<c->profile.semester_count;i++)if(byterm[i]>c->profile.max_credits_half){r->term_limit_failures++;fail(r,"semester exceeds user-specified major credit maximum");}
 if(r->planned_half<c->profile.remaining_major_half)fail(r,"NEW credits below user-entered remaining major goal (PDF H1)");
 r->excess_half=r->planned_half>c->profile.remaining_major_half?r->planned_half-c->profile.remaining_major_half:0;
 const char *core[]={"CSC2001","CSC2007","CSC2008","CSC2011"};
 for(int i=0;i<4;i++){
  int ix=ds_find_course(d,core[i]);if(!exists(c,when,ix)){r->required_missing++;fail(r,"one or more of four PDF core courses missing (H2)");}
 }
 int cap1=ds_find_course(d,"CSC4018"),cap2=ds_find_course(d,"CSC4019"),research=ds_find_course(d,"SPECIAL_RESEARCH");
 if(!exists(c,when,cap1))fail(r,"graduation route requires capstone 1 (H3)");
 if(!strcmp(c->profile.pathway_option,"A")){
  if(!exists(c,when,cap2))fail(r,"route A requires capstone 2 (H3)");
  if(cap1>=0&&cap2>=0&&when[cap1]!=INT_MIN&&when[cap2]!=INT_MIN&&when[cap1]>=when[cap2])fail(r,"capstone 1 must precede capstone 2 in separate terms (H4)");
  if(cap1>=0&&cap2>=0&&when[cap1]!=INT_MIN&&c->already_completed[cap2])fail(r,"capstone 2 already completed before planned capstone 1");
 }else if(!strcmp(c->profile.pathway_option,"B")){
  if(!exists(c,when,research))fail(r,"route B requires one 1-credit DAI research course (H3)");
 }else fail(r,"graduation path must be A or B");
 /* PDF deliberately excludes advanced professional/design ratio and whole-university checks. */
 free(when);free(byterm);
 r->status=r->fail_count?PLAN_FAIL:r->unknown_count?PLAN_UNKNOWN_DATA:PLAN_PASS;
 return r->status;
}
void plan_print_hard(const PlanHardCheck *r){
 printf("HARD %s: new credits=%.1f / remaining=%.1f, excess=%.1f, fail=%d, unknown=%d, term=%d, selection=%d, offering=%d\n",
  plan_hard_status_name(r->status),r->planned_half/2.0,r->required_min_half/2.0,r->excess_half/2.0,
  r->fail_count,r->unknown_count,r->term_limit_failures,r->selection_failures,r->offering_failures);
 if(r->first_fail[0])printf("  FIRST FAIL: %s\n",r->first_fail);
 if(r->first_unknown[0])printf("  FIRST UNKNOWN: %s\n",r->first_unknown);
}
int plan_compare_valid(const PlanHardCheck *a_hard,const LexScore *a,
                       const PlanHardCheck *b_hard,const LexScore *b,const char *priority){
 if(!a_hard||!b_hard||!a||!b||a_hard->status!=PLAN_PASS||b_hard->status!=PLAN_PASS)return 2;
 if(a_hard->excess_half<b_hard->excess_half)return 1;
 if(a_hard->excess_half>b_hard->excess_half)return -1;
 return lex_compare(a,b,priority);
}

void plan_precheck(const DS_Dataset *d,const DS_Context *c,const LexData *m,PlanPrecheck *out){
 memset(out,0,sizeof *out);
 if(!d||!c||!m||!c->already_completed)return;
 out->semester_capacity_half=c->profile.semester_count*c->profile.max_credits_half;
 for(size_t ci=0;ci<d->course_count;ci++){
  if(!c->in_curriculum[ci]||c->already_completed[ci]||
     !plan_course_allowed(d,c,m,(int)ci))continue;
  if(!m->offering_mask[ci]){
   continue;
  }
  if(d->courses[ci].credits_half>0)out->candidate_half+=d->courses[ci].credits_half;
 }
 if(c->profile.remaining_major_half>out->candidate_half){
  out->shortfall_half=c->profile.remaining_major_half-out->candidate_half;
  out->obviously_infeasible=1;snprintf(out->explanation,sizeof out->explanation,"selected module + mandatory offerings lack enough credits");
 }
 if(!strcmp(c->profile.pathway_option,"B")){int research=ds_find_course(d,"SPECIAL_RESEARCH");if(research>=0&&!c->already_completed[research])out->unverified_research=1;}
 if(c->profile.remaining_major_half>out->semester_capacity_half){
  out->obviously_infeasible=1;
  snprintf(out->explanation,sizeof out->explanation,"remaining credits exceed semester_count * max_credits_per_semester");
 }
 if(!strcmp(c->profile.pathway_option,"A")){
  int a=ds_find_course(d,"CSC4018"),b=ds_find_course(d,"CSC4019");
  if(a>=0&&b>=0&&!c->already_completed[a]&&!c->already_completed[b]&&c->profile.semester_count<2){
   out->obviously_infeasible=1;snprintf(out->explanation,sizeof out->explanation,"route A needs at least two terms if both capstones are missing");
  }
 }
}
void plan_print_precheck(const PlanPrecheck *r){
 printf("PRECHECK: available candidate credits<=%.1f / term capacity<=%.1f / shortfall at least %.1f; %s\n",
 r->candidate_half/2.0,r->semester_capacity_half/2.0,r->shortfall_half/2.0,
 r->obviously_infeasible?"NECESSARY_CONDITION_FAIL":"NOT_PROVEN_INFEASIBLE");
 if(r->unverified_research)puts("  Research planning group: 1 credit, both terms historically offered; actual future DAI topic/seat must be confirmed before registration.");
 if(r->explanation[0])printf("  REASON: %s\n",r->explanation);
 puts("  Passing precheck does NOT prove that a full semester-assigned solution exists.");
}
