#include "exhaustive_oracle.h"
#include "plan_validation.h"
#include <stdlib.h>
#include <string.h>
#define ORACLE_MAX_CANDIDATES 10
#define ORACLE_MAX_NODES 10000000ULL
typedef struct {
 const DS_Dataset *d;const DS_Context *c;const LexData *m;
 int ix[ORACLE_MAX_CANDIDATES],n,term[16],has_best,blocked,limit,error;
 unsigned long long nodes;DS_Plan current,best;PlanHardCheck hard;LexScore score;
} Oracle;
static unsigned long long last_nodes;
unsigned long long oracle_nodes(void){return last_nodes;}
static void visit(Oracle *x,int at){
 if(x->limit||x->error)return;
 if(++x->nodes>ORACLE_MAX_NODES){x->limit=1;return;}
 if(at==x->n){
  PlanHardCheck hard;LexScore score;char err[256];
  PlanHardStatus hs=plan_validate_hard(x->d,x->c,&x->current,x->m,&hard);
  if(hs==PLAN_UNKNOWN_DATA){x->blocked=1;return;}
  if(hs!=PLAN_PASS)return;
  if(!lex_score_plan(x->d,x->c,&x->current,x->m,&score,err,sizeof err)){x->error=1;return;}
  int cmp=x->has_best?plan_compare_valid(&hard,&score,&x->hard,&x->score,x->c->profile.metric_priority):1;
  if(cmp==2){x->blocked=1;return;}
  if(cmp==1){x->has_best=1;x->best=x->current;x->hard=hard;x->score=score;}
  return;
 }
 /* All courses, even required ones, may be skipped here. The common hard
    checker rejects missing requirements at leaves, independently of the solvers. */
 visit(x,at+1);
 int ci=x->ix[at],credits=x->d->courses[ci].credits_half;
 for(int off=0;off<x->c->profile.semester_count;off++){
  if(!(x->m->offering_mask[ci]&(1u<<((x->c->profile.start_term-1+off)%2)))||
     x->term[off]+credits>x->c->profile.max_credits_half)continue;
  x->term[off]+=credits;
  x->current.choices[x->current.count++]=(DS_PlanChoice){ci,off};
  visit(x,at+1);
  x->current.count--;x->term[off]-=credits;
 }
}
TeamStatus oracle_run(const DS_Dataset *d,const DS_Context *c,const LexData *m,DS_Plan *out){
 Oracle x={0};x.d=d;x.c=c;x.m=m;out->count=0;last_nodes=0;
 if(c->profile.semester_count<1||c->profile.semester_count>16)return TEAM_INPUT_INCOMPLETE;
 for(size_t i=0;i<d->course_count;i++)if(c->in_curriculum[i]&&!c->already_completed[i]&&plan_course_allowed(d,c,m,(int)i)){
  if(x.n==ORACLE_MAX_CANDIDATES)return TEAM_RESOURCE_LIMIT;
  if(d->courses[i].credits_half<0)return TEAM_INPUT_INCOMPLETE;
  x.ix[x.n++]=(int)i;
 }
 visit(&x,0);last_nodes=x.nodes;
 if(x.error)return TEAM_INTERNAL_ERROR;
 if(x.limit)return TEAM_RESOURCE_LIMIT;
 if(x.blocked)return TEAM_INPUT_INCOMPLETE;
 if(!x.has_best)return TEAM_NO_SOLUTION;
 *out=x.best;return TEAM_OK;
}
