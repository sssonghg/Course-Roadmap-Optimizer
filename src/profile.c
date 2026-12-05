#include "dataset.h"
#include "csv_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif
static void cp(char*to,size_t cap,const char*from){snprintf(to,cap,"%s",from?from:"");}
#define COPY(dst,src) cp(dst,sizeof(dst),(src))
static int parse_int(const char*s,int fallback){if(!s||!*s)return fallback;char*end;long v=strtol(s,&end,10);return *end?fallback:(int)v;}
static int parse_half(const char*s){if(!s||!*s)return -1;char*end;double v=strtod(s,&end);if(*end||v<0||v>500)return -1;int doubled=(int)(v*2+.5);return (v*2-doubled)<0.00001&&(doubled-v*2)<.00001?doubled:-1;}
int ds_load_profile(const char*path,DS_Profile*p,char*err,size_t cap){
 CsvFile f;CsvRow r;memset(p,0,sizeof *p);
 if(!csv_open(&f,path,err,cap))return 0;
 int rc=csv_next(&f,&r,err,cap);
 if(rc!=1){csv_close(&f);snprintf(err,cap,"profile CSV needs exactly one student record");return 0;}
 COPY(p->student_id,csv_cell(&f,&r,"student_id"));
 p->entry_year=parse_int(csv_cell(&f,&r,"entry_year"),0);
 p->current_grade=parse_int(csv_cell(&f,&r,"current_grade"),0);
 COPY(p->transfer,csv_cell(&f,&r,"transferred_to_computer_ai"));
 COPY(p->program,csv_cell(&f,&r,"program_type"));
 COPY(p->scope,csv_cell(&f,&r,"major_scope"));
 p->remaining_major_half=parse_half(csv_cell(&f,&r,"remaining_major_credits"));
 const char*modules=csv_cell(&f,&r,"module_priority_ids");
 char list[256];snprintf(list,sizeof list,"%s",modules);char *tok=strtok(list,"; ");
 while(tok){
  if(p->module_priority_count>=DS_MAX_MODULE_PREFERENCES){csv_row_free(&r);csv_close(&f);snprintf(err,cap,"too many module preferences");return 0;}
  p->module_priority[p->module_priority_count++]=parse_int(tok,0);tok=strtok(NULL,"; ");
 }
 const char*order=csv_cell(&f,&r,"metric_priority_order");if(!order[0])order="RGTO";
 if(strlen(order)>=sizeof p->metric_priority){csv_row_free(&r);csv_close(&f);snprintf(err,cap,"bad metric priority");return 0;}
 COPY(p->metric_priority,order);
 for(int k=0;p->metric_priority[k];k++)p->metric_priority[k]=(char)toupper((unsigned char)p->metric_priority[k]);
 COPY(p->pathway_option,csv_cell(&f,&r,"pathway_option"));
 p->start_year=parse_int(csv_cell(&f,&r,"plan_start_year"),0);
 p->start_term=parse_int(csv_cell(&f,&r,"plan_start_term"),0);
 p->semester_count=parse_int(csv_cell(&f,&r,"plan_semester_count"),0);
 const char*lim=csv_cell(&f,&r,"max_major_credits_per_term");
 p->max_credits_half=lim[0]?parse_half(lim):36;
 csv_row_free(&r);rc=csv_next(&f,&r,err,cap);
 if(rc==1){csv_row_free(&r);csv_close(&f);snprintf(err,cap,"multiple students in profile CSV");return 0;}
 csv_close(&f);if(rc<0)return 0;
 if(p->entry_year<2025||p->entry_year>2026||strcmp(p->program,"general")||p->current_grade<1||p->current_grade>12||
 p->start_year<p->entry_year||p->start_term<1||p->start_term>2||p->semester_count<1||p->semester_count>16||
 p->max_credits_half<1||p->max_credits_half>36||p->remaining_major_half<0||!p->student_id[0]||
 (strcmp(p->pathway_option,"A")&&strcmp(p->pathway_option,"B"))){
  snprintf(err,cap,"bad profile: PDF supports 2025/26 general cohort, grade>=1, remaining credits, A/B, term cap<=18");return 0;
 }
 if(strcmp(p->transfer,"not_applicable")||strcmp(p->scope,"single_major")){
  snprintf(err,cap,"use program=general, scope=single_major, transferred_to_computer_ai=not_applicable; different credit targets via remaining_major_credits");return 0;
 }
 if(p->module_priority_count<1){snprintf(err,cap,"select at least one module");return 0;}
 for(int i=0;i<p->module_priority_count;i++){
  if(p->module_priority[i]<1||p->module_priority[i]>DS_MODULE_COUNT){snprintf(err,cap,"module ID out of range 1..16");return 0;}
  for(int j=0;j<i;j++)if(p->module_priority[i]==p->module_priority[j]){snprintf(err,cap,"repeated module selection");return 0;}
 }
 if(strlen(p->metric_priority)!=4||strspn(p->metric_priority,"RGTO")!=4){snprintf(err,cap,"metric priority must permute RGTO");return 0;}
 for(int i=0;i<4;i++)for(int j=0;j<i;j++)if(p->metric_priority[i]==p->metric_priority[j]){
  snprintf(err,cap,"metric priority repeats a letter");return 0;
 }
 return 1;
}
int ds_load_completed(const char*path,const char*student_id,DS_Context*ctx,char*err,size_t cap){CsvFile f;CsvRow r;if(!csv_open(&f,path,err,cap))return 0;int rc;while((rc=csv_next(&f,&r,err,cap))==1){if(strcmp(csv_cell(&f,&r,"student_id"),student_id)){csv_row_free(&r);continue;}if(ctx->completed_count>=DS_MAX_COMPLETED){csv_row_free(&r);csv_close(&f);snprintf(err,cap,"too many completed records");return 0;}
 DS_Completed*p=&ctx->completed[ctx->completed_count++];memset(p,0,sizeof(*p));COPY(p->course_code,csv_cell(&f,&r,"original_course_code"));COPY(p->name,csv_cell(&f,&r,"original_course_name"));p->passed=!strcmp(csv_cell(&f,&r,"is_passed"),"yes")||!strcmp(csv_cell(&f,&r,"is_passed"),"1");p->general_education_only=!strcmp(csv_cell(&f,&r,"is_general_education"),"yes")||!strcmp(csv_cell(&f,&r,"is_general_education"),"1");p->earned_half=parse_half(csv_cell(&f,&r,"earned_credits"));p->recognized_major_half=parse_half(csv_cell(&f,&r,"official_major_credit_recognized"));p->recognized_prof_half=parse_half(csv_cell(&f,&r,"official_professional_credit_recognized"));p->recognized_design_half=parse_half(csv_cell(&f,&r,"official_design_credit_recognized"));csv_row_free(&r);}
 csv_close(&f);return rc==0;
}
int ds_build_context(const DS_Dataset*d,DS_Context*ctx,char*err,size_t cap){ctx->policy_index=ds_find_policy(d,ctx->profile.entry_year,ctx->profile.transfer,ctx->profile.program,ctx->profile.scope);
 if(ctx->policy_index<0){snprintf(err,cap,"profile references unsupported 2025/2026 academic policy");return 0;}
 ctx->in_curriculum=(unsigned char*)calloc(d->course_count,1);ctx->already_completed=(unsigned char*)calloc(d->course_count,1);if(!ctx->in_curriculum||!ctx->already_completed){snprintf(err,cap,"out of memory");ds_free_context(ctx);return 0;}
 for(size_t i=0;i<d->curriculum_count;i++){const DS_Curriculum*p=&d->curriculum[i];if(p->policy_index!=ctx->policy_index)continue;int ci=ds_find_course(d,p->course_code);if(ci>=0)ctx->in_curriculum[ci]=1;}
 if(!strcmp(ctx->profile.pathway_option,"B")){int research=ds_find_course(d,"SPECIAL_RESEARCH");if(research>=0)ctx->in_curriculum[research]=1;}
 ctx->prior_major_half=0;ctx->prior_credit_unknown=0;ctx->prior_prof_half=0;ctx->prior_prof_unknown=0;
 for(size_t i=0;i<ctx->completed_count;i++){const DS_Completed*c=&ctx->completed[i];if(!c->passed)continue;int ci=ds_find_course(d,c->course_code);
 if(ci>=0&&!strcmp(d->courses[ci].id,"SPECIAL_RESEARCH")){
  if(strncmp(c->course_code,"DAI",3)||c->earned_half!=2||c->general_education_only){
   snprintf(err,cap,"completed DAI research must use a real DAI code, earned_credits=1.0, and be a major course; DAI0000 is invalid");return 0;
  }
 }
 if(ci>=0)ctx->already_completed[ci]=1;
 char canon[80];ds_canonical_equivalent(d,c->course_code,canon,sizeof canon);
 ci=ds_find_course(d,canon);if(ci>=0)ctx->already_completed[ci]=1;
 if(!c->general_education_only){if(c->recognized_major_half<0)ctx->prior_credit_unknown=1;else ctx->prior_major_half+=c->recognized_major_half;
  if(c->recognized_prof_half<0)ctx->prior_prof_unknown=1;else ctx->prior_prof_half+=c->recognized_prof_half;}
 }
 return 1;
}
void ds_free_context(DS_Context*ctx){if(!ctx)return;free(ctx->in_curriculum);ctx->in_curriculum=NULL;free(ctx->already_completed);ctx->already_completed=NULL;}
static void csv_text(FILE*f,const char*s,int last){csv_write_str(f,s);fputc(last?'\n':',',f);}
int ds_export_context(const DS_Dataset*d,const DS_Context*ctx,const char*outdir,char*err,size_t cap){
#ifdef _WIN32
 int mk=_mkdir(outdir);
#else
 int mk=mkdir(outdir,0777);
#endif
 if(mk!=0&&errno!=EEXIST){snprintf(err,cap,"cannot create profile output directory");return 0;}
 char path[1024];snprintf(path,sizeof path,"%s/%s",outdir,"student_candidates.csv");FILE*f=fopen(path,"wb");if(!f){snprintf(err,cap,"cannot open candidates output");return 0;}
 fwrite("\xEF\xBB\xBF",1,3,f);
 fprintf(f,"course_id,course_name,credits,credit_status,in_selected_curriculum,already_completed,historical_1,historical_2,subject_id,is_design_course,design_credits\n");
 for(size_t i=0;i<d->course_count;i++){
  const DS_Course*c=&d->courses[i];csv_text(f,c->id,0);csv_text(f,c->name,0);
  if(c->credits_half>=0){fprintf(f,"%.1f",c->credits_half/2.0);}fputc(',',f);
  csv_text(f,c->credit_status,0);fprintf(f,"%d,%d,%d,%d,",ctx->in_curriculum[i],ctx->already_completed[i],!!(c->historical_term_mask&1),!!(c->historical_term_mask&2));
  csv_text(f,c->subject_id,0);fprintf(f,"%d,%.1f\n",c->is_design_course,c->design_credits_half/2.0);
 }
 fclose(f);
 snprintf(path,sizeof path,"%s/%s",outdir,"student_context.txt");
 f=fopen(path,"wb");if(!f){snprintf(err,cap,"cannot open context output");return 0;}
 fprintf(f,"STUDENT_ID=%s\nENTRY_YEAR=%d\nCURRENT_GRADE=%d\nPLAN_START=%d-%d\nSEMESTERS=%d\nMAX_MAJOR_CREDITS_PER_TERM=%.1f\nREMAINING_MAJOR_CREDITS=%.1f\nMETRIC_PRIORITY_ORDER=%s\nPATHWAY=%s\nMODULE_PREFERENCES=",
 ctx->profile.student_id,ctx->profile.entry_year,ctx->profile.current_grade,
 ctx->profile.start_year,ctx->profile.start_term,ctx->profile.semester_count,
 ctx->profile.max_credits_half/2.0,ctx->profile.remaining_major_half/2.0,
 ctx->profile.metric_priority,ctx->profile.pathway_option);
 for(int k=0;k<ctx->profile.module_priority_count;k++)fprintf(f,"%s%d",k?";":"",ctx->profile.module_priority[k]);
 fputs("\nSCOPE=2025_2026_GENERAL_MAJOR_ONLY\nOTHER_STUDENT_TYPES=represented_by_remaining_major_credits_and_completed_courses\n",f);
 fclose(f);return 1;
}
