#include "dataset.h"
#include "lexicographic.h"
#include "plan_validation.h"
#include "csv_io.h"
#include <stdio.h>
#include <string.h>
static int read_plan(const DS_Dataset*d,const char*path,DS_Plan*p,char*err,size_t cap){
 CsvFile f;CsvRow r;int rc;p->count=0;
 if(!csv_open(&f,path,err,cap))return 0;
 while((rc=csv_next(&f,&r,err,cap))==1){
  const char*code=csv_cell(&f,&r,"course_id");
  const char*off=csv_cell(&f,&r,"semester_offset");
  int ci=ds_find_course(d,code),o=-1;
  if(sscanf(off,"%d",&o)!=1||ci<0||p->count>=DS_MAX_PLAN){
   csv_row_free(&r);csv_close(&f);snprintf(err,cap,"invalid plan row: %s (%s)",code,off);return 0;
  }
  p->choices[p->count++]=(DS_PlanChoice){ci,o};csv_row_free(&r);
 }
 csv_close(&f);return rc==0;
}
static int report(const DS_Dataset*d,const DS_Context*c,const LexData*m,const char*path,LexScore*out,PlanHardCheck*hard_out,char*err,size_t cap){
 DS_Plan p; if(!read_plan(d,path,&p,err,cap))return 0;
 plan_validate_hard(d,c,&p,m,hard_out);plan_print_hard(hard_out);
 if(!lex_score_plan(d,c,&p,m,out,err,cap))return 0;
 printf("PLAN %s (%zu courses):\n",path,p.count);
 lex_print_score(out);
 return 1;
}
int main(int argc,char**argv){
 if(argc<6||argc>7){fprintf(stderr,"usage: score_plan source_csv_dir profile.csv completed.csv metrics_dir planA.csv [planB.csv]\n");return 2;}
 DS_Dataset d;DS_Context c={0};LexData m={0};char err[1024]={0};int rc=1;
 if(!ds_load(&d,argv[1],err,sizeof err)){fprintf(stderr,"DATA ERROR: %s\n",err);return 1;}
 if(!ds_load_profile(argv[2],&c.profile,err,sizeof err)||!ds_load_completed(argv[3],c.profile.student_id,&c,err,sizeof err)||!ds_build_context(&d,&c,err,sizeof err))goto end;
 if(!lex_load(&m,&d,argv[1],argv[4],err,sizeof err))goto end;
 lex_print_priority_guide(&m,&c.profile);
 PlanPrecheck pre;plan_precheck(&d,&c,&m,&pre);plan_print_precheck(&pre);
 LexScore a={0},b={0};PlanHardCheck ah={0},bh={0};if(!report(&d,&c,&m,argv[5],&a,&ah,err,sizeof err))goto end;
 if(argc==7){if(!report(&d,&c,&m,argv[6],&b,&bh,err,sizeof err))goto end;
  if(ah.status!=PLAN_PASS||bh.status!=PLAN_PASS)puts("LEXICOGRAPHIC COMPARISON: BLOCKED (hard constraints FAIL or UNKNOWN_DATA; scores are exploratory only)");
  else {int cmp=plan_compare_valid(&ah,&a,&bh,&b,c.profile.metric_priority);
  printf("LEXICOGRAPHIC COMPARISON: %s\n",cmp==2?"UNKNOWN_DATA":cmp==0?"TIE":cmp>0?"PLAN A":"PLAN B");}
 }
 puts("WARNING: hard requirements are checked separately; UNKNOWN_DATA is never graduate certification or optimality proof.");rc=0;
end:
 if(rc)fprintf(stderr,"ERROR: %s\n",err);
 lex_free(&m);ds_free_context(&c);ds_free(&d);return rc;
}
