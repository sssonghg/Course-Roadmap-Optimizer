#include "team_algorithms.h"
#include "plan_validation.h"
#include <stdio.h>
#include <string.h>
typedef TeamStatus(*Algo)(const DS_Dataset*,const DS_Context*,const LexData*,DS_Plan*);
static int run_one(const char*label,Algo fn,const DS_Dataset*d,const DS_Context*c,const LexData*m,LexScore*out,PlanHardCheck*hard_out,int*present){
 DS_Plan p={0};TeamStatus t=fn(d,c,m,&p);printf("%s: status=%d, plan choices=%zu\n",label,(int)t,p.count);
 if(t==TEAM_NOT_IMPLEMENTED){printf("  Team implementation still pending.\n");return 0;}
 if(t!=TEAM_OK){
  if(t==TEAM_RESOURCE_LIMIT)puts("  RESOURCE_LIMIT: optimality/feasibility not determined.");
  else if(t==TEAM_INPUT_INCOMPLETE)puts("  INPUT_INCOMPLETE: supply missing data before drawing conclusions.");
  else if(t==TEAM_NO_SOLUTION)puts(fn==team_run_greedy?
   "  SEARCH_FAILED: Greedy failure does not prove infeasibility.":
   "  NO_SOLUTION: exhaustive solver completed without a valid plan for these inputs.");
  else puts("  INTERNAL_ERROR: no feasibility conclusion.");
  DS_Plan partial;plan_make_provisional(d,c,m,&partial);
  puts("  PROVISIONAL ONLY: first-fit partial plan; not a certified final roadmap.");
  plan_print_choices(d,c,&partial);PlanHardCheck partial_hard;
  plan_validate_hard(d,c,&partial,m,&partial_hard);plan_print_hard(&partial_hard);
  int shortfall=c->profile.remaining_major_half-partial_hard.planned_half;
  printf("  Remaining credit shortfall=%.1f, missing core=%d\n",shortfall>0?shortfall/2.0:0,partial_hard.required_missing);
  const char *required[]={"CSC2001","CSC2007","CSC2008","CSC2011","CSC4018",
    !strcmp(c->profile.pathway_option,"A")?"CSC4019":"SPECIAL_RESEARCH"};
  for(int z=0;z<6;z++){
   int ci=ds_find_course(d,required[z]),found=ci>=0&&c->already_completed[ci];
   for(size_t j=0;j<partial.count;j++)if(partial.choices[j].course_index==ci)found=1;
   if(!found)printf("  Missing %s: %s\n",z<4?"core":"graduation-route course",required[z]);
  }
  PlanPrecheck pre;plan_precheck(d,c,m,&pre);plan_print_precheck(&pre);
  if(!pre.obviously_infeasible)puts("  ACTION: review required course openings/capacity, or try an exact solver when Greedy fails.");
  return t==TEAM_INTERNAL_ERROR?1:0;
 }
 plan_print_choices(d,c,&p);
 PlanHardStatus hs=plan_validate_hard(d,c,&p,m,hard_out);plan_print_hard(hard_out);
 char err[256]={0};if(!lex_score_plan(d,c,&p,m,out,err,sizeof err)){fprintf(stderr,"scoring failed: %s\n",err);return 1;}
 lex_print_score(out);
 if(hs==PLAN_PASS){*present=1;puts("  VALID PLAN: available for lexicographic comparison");}
 else puts("  Not eligible for official comparison (FAIL or UNKNOWN_DATA)");
 return 0;
}
int main(int argc,char**argv){
 const char*source=argc>1?argv[1]:"data/source";
 const char*profile=argc>2?argv[2]:"data/examples/student_profile_demo_FAKE.csv";
 const char*completed=argc>3?argv[3]:"data/examples/completed_courses_demo_FAKE.csv";
 const char*metrics=argc>4?argv[4]:"data/metrics";
 char err[1024]={0};DS_Dataset d;DS_Context c={0};LexData m={0};
 if(!ds_load(&d,source,err,sizeof err)){fprintf(stderr,"dataset error: %s\n",err);return 1;}
 if(!ds_load_profile(profile,&c.profile,err,sizeof err)||!ds_load_completed(completed,c.profile.student_id,&c,err,sizeof err)||!ds_build_context(&d,&c,err,sizeof err)){
  fprintf(stderr,"student error: %s\n",err);ds_free_context(&c);ds_free(&d);return 2;
 }
 if(!lex_load(&m,&d,source,metrics,err,sizeof err)){fprintf(stderr,"module/metrics error: %s\n",err);ds_free_context(&c);ds_free(&d);return 3;}
 printf("student=%s cohort=%d grade=%d modules=%d remaining=%.1f credits/term=%.1f\n",c.profile.student_id,c.profile.entry_year,c.profile.current_grade,c.profile.module_priority_count,c.profile.remaining_major_half/2.0,c.profile.max_credits_half/2.0);
 lex_print_priority_guide(&m,&c.profile);
 PlanPrecheck pre;plan_precheck(&d,&c,&m,&pre);plan_print_precheck(&pre);
 LexScore scores[3];PlanHardCheck hard[3]={0};int present[3]={0};int bad=0;
 bad+=run_one("Greedy",team_run_greedy,&d,&c,&m,&scores[0],&hard[0],&present[0]);
 bad+=run_one("DP",team_run_dp,&d,&c,&m,&scores[1],&hard[1],&present[1]);
 bad+=run_one("Backtracking",team_run_backtracking,&d,&c,&m,&scores[2],&hard[2],&present[2]);
 const char*names[]={"Greedy","DP","Backtracking"};
 for(int a=0;a<3;a++)for(int b=a+1;b<3;b++)if(present[a]&&present[b]){
  int cmp=plan_compare_valid(&hard[a],&scores[a],&hard[b],&scores[b],c.profile.metric_priority);printf("COMPARE %s vs %s: %s\n",names[a],names[b],cmp==2?"UNKNOWN_DATA":cmp==0?"TIE":cmp>0?names[a]:names[b]);
 }
 puts("NOTE: academic graduation check scope=MAJOR_ONLY; institutional certification not provided.");
 lex_free(&m);ds_free_context(&c);ds_free(&d);return bad?4:0;
}
