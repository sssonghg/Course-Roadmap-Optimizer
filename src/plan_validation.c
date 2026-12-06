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

static unsigned horizon_mask(const DS_Context *c){
 unsigned mask=0;
 for(int o=0;o<c->profile.semester_count;o++)mask|=1u<<((c->profile.start_term-1+o)%2);
 return mask;
}
void plan_precheck(const DS_Dataset *d,const DS_Context *c,const LexData *m,PlanPrecheck *out){
 memset(out,0,sizeof *out);
 if(!d||!c||!m||!c->already_completed||!c->in_curriculum)return;
 out->semester_capacity_half=c->profile.semester_count*c->profile.max_credits_half;
 unsigned horizon=horizon_mask(c);
 for(size_t ci=0;ci<d->course_count;ci++){
  if(!c->in_curriculum[ci]||c->already_completed[ci]||!plan_course_allowed(d,c,m,(int)ci))continue;
  if(!(m->offering_mask[ci]&horizon))continue;
  int cr=d->courses[ci].credits_half;
  if(cr<0)out->unknown_credit_count++;
  else if(cr<=c->profile.max_credits_half)out->candidate_half+=cr;
 }
 if(c->profile.remaining_major_half>out->candidate_half&&!out->unknown_credit_count){
  out->shortfall_half=c->profile.remaining_major_half-out->candidate_half;
  out->obviously_infeasible=1;
  snprintf(out->explanation,sizeof out->explanation,"selected candidates lack enough known credits within the requested term types");
  snprintf(out->suggestion,sizeof out->suggestion,"Select additional modules or revise the requested semesters/credit cap.");
 }
 if(c->profile.remaining_major_half>out->semester_capacity_half){
  out->obviously_infeasible=1;
  snprintf(out->explanation,sizeof out->explanation,"remaining credits exceed semester_count * max_credits_per_semester");
  snprintf(out->suggestion,sizeof out->suggestion,"Increase semesters or the credit cap (up to 18); adding modules alone cannot fix capacity.");
 }
 const char *ids[]={"CSC2001","CSC2007","CSC2008","CSC2011","CSC4018",
                   !strcmp(c->profile.pathway_option,"A")?"CSC4019":"SPECIAL_RESEARCH"};
 int mandatory_credits=0;
 for(size_t i=0;i<sizeof ids/sizeof ids[0];i++){
  int ci=ds_find_course(d,ids[i]);
  if(ci<0)continue; /* missing metadata is not proof of infeasibility */
  if(c->already_completed[ci])continue;
  int cr=d->courses[ci].credits_half;
  if(cr>0)mandatory_credits+=cr;
  if(!c->in_curriculum[ci]||!(m->offering_mask[ci]&horizon)||cr>c->profile.max_credits_half){
   out->missing_mandatory_count++;out->obviously_infeasible=1;
   snprintf(out->explanation,sizeof out->explanation,"mandatory %s cannot fit requested terms/cap (opening mask=%u, start term=%d, semesters=%d)",ids[i],m->offering_mask[ci],c->profile.start_term,c->profile.semester_count);
   snprintf(out->suggestion,sizeof out->suggestion,"Revise start term, semester count or credit cap; the selected graduation route is preserved.");
  }
 }
 if(mandatory_credits>out->semester_capacity_half){
  out->obviously_infeasible=1;
  snprintf(out->explanation,sizeof out->explanation,"uncompleted mandatory credits exceed total term capacity");
  snprintf(out->suggestion,sizeof out->suggestion,"Increase semesters or the credit cap to accommodate all mandatory courses.");
 }
 if(!strcmp(c->profile.pathway_option,"B")){
  int research=ds_find_course(d,"SPECIAL_RESEARCH");
  if(research>=0&&!c->already_completed[research])out->unverified_research=1;
 }
 if(!strcmp(c->profile.pathway_option,"A")){
  int a=ds_find_course(d,"CSC4018"),b=ds_find_course(d,"CSC4019");
  if(a>=0&&b>=0){
   int possible=c->already_completed[a]&&c->already_completed[b];
   for(int x=-1;x<c->profile.semester_count;x++)for(int y=-1;y<c->profile.semester_count;y++){
    int ax=c->already_completed[a]?x==-1:x>=0&&(m->offering_mask[a]&(1u<<((c->profile.start_term-1+x)%2)));
    int by=c->already_completed[b]?y==-1:y>=0&&(m->offering_mask[b]&(1u<<((c->profile.start_term-1+y)%2)));
    if(ax&&by&&x<y)possible=1;
   }
   if(!possible){
    out->obviously_infeasible=1;
    snprintf(out->explanation,sizeof out->explanation,"route A has no opening-term assignment with capstone 1 before capstone 2");
    snprintf(out->suggestion,sizeof out->suggestion,"Revise the start term or semester count; semesters and graduation route are never changed automatically.");
   }
  }
 }
}
void plan_print_precheck(const PlanPrecheck *r){
 printf("PRECHECK: available candidate credits<=%.1f / term capacity<=%.1f / shortfall at least %.1f; %s\n",
 r->candidate_half/2.0,r->semester_capacity_half/2.0,r->shortfall_half/2.0,
 r->obviously_infeasible?"NECESSARY_CONDITION_FAIL":"NOT_PROVEN_INFEASIBLE");
 if(r->unknown_credit_count)puts("  Candidate credits include unknown data; credit shortage cannot be certified from known totals alone.");
 if(r->unverified_research)puts("  Research planning group: 1 credit, both terms historically offered; actual future DAI topic/seat must be confirmed before registration.");
 if(r->explanation[0])printf("  REASON: %s\n",r->explanation);
 if(r->suggestion[0])printf("  ACTION: %s\n",r->suggestion);
 puts("  Passing precheck does NOT prove that a full semester-assigned solution exists.");
}
void plan_print_choices(const DS_Dataset *d,const DS_Context *c,const DS_Plan *p){
 for(int off=0;off<c->profile.semester_count;off++){
  int term=(c->profile.start_term-1+off)%2+1;
  int year=c->profile.start_year+(c->profile.start_term-1+off)/2;
  for(size_t j=0;j<p->count;j++)if(p->choices[j].semester_offset==off){
   const DS_Course *x=&d->courses[p->choices[j].course_index];
   printf("  %d-%d: %s %s (%.1f credits)\n",year,term,x->id,x->name,x->credits_half/2.0);
  }
 }
}
void plan_make_provisional(const DS_Dataset *d,const DS_Context *c,const LexData *m,DS_Plan *p){
 *p=(DS_Plan){0};
 int *used=calloc(d->course_count,sizeof *used);
 int *term=calloc((size_t)c->profile.semester_count,sizeof *term);
 if(!used||!term){free(used);free(term);return;}
 const char *ids[]={"CSC2001","CSC2007","CSC2008","CSC2011","CSC4018",
                   !strcmp(c->profile.pathway_option,"A")?"CSC4019":"SPECIAL_RESEARCH"};
 int cap1=ds_find_course(d,"CSC4018"),cap2=ds_find_course(d,"CSC4019"),cap1off=-1,total=0;
 for(size_t z=0;z<6+d->course_count;z++){
  int ci=z<6?ds_find_course(d,ids[z]):(int)(z-6);
  if(ci<0||used[ci]||c->already_completed[ci]||!c->in_curriculum[ci]||!plan_course_allowed(d,c,m,ci))continue;
  if(z>=6&&total>=c->profile.remaining_major_half)break;
  int cr=d->courses[ci].credits_half;
  if(cr<0)continue;
  for(int off=0;off<c->profile.semester_count;off++){
   if(!strcmp(c->profile.pathway_option,"A")&&ci==cap2&&cap1>=0&&!c->already_completed[cap1]&&(cap1off<0||off<=cap1off))continue;
   if(!(m->offering_mask[ci]&(1u<<((c->profile.start_term-1+off)%2)))||term[off]+cr>c->profile.max_credits_half)continue;
   if(p->count==DS_MAX_PLAN)break;
   p->choices[p->count++]=(DS_PlanChoice){ci,off};used[ci]=1;term[off]+=cr;total+=cr;
   if(ci==cap1)cap1off=off;
   break;
  }
 }
 free(used);free(term);
}
