#define _DARWIN_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#include "team_algorithms.h"
#include "plan_validation.h"
#include "exhaustive_oracle.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <sys/resource.h>
#endif
extern long greedy_last_evaluations(void);
static double wall(void){struct timespec t;
#ifdef _WIN32
 timespec_get(&t,TIME_UTC);
#else
 clock_gettime(CLOCK_MONOTONIC,&t);
#endif
 return (double)t.tv_sec+t.tv_nsec/1e9;
}
static double rss(void){
#ifndef _WIN32
 struct rusage r;if(getrusage(RUSAGE_SELF,&r))return -1;
#ifdef __APPLE__
 return r.ru_maxrss/1024.0;
#else
 return (double)r.ru_maxrss;
#endif
#else
 return -1;
#endif
}
int main(int argc,char **argv){
 if(argc!=5){fprintf(stderr,"usage: research_runner profile.csv completed.csv Rxxx greedy|dp|backtracking|oracle\n");return 2;}
 const char *orders[]={"RGTO","RGOT","RTGO","RTOG","ROGT","ROTG"};int valid=0;
 for(int i=0;i<6;i++)if(!strcmp(argv[3],orders[i]))valid=1;
 if(!valid)return 2;
 DS_Dataset d={0};DS_Context c={0};LexData m={0};char err[512]={0};
 if(!ds_load(&d,"data/source",err,sizeof err)||!ds_load_profile(argv[1],&c.profile,err,sizeof err)||
    !ds_load_completed(argv[2],c.profile.student_id,&c,err,sizeof err)||!ds_build_context(&d,&c,err,sizeof err)||
    !lex_load(&m,&d,"data/source","data/metrics",err,sizeof err)){
  fprintf(stderr,"research input: %s\n",err);ds_free_context(&c);lex_free(&m);ds_free(&d);return 2;
 }
 /* Explicit research-only override. Student profile loader never accepts it. */
 strcpy(c.profile.metric_priority,argv[3]);
 TeamStatus (*fn)(const DS_Dataset*,const DS_Context*,const LexData*,DS_Plan*)=NULL;
 if(!strcmp(argv[4],"greedy"))fn=team_run_greedy;
 if(!strcmp(argv[4],"dp"))fn=team_run_dp;
 if(!strcmp(argv[4],"backtracking"))fn=team_run_backtracking;
 if(!strcmp(argv[4],"oracle"))fn=oracle_run;
 if(!fn){ds_free_context(&c);lex_free(&m);ds_free(&d);return 2;}
 int n=0;for(size_t i=0;i<d.course_count;i++)if(c.in_curriculum[i]&&!c.already_completed[i]&&plan_course_allowed(&d,&c,&m,(int)i))n++;
 DS_Plan p={0};double before=rss(),start=wall();clock_t cpu=clock();
 TeamStatus st=fn(&d,&c,&m,&p);double cpu_ms=1000.0*(clock()-cpu)/CLOCKS_PER_SEC,elapsed=1000*(wall()-start),peak=rss();
 PlanHardCheck hard={0};LexScore score={0};int pass=0;
 if(st==TEAM_OK){pass=plan_validate_hard(&d,&c,&p,&m,&hard)==PLAN_PASS;
  if(!pass||!lex_score_plan(&d,&c,&p,&m,&score,err,sizeof err)){fprintf(stderr,"invalid solver output: %s\n",err);return 3;}}
 printf("{\"status\":%d,\"valid\":%s,\"N\":%zu,\"n\":%d,\"s\":%d,\"goal\":%.1f,\"cpu_ms\":%.6f,\"wall_ms\":%.6f,\"process_peak_rss_kib\":%.1f,\"baseline_peak_rss_kib\":%.1f,\"evaluations\":%llu,\"excess\":%.1f,\"G\":%.12f,\"G_pairs\":%d,\"G_satisfied\":%d,\"T\":%.12f,\"O\":%.12f,\"R\":[",
 (int)st,pass?"true":"false",d.course_count,n,c.profile.semester_count,c.profile.remaining_major_half/2.0,cpu_ms,elapsed,peak,before,
 fn==team_run_greedy?(unsigned long long)greedy_last_evaluations():fn==oracle_run?oracle_nodes():0,hard.excess_half/2.0,score.G,score.G_links_eligible,score.G_links_satisfied,score.T,score.O);
 for(int j=0;j<c.profile.module_priority_count;j++)printf("%s%.1f",j?",":"",score.module_credits_half[j]/2.0);
 printf("],\"plan\":[");for(size_t j=0;j<p.count;j++)printf("%s[\"%s\",%d]",j?",":"",d.courses[p.choices[j].course_index].id,p.choices[j].semester_offset);
 printf("]}\n");ds_free_context(&c);lex_free(&m);ds_free(&d);return 0;
}
