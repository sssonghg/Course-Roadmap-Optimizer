#include "team_algorithms.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 DS_Dataset d={0};DS_Context c={0};LexData m={0};DS_Plan p={0};char err[256]={0};
 assert(ds_load(&d,"data/source",err,sizeof err));
 assert(ds_load_profile("data/examples/student_profile_demo_FAKE.csv",&c.profile,err,sizeof err));
 assert(ds_build_context(&d,&c,err,sizeof err));
 assert(lex_load(&m,&d,"data/source","data/metrics",err,sizeof err));
 /* Built with DP_MAX_TRANSITIONS=1: not a proof of infeasibility. */
 assert(team_run_dp(&d,&c,&m,&p)==TEAM_RESOURCE_LIMIT);
 assert(p.count==0);
 lex_free(&m);ds_free_context(&c);ds_free(&d);
 puts("[PASS] DP resource exhaustion is distinct from no solution");
 return 0;
}
