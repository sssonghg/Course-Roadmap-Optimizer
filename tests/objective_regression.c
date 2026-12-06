#include "plan_validation.h"
#include "objective_policy.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void score(const DS_Dataset *d,const DS_Context *c,const LexData *m,const DS_Plan *p,LexScore *s){
 char err[256];assert(lex_score_plan(d,c,p,m,s,err,sizeof err));
}
int main(void){
 DS_Dataset d={0};DS_Context c={0};LexData m={0};char err[512]={0};
 assert(ds_load(&d,"data/source",err,sizeof err));
 assert(ds_load_profile("data/examples/student_profile_demo_FAKE.csv",&c.profile,err,sizeof err));
 assert(!strcmp(c.profile.metric_priority,ROADMAP_METRIC_PRIORITY));
 assert(ds_build_context(&d,&c,err,sizeof err));
 assert(lex_load(&m,&d,"data/source","data/metrics",err,sizeof err));
 const char *codes[]={"CSC2001","CSC2007","CSC2011","CSC4018","CSC2008","CSC4012","CSC4005","CSC4019"};
 int offsets[]={0,0,0,0,1,1,1,3};DS_Plan p={0};PlanHardCheck hard;
 for(int i=0;i<8;i++)p.choices[p.count++]=(DS_PlanChoice){ds_find_course(&d,codes[i]),offsets[i]};
 assert(plan_validate_hard(&d,&c,&p,&m,&hard)==PLAN_PASS);
 DS_Plan bad=p;bad.choices[bad.count++]=bad.choices[0];
 assert(plan_validate_hard(&d,&c,&bad,&m,&hard)==PLAN_FAIL); /* H6 duplicate */
 bad=p;bad.choices[0].semester_offset=c.profile.semester_count;
 assert(plan_validate_hard(&d,&c,&bad,&m,&hard)==PLAN_FAIL); /* H7 horizon */
 c.profile.remaining_major_half=0;DS_Plan empty={0};
 assert(plan_validate_hard(&d,&c,&empty,&m,&hard)==PLAN_FAIL); /* zero credits != no requirements */
 for(int i=0;i<6;i++){
  const char *req[]={"CSC2001","CSC2007","CSC2008","CSC2011","CSC4018","CSC4019"};
  c.already_completed[ds_find_course(&d,req[i])]=1;
 }
 assert(plan_validate_hard(&d,&c,&empty,&m,&hard)==PLAN_PASS);
 LexScore result;score(&d,&c,&m,&empty,&result);
 assert(result.G==0&&result.G_links_eligible==0&&result.T==0&&result.O==0);
 assert(result.G_known&&result.T_known&&result.O_known);
 memset(c.already_completed,0,d.course_count);
 int a=ds_find_course(&d,"CSC2001"),b=ds_find_course(&d,"CSC2007"),z=ds_find_course(&d,"CSC2008");
 /* Synthetic opening regression: the real mandatory catalog opens in both terms.
    Do not mislabel a historically feasible capstone case as infeasible. */
 DS_Profile saved_profile=c.profile;unsigned char saved_opening=m.offering_mask[a];
 c.profile.start_term=2;c.profile.semester_count=1;m.offering_mask[a]=1;
 PlanPrecheck synthetic_pre;plan_precheck(&d,&c,&m,&synthetic_pre);
 assert(synthetic_pre.obviously_infeasible&&synthetic_pre.missing_mandatory_count>0);
 c.profile=saved_profile;m.offering_mask[a]=saved_opening;
 memset(m.reach,0,2*d.course_count*d.course_count);
 m.reach[(size_t)a*d.course_count+b]=1;
 m.reach[(size_t)b*d.course_count+z]=1;
 m.reach[(size_t)a*d.course_count+z]=1;
 DS_Plan chain={.count=3,.choices={{a,0},{b,1},{z,2}}};
 score(&d,&c,&m,&chain,&result);assert(result.G==1&&result.G_links_eligible==3);
 chain.choices[1].semester_offset=0;chain.choices[2].semester_offset=1;
 score(&d,&c,&m,&chain,&result);assert(fabs(result.G-2.0/3)<1e-12);
 for(int i=0;i<3;i++)chain.choices[i].semester_offset=0;
 score(&d,&c,&m,&chain,&result);assert(result.G==0);
 chain.choices[0].semester_offset=2;chain.choices[1].semester_offset=1;
 score(&d,&c,&m,&chain,&result);assert(result.G==0);
 c.already_completed[a]=1;chain=(DS_Plan){.count=2,.choices={{b,0},{z,1}}};
 score(&d,&c,&m,&chain,&result);assert(result.G==1&&result.G_links_eligible==3);
 c.already_completed[b]=1;chain=(DS_Plan){.count=1,.choices={{z,0}}};
 score(&d,&c,&m,&chain,&result);assert(result.G==1&&result.G_links_eligible==2);
 memset(c.already_completed,0,d.course_count);
 /* Hand-computable O and T fixture: F_a=(5,2), F_b=(2,5). */
 int values_a[]={6,2,4,2},values_b[]={2,4,2,6};
 for(int i=0;i<4;i++){m.sections[4*a+i]=values_a[i];m.sections[4*b+i]=values_b[i];}
 for(size_t i=0;i<m.rec_count;i++)if(m.recs[i].policy==c.policy_index&&(m.recs[i].course==a||m.recs[i].course==b)){
  m.recs[i].target_grade=3;m.recs[i].target_term=1;
 }
 chain=(DS_Plan){.count=2,.choices={{a,0},{b,1}}};
 score(&d,&c,&m,&chain,&result);assert(fabs(result.O-1)<1e-12&&fabs(result.T-.5)<1e-12);
 chain.choices[0].semester_offset=1;chain.choices[1].semester_offset=0;
 score(&d,&c,&m,&chain,&result);assert(fabs(result.O-.4)<1e-12&&fabs(result.T-.5)<1e-12);
 c.profile.current_grade=5;score(&d,&c,&m,&chain,&result);assert(fabs(result.T-4.5)<1e-12);
 lex_free(&m);ds_free_context(&c);ds_free(&d);
 puts("[PASS] H6/H7/zero-goal/synthetic mandatory opening; hand-computed G/T/O; completed relations and empty plan");
 return 0;
}
