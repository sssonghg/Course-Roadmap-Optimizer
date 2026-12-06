#include "team_algorithms.h"
#include "plan_validation.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* 백트래킹 흐름
   1. 기이수 과목을 제외하고 미이수 필수과목과 선택 모듈 과목을 후보로 만든다.
   2. 후보마다 가능한 학기에 넣어 본다. 선택과목은 계획에서 빼는 경우도 본다.
   3. 완성된 계획을 공통 함수로 검증하고, 초과학점과 RGTO 순서로 최선안을 고른다.
   학점은 정수 반학점 단위로 기록한다. 예를 들어 3학점은 6이다. */

/* ds_load_profile()에서 허용하는 최대 계획 학기 수 */
#define BT_MAX_TERMS 16

/* 경로 A의 종합설계1·2에는 일반 필수과목과 달리 학기 순서도 적용한다. */
typedef enum { OPTIONAL, REQUIRED, CAPSTONE_1, CAPSTONE_2 } CourseRole;

/* offsets의 i번째 비트가 1이면 계획 시작 후 i번째 학기에 배정할 수 있다.
   remaining_max와 required_min은 이 후보부터 후보 배열 끝까지를 기준으로 한다.
   전자는 추가 가능 학점의 상한, 후자는 반드시 추가해야 할 확인된 필수 학점의 하한이다. */
typedef struct {
 int index, credits;
 unsigned offsets;
 CourseRole role;
 int remaining_max, required_min;
} Candidate;

/* current는 재귀가 공유하는 현재 배정 목록이다. 배정할 때 추가하고 호출에서
   돌아오면 이전 상태로 복원한다. best에는 지금까지 확보한 최선안의 복사본을 둔다. */
typedef struct {
 const DS_Dataset *dataset;
 const DS_Context *student;
 const LexData *metrics;
 Candidate *candidates;
 size_t count, required_count;
 int goal, cap, capacity;
 unsigned capstone_2_offsets;
 /* 학기별 확인된 학점 합계와 학점 미확정 과목 수를 따로 기록한다. */
 int term_credits[BT_MAX_TERMS], unknown_in_term[BT_MAX_TERMS];
 DS_Plan current, best;
 PlanHardCheck best_hard;
 LexScore best_score;
 /* 비교가 한 번이라도 막혔는지 기록해, 필요하면 최종 후보를 다시 검증한다. */
 int has_best, compare_blocked, verifying, verification_failed;
 /* 미확정 과목이 포함된 계획의 가능한 최소 총학점. 후보가 없으면 INT_MAX다. */
 int unknown_min_total, internal_error;
 unsigned long long states, pruned, valid_plans;
 size_t max_depth;
} Search;

/* 개설 이력의 1·2학기 비트를 계획 시작 학기 기준의 배정 가능 비트로 바꾼다.
   예를 들어 2학기에 시작하면 오프셋 0은 2학기, 오프셋 1은 다음 해 1학기다. */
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

 /* 필수 과목 코드 자체가 데이터에 없으면 해당 과목의 상태를 판단할 수 없다.
    경로 A에서 종합설계2만 기이수한 상태는 앞으로의 배정으로 순서를 충족할 수 없다. */
 for(size_t i=0;i<sizeof ids/sizeof ids[0];i++){
  required[i]=ds_find_course(d,ids[i]);
  if(required[i]<0)return TEAM_INPUT_INCOMPLETE;
 }
 if(route_a&&student->already_completed[required[5]]&&
    !student->already_completed[required[4]])return TEAM_NO_SOLUTION;

 /* 필수과목을 후보 배열 앞에 둔다. 기이수한 과목은 요건을 이미 충족했으므로
    넘어가고, 미이수 과목 중 계획 기간 내에 배정할 수 없는 과목이 있으면 해가 없다. */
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
 /* 공통 후보 기준을 통과한 과목을 넣되, 앞에서 넣은 필수과목은 중복 추가하지 않는다. */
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

 /* 후보 배열을 한 번 역순으로 훑어 각 재귀 위치에서 쓸 학점 상·하한을 미리 구한다.
    상한에서는 미확정 과목마다 학기 한도까지 가능하다고 넉넉히 잡는다.
    하한에는 이후 반드시 선택할 과목에서 이미 확인된 학점만 더한다. */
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

/* 모든 후보의 배정 여부가 결정된 뒤 호출한다. 학점이 미확정인 계획은 가능한
   총학점 범위만 기록하고, 학점이 확인된 계획은 공통 함수로 검증하고 평가한다. */
static void evaluate_plan(Search *s, int total, int unknown_slots, int unknown_capacity)
{
 if(total+unknown_capacity<s->goal)return;
 if(unknown_slots){
  /* 결측 학점을 0~학기 여유의 반학점 범위로 보면 가능한 최소 신규 학점을 얻는다. */
  int possible_min=total>s->goal?total:s->goal;
  if(possible_min<s->unknown_min_total)s->unknown_min_total=possible_min;
  return;
 }
 /* 재검증에서는 최선안과 동일한 배정을 건너뛴다. 자신과 비교해도 필요한
    지표가 비어 있으면 공통 비교 함수가 비교 불가를 반환할 수 있기 때문이다. */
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
 /* 공통 비교는 초과학점부터 보고, 같을 때 프로필에 지정된 순서로 RGTO를 본다.
    반환값은 1이면 현재 계획 우세, -1이면 저장된 최선안 우세, 0이면 동점,
    2이면 비교 불가다. 재검증에서는 현재 계획이 이기거나 비교 불가면 증명이 막힌다. */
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

/* at은 이번에 결정할 후보의 위치이며 재귀 깊이와 같다. total은 현재 배정된
   과목의 확인된 학점 합계다. capstone_1은 종합설계1의 배정 학기 오프셋이며
   아직 이 탐색에서 배정하지 않았으면 -1이다. 경로 A에서 종합설계1을 이미
   이수했다면 -1을 유지하므로 새 계획의 첫 학기부터 종합설계2를 배정할 수 있다.
   unknown_slots는 현재 배정에 포함된 미확정 과목 수, unknown_capacity는
   그런 과목이 있는 학기들의 잔여 학점 합계다. */
static void explore(Search *s, size_t at, int total, int capstone_1,
                    int unknown_slots, int unknown_capacity)
{
 s->states++;
 if(at>s->max_depth)s->max_depth=at;
 if(s->internal_error||s->verification_failed)return;
/* 성능 비교용 매크로는 아래의 학점 상·하한 가지치기만 끈다.
   개설 학기, 학기당 상한, 종합설계 순서 검사는 계속 적용한다. */
#ifndef COURSE_BT_DISABLE_CREDIT_BOUNDS
 /* 이미 배정한 학점과 남은 필수 학점은 이후 선택으로 줄어들지 않는다.
    잔여 필수과목까지 반영한 하한이 전체 수용량을 넘으면 배정 불가능하다.
    하한이 최선안의 총학점보다 크면 초과학점 기준에서 이길 수 없다.
    하한이 같으면 RGTO에서 더 나은 해가 나올 수 있으므로 계속 탐색한다. */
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
 /* 아직 선택할 수 있는 후보의 최대 학점과 이미 배정된 미확정 과목이
    채울 수 있는 여유까지 더해도 목표에 못 미치면 유효해가 없다. */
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
  /* 종합설계1을 이 학기에 넣었을 때 종합설계2를 넣을 수 있는 더 늦은 개설 학기가
     하나도 없으면 끝까지 탐색해도 순서를 만족시킬 수 없다. */
  if(credits>room||(c->role==CAPSTONE_1&&s->capstone_2_offsets&&
                    !(s->capstone_2_offsets>>(off+1)))){
   s->pruned++;
   continue;
  }
  /* 학기의 잔여 용량은 그 학기에 미확정 과목을 처음 넣을 때 한 번만 더한다.
     이미 그런 과목이 있는 학기에 학점이 확인된 과목을 넣으면 여유가 줄어든다. */
  int next_unknown_capacity=unknown_capacity;
  if(s->unknown_in_term[off])next_unknown_capacity-=credits;
  else if(c->credits<0)next_unknown_capacity+=room;
  /* 배정을 기록하고 다음 후보를 탐색한다. 돌아오면 목록 길이, 학기별 학점,
     미확정 과목 수를 복원한 뒤 같은 과목의 다음 배정 학기를 시도한다. */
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
 /* 이 분기는 학기 배정 없이 다음 후보로 넘어간다. 과목을 덜 듣거나 학기를
    비워 두는 계획도 여기서 탐색되며, 필수과목에는 이 분기를 만들지 않는다. */
 if(c->role==OPTIONAL)explore(s,at+1,total,capstone_1,unknown_slots,unknown_capacity);
}

/* 팀 러너가 호출하는 진입점이다. 확정한 최선안이 있을 때만 결과에 복사한다.
   TEAM_NO_SOLUTION은 유효한 계획이 없음을, TEAM_INPUT_INCOMPLETE는 입력이나
   결측 데이터로 판정할 수 없음을, TEAM_INTERNAL_ERROR는 실행 오류를 뜻한다. */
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

 /* 환경변수 COURSE_BT_STATS가 1이면 함수 실행시간과 탐색 통계를 표준 오류에 출력한다. */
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
 /* 모든 학기에서 한도까지 수강해도 학점 목표보다 작으면 탐색이 필요 없다. */
 if(search.goal<=search.capacity){
  search.candidates=calloc(d->course_count,sizeof *search.candidates);
  if(!search.candidates)status=TEAM_INTERNAL_ERROR;
  else status=prepare_candidates(&search);
  if(status==TEAM_OK){
   explore(&search,0,0,-1,0,0);
   /* 탐색 중 두 계획의 비교가 막혔어도, 이후 찾은 최선안은 두 계획을
      상위 지표에서 앞설 수 있다. 마지막 최선안으로 다시 대조해 본다.
      미확정 학점을 가진 계획이 최선안과 동등하거나 더 적은 학점으로 목표를
      충족할 가능성이 있으면, 최선안을 확정할 수 없어 재검증을 건너뛴다. */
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
 /* states와 pruned는 재검증 탐색도 포함한다. valid_evaluated는 첫 탐색에서
    검증·평가한 유효 계획 수이며, 가지치기 구간의 유효 계획까지 센 값은 아니다. */
 if(timed&&timespec_get(&ended,TIME_UTC)==TIME_UTC){
  double seconds=difftime(ended.tv_sec,started.tv_sec)+(ended.tv_nsec-started.tv_nsec)/1e9;
  fprintf(stderr,"BACKTRACKING status=%d exhausted=%d seconds=%.6f candidates=%zu states=%llu "
          "pruned=%llu valid_evaluated=%llu max_depth=%zu\n",(int)status,exhausted,seconds,
          search.count,search.states,search.pruned,search.valid_plans,search.max_depth);
 }
 return status;
}
