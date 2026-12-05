#include "team_algorithms.h"
#include "plan_validation.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ds_load_profile()에서 허용하는 최대 계획 학기 수 */
#define BT_MAX_TERMS 16

typedef enum { OPTIONAL, REQUIRED, CAPSTONE_1, CAPSTONE_2 } CourseRole;

typedef struct {
 int index, credits;
 unsigned offsets;
 CourseRole role;
 int remaining_max, required_min;
} Candidate;

typedef struct {
 const DS_Dataset *dataset;
 const DS_Context *student;
 const LexData *metrics;
 Candidate *candidates;
 size_t count, required_count;
 int goal, cap, capacity;
 unsigned capstone_2_offsets;
 int term_credits[BT_MAX_TERMS], unknown_in_term[BT_MAX_TERMS];
 DS_Plan current, best;
 PlanHardCheck best_hard;
 LexScore best_score;
 int has_best, compare_blocked, verifying, verification_failed;
 int unknown_min_total, internal_error;
 unsigned long long states, pruned, valid_plans;
 size_t max_depth;
} Search;

static unsigned available_offsets(const Search *s, int index)
{
 unsigned offsets=0;
 const DS_Profile *p=&s->student->profile;
 for(int off=0;off<p->semester_count;off++){
  int term=(p->start_term-1+off)%2;
  if(s->metrics->offering_mask[index]&(1u<<term))offsets|=1u<<off;
 }
 return offsets;
}

static TeamStatus prepare_candidates(Search *s)
{
 const DS_Dataset *d=s->dataset;
 const DS_Context *student=s->student;
 const LexData *m=s->metrics;
 const DS_Profile *p=&student->profile;
 int route_a=!strcmp(p->pathway_option,"A");
 /* 공통 하드 검증의 필수 목록. 배정할 종합설계1은 종합설계2보다 먼저 탐색한다. */
 const char *ids[]={"CSC2001","CSC2007","CSC2008","CSC2011",
                    "CSC4018",route_a?"CSC4019":"SPECIAL_RESEARCH"};
 int required[sizeof ids/sizeof ids[0]];
 int has_unknown_credit=0;

 for(size_t i=0;i<sizeof ids/sizeof ids[0];i++){
  required[i]=ds_find_course(d,ids[i]);
  if(required[i]<0)return TEAM_INPUT_INCOMPLETE;
 }
 if(route_a&&student->already_completed[required[5]]&&
    !student->already_completed[required[4]])return TEAM_NO_SOLUTION;

 for(size_t i=0;i<sizeof ids/sizeof ids[0];i++){
  int ci=required[i];
  if(student->already_completed[ci])continue;
  unsigned offsets=available_offsets(s,ci);
  int credits=d->courses[ci].credits_half;
  if(!student->in_curriculum[ci]||!plan_course_allowed(d,student,m,ci)||
     !offsets||credits>s->cap)return TEAM_NO_SOLUTION;
  CourseRole role=REQUIRED;
  if(route_a&&i==4)role=CAPSTONE_1;
  if(route_a&&i==5){
   role=CAPSTONE_2;
   s->capstone_2_offsets=offsets;
  }
  s->candidates[s->count++]=(Candidate){ci,credits,offsets,role,0,0};
  if(credits<0)has_unknown_credit=1;
 }
 s->required_count=s->count;
 for(size_t ci=0;ci<d->course_count;ci++){
  if(!student->in_curriculum[ci]||student->already_completed[ci]||
     !plan_course_allowed(d,student,m,(int)ci))continue;
  size_t j=0;
  while(j<s->required_count&&s->candidates[j].index!=(int)ci)j++;
  if(j<s->required_count)continue;
  int credits=d->courses[ci].credits_half;
  unsigned offsets=available_offsets(s,(int)ci);
  if(!offsets||credits>s->cap)continue;
  s->candidates[s->count++]=(Candidate){(int)ci,credits,offsets,OPTIONAL,0,0};
  if(credits<0)has_unknown_credit=1;
 }
 PlanPrecheck pre;
 plan_precheck(d,student,m,&pre);
 /* 사전 검사는 미확정 학점을 0으로 합산하므로 그 경우 후보 학점 부족 판정을 쓰지 않는다. */
 if(!has_unknown_credit&&pre.obviously_infeasible)return TEAM_NO_SOLUTION;

 int remaining_max=0, required_min=0;
 for(size_t i=s->count;i>0;i--){
  Candidate *c=&s->candidates[i-1];
  remaining_max+=c->credits<0?s->cap:c->credits;
  if(remaining_max>s->capacity)remaining_max=s->capacity;
  if(c->role!=OPTIONAL&&c->credits>0)required_min+=c->credits;
  c->remaining_max=remaining_max;
  c->required_min=required_min;
 }
 return TEAM_OK;
}

static void evaluate_plan(Search *s, int total, int unknown_slots, int unknown_capacity)
{
 if(total+unknown_capacity<s->goal)return;
 if(unknown_slots){
  /* 결측 학점을 0~학기 여유의 반학점 범위로 보면 가능한 최소 신규 학점을 얻는다. */
  int possible_min=total>s->goal?total:s->goal;
  if(possible_min<s->unknown_min_total)s->unknown_min_total=possible_min;
  return;
 }
 if(s->verifying&&s->current.count==s->best.count){
  size_t i=0;
  while(i<s->current.count&&
        s->current.choices[i].course_index==s->best.choices[i].course_index&&
        s->current.choices[i].semester_offset==s->best.choices[i].semester_offset)i++;
  if(i==s->current.count)return;
 }
 PlanHardCheck hard;
 LexScore score;
 char error[256];
 if(plan_validate_hard(s->dataset,s->student,&s->current,s->metrics,&hard)!=PLAN_PASS||
    !lex_score_plan(s->dataset,s->student,&s->current,s->metrics,&score,error,sizeof error)){
  s->internal_error=1;
  return;
 }
 if(!s->verifying)s->valid_plans++;
 int cmp=s->has_best?plan_compare_valid(&hard,&score,&s->best_hard,&s->best_score,
                                       s->student->profile.metric_priority):1;
 if(s->verifying){
  if(cmp==2||cmp==1)s->verification_failed=1;
 }else if(cmp==2){
  s->compare_blocked=1;
 }else if(cmp==1){
  s->has_best=1;
  s->best=s->current;
  s->best_hard=hard;
  s->best_score=score;
 }
 /* 완전 동점이면 동일 입력에서 항상 먼저 발견한 계획을 유지한다. */
}

static void explore(Search *s, size_t at, int total, int capstone_1,
                    int unknown_slots, int unknown_capacity)
{
 s->states++;
 if(at>s->max_depth)s->max_depth=at;
 if(s->internal_error||s->verification_failed)return;
#ifndef COURSE_BT_DISABLE_CREDIT_BOUNDS
 /* 이미 배정한 학점과 남은 필수 학점은 이후 선택으로 줄어들지 않는다. */
 int lower=total+(at<s->count?s->candidates[at].required_min:0);
 if(lower>s->capacity||(s->has_best&&lower>s->best_hard.planned_half)){
  s->pruned++;
  return;
 }
#endif
 if(at==s->count){
  evaluate_plan(s,total,unknown_slots,unknown_capacity);
  return;
 }

 const Candidate *c=&s->candidates[at];
#ifndef COURSE_BT_DISABLE_CREDIT_BOUNDS
 /* 아직 선택할 수 있는 후보의 학점을 모두 더해도 목표에 못 미치면 유효해가 없다. */
 int upper=total+unknown_capacity+c->remaining_max;
 if(upper<s->goal){
  s->pruned++;
  return;
 }
#endif

 int credits=c->credits<0?0:c->credits;
 int first=c->role==CAPSTONE_2?capstone_1+1:0;
 int semesters=s->student->profile.semester_count;
 /* 과목마다 한 학기에 배정하거나(선택 과목이면) 건너뛴다.
    모든 학기의 여유를 함께 유지하므로 앞 학기의 배정도 되돌릴 수 있다. */
 for(int off=first;off<semesters&&s->current.count<DS_MAX_PLAN;off++){
  if(!(c->offsets&(1u<<off)))continue;
  int room=s->cap-s->term_credits[off];
  if(credits>room||(c->role==CAPSTONE_1&&s->capstone_2_offsets&&
                    !(s->capstone_2_offsets>>(off+1)))){
   s->pruned++;
   continue;
  }
  int next_unknown_capacity=unknown_capacity;
  if(s->unknown_in_term[off])next_unknown_capacity-=credits;
  else if(c->credits<0)next_unknown_capacity+=room;
  if(c->credits<0)s->unknown_in_term[off]++;
  s->term_credits[off]+=credits;
  s->current.choices[s->current.count++]=(DS_PlanChoice){c->index,off};
  explore(s,at+1,total+credits,c->role==CAPSTONE_1?off:capstone_1,
          unknown_slots+(c->credits<0),next_unknown_capacity);
  s->current.count--;
  s->term_credits[off]-=credits;
  if(c->credits<0)s->unknown_in_term[off]--;
  if(s->internal_error||s->verification_failed)return;
 }
 if(c->role==OPTIONAL)explore(s,at+1,total,capstone_1,unknown_slots,unknown_capacity);
}

TeamStatus team_run_backtracking(const DS_Dataset *d, const DS_Context *s,
                                 const LexData *m, DS_Plan *r)
{
 if(!r)return TEAM_INTERNAL_ERROR;
 r->count=0;
 if(!d||!s||!m||!d->courses||!s->in_curriculum||!s->already_completed||
    !m->offering_mask||!m->module_by_year_course||!m->sections||!m->reach||
    (m->rec_count&&!m->recs)||(m->external_edge_count&&!m->external_edges)||
    !d->course_count||d->course_count>=INT_MAX||m->course_count!=d->course_count||
    s->policy_index<0||(size_t)s->policy_index>=d->policy_count)return TEAM_INPUT_INCOMPLETE;
 const DS_Profile *p=&s->profile;
 if(p->entry_year<2025||p->entry_year>2026||strcmp(p->program,"general")||
    (strcmp(p->pathway_option,"A")&&strcmp(p->pathway_option,"B"))||
    p->start_term<1||p->start_term>2||p->semester_count<1||
    p->semester_count>BT_MAX_TERMS||p->max_credits_half<1||p->max_credits_half>36||
    p->remaining_major_half<0||p->module_priority_count<1||
    p->module_priority_count>DS_MAX_MODULE_PREFERENCES||
    p->metric_priority[4]!='\0'||!lex_metric_priority_valid(p->metric_priority))
  return TEAM_INPUT_INCOMPLETE;

 const char *stats=getenv("COURSE_BT_STATS");
 struct timespec started={0}, ended={0};
 int timed=stats&&!strcmp(stats,"1")&&timespec_get(&started,TIME_UTC)==TIME_UTC;
 Search search={0};
 search.dataset=d;
 search.student=s;
 search.metrics=m;
 search.goal=p->remaining_major_half;
 search.cap=p->max_credits_half;
 search.capacity=p->semester_count*search.cap;
 search.unknown_min_total=INT_MAX;

 TeamStatus status=TEAM_NO_SOLUTION;
 int exhausted=1;
 if(search.goal<=search.capacity){
  search.candidates=calloc(d->course_count,sizeof *search.candidates);
  if(!search.candidates)status=TEAM_INTERNAL_ERROR;
  else status=prepare_candidates(&search);
  if(status==TEAM_OK){
   explore(&search,0,0,-1,0,0);
   /* 비교 불가였던 기존 해도 나중에 찾은 해의 상위 지표로 이길 수 있다.
      그런 경우 최종 후보를 다시 대조해 비교 불가가 남아 있는지 확인한다. */
   if(search.compare_blocked&&!search.internal_error&&
      search.unknown_min_total>search.best_hard.planned_half){
    search.verifying=1;
    explore(&search,0,0,-1,0,0);
   }
   if(search.internal_error)status=TEAM_INTERNAL_ERROR;
   else if(search.verification_failed||
           (search.unknown_min_total!=INT_MAX&&(!search.has_best||
            search.unknown_min_total<=search.best_hard.planned_half)))status=TEAM_INPUT_INCOMPLETE;
   else if(!search.has_best)status=TEAM_NO_SOLUTION;
   else *r=search.best;
  }else if(status!=TEAM_NO_SOLUTION)exhausted=0;
 }
 if(status==TEAM_INTERNAL_ERROR)exhausted=0;
 free(search.candidates);
 if(timed&&timespec_get(&ended,TIME_UTC)==TIME_UTC){
  double seconds=difftime(ended.tv_sec,started.tv_sec)+(ended.tv_nsec-started.tv_nsec)/1e9;
  fprintf(stderr,"BACKTRACKING status=%d exhausted=%d seconds=%.6f candidates=%zu states=%llu "
          "pruned=%llu valid_evaluated=%llu max_depth=%zu\n",(int)status,exhausted,seconds,
          search.count,search.states,search.pruned,search.valid_plans,search.max_depth);
 }
 return status;
}
