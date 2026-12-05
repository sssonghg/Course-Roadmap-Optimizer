#include "dataset.h"
#include "lexicographic.h"
#include "plan_validation.h"
#include "csv_io.h"
#include <stdio.h>
#include <string.h>
static void write_field(FILE *f,const char *text){csv_write_str(f,text);}
int main(int argc,char **argv){
 if(argc!=6){fprintf(stderr,"usage: candidates source_dir profile.csv completed.csv metrics_dir output.csv\n");return 2;}
 DS_Dataset d;DS_Context c={0};LexData m={0};char error[512]={0};int status=1;
 if(!ds_load(&d,argv[1],error,sizeof error)){fprintf(stderr,"ERROR: %s\n",error);return 1;}
 if(!ds_load_profile(argv[2],&c.profile,error,sizeof error)||
    !ds_load_completed(argv[3],c.profile.student_id,&c,error,sizeof error)||
    !ds_build_context(&d,&c,error,sizeof error)||
    !lex_load(&m,&d,argv[1],argv[4],error,sizeof error))goto end;
 FILE *f=fopen(argv[5],"wb");if(!f){snprintf(error,sizeof error,"cannot open candidate output");goto end;}
 fwrite("\xEF\xBB\xBF",1,3,f);
 fprintf(f,"course_id,course_name,credits,selected_module_id,preference_rank,allowed_2025_2026_term1,allowed_2025_2026_term2,role,warning\n");
 int count=0;
 for(size_t i=0;i<d.course_count;i++){
  if(!c.in_curriculum[i]||c.already_completed[i]||!plan_course_allowed(&d,&c,&m,(int)i))continue;
  const DS_Course *co=&d.courses[i];int mod=lex_module_for(&m,c.profile.entry_year,(int)i);
  int rank=0;for(int k=0;k<c.profile.module_priority_count;k++)if(mod&&c.profile.module_priority[k]==mod)rank=k+1;
  const char *warning=!strcmp(co->id,"SPECIAL_RESEARCH")?"DAI_topic_1_credit_group_plan_only_actual_topic_and_seat_unconfirmed_RTO_excluded":"historical_only_future_not_guaranteed";
  write_field(f,co->id);fputc(',',f);write_field(f,co->name);fputc(',',f);
  if(co->credits_half>=0)fprintf(f,"%.1f",co->credits_half/2.0);
  fprintf(f,",%d,%d,%d,%d,",mod,rank,!!(m.offering_mask[i]&1),!!(m.offering_mask[i]&2));
  write_field(f,rank?"USER_MODULE":"MANDATORY_PATH");fputc(',',f);write_field(f,warning);fputc('\n',f);
  count++;
 }
 fclose(f);PlanPrecheck pre;plan_precheck(&d,&c,&m,&pre);plan_print_precheck(&pre);
 printf("Candidates saved: %s (%d courses)\n",argv[5],count);status=0;
end:
 if(status)fprintf(stderr,"ERROR: %s\n",error);
 lex_free(&m);ds_free_context(&c);ds_free(&d);return status;
}
