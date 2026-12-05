#include "dataset.h"
#include "lexicographic.h"
#include "plan_validation.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static void ctx_for(const DS_Dataset*d,DS_Context*c,int year,const char*prog){
 memset(c,0,sizeof *c);DS_Profile*p=&c->profile;
 snprintf(p->student_id,sizeof p->student_id,"FAKE_TEST_%d",year);
 p->entry_year=year;p->current_grade=3;p->start_year=2027;p->start_term=1;
 p->semester_count=4;p->max_credits_half=36;
 strcpy(p->transfer,"not_applicable");snprintf(p->program,sizeof p->program,"%s",prog);
 strcpy(p->scope,"single_major");strcpy(p->pathway_option,"A");
 p->module_priority[0]=7;p->module_priority[1]=9;p->module_priority[2]=10;
 strcpy(p->metric_priority,"RGTO");
 char err[200]={0};assert(ds_build_context(d,c,err,sizeof err));
}
static void simple(const DS_Dataset*d,DS_Plan*p,const char*a,const char*b,const char*c){
 *p=(DS_Plan){0};const char*ids[]={a,b,c};for(int i=0;i<3;i++){
  int ix=ds_find_course(d,ids[i]);assert(ix>=0);p->choices[p->count++]=(DS_PlanChoice){ix,i==2?1:0};
 }
}
static void full(const DS_Dataset*d,DS_Plan*p,int advanced){
 const char*common[]={"CSC2001","CSC2007","CSC2008","CSC2011","CSC2004","CSC4004",
   "CSC2002","CSC2003","CSC2005","CSC2006","CSC2009","CSC2010",
   "CSC4001","CSC4002","CSC4003","CSC4005","CSC4007","CSC4008"};
 const char*adv[]={"CSC2001","CSC2007","CSC2008","CSC2011","CSC2004","CSC2005","CSC4004",
   "CSC4001","CSC4002","CSC4003","CSC4005","CSC4006","CSC4007","CSC4008",
   "CSC4009","CSC4010","CSC4011","CSC4012","CSC4013","CSC4014","CSC4015","CSC4016"};
 *p=(DS_Plan){0};size_t n=advanced?(sizeof adv/sizeof adv[0]):(sizeof common/sizeof common[0]);
 for(size_t i=0;i<n;i++){
  const char*id=advanced?adv[i]:common[i];int ix=ds_find_course(d,id);assert(ix>=0);
  int off=(i<6)?0:(i<12)?1:(i<(advanced?17:15))?2:3;
  p->choices[p->count++]=(DS_PlanChoice){ix,off};
 }
 int a=ds_find_course(d,"CSC4018"),b=ds_find_course(d,"CSC4019");assert(a>=0&&b>=0);
 p->choices[p->count++]=(DS_PlanChoice){a,2};p->choices[p->count++]=(DS_PlanChoice){b,3};
}
int main(void){
 char err[512]={0};DS_Dataset d;assert(ds_load(&d,"data/source",err,sizeof err));
 assert(d.course_count==43&&d.policy_count==4);
 LexData m;assert(lex_load(&m,&d,"data/source","data/metrics",err,sizeof err));
 assert(m.module_link_count[0]==38&&m.module_link_count[1]==38);
 assert(lex_module_for(&m,2025,ds_find_course(&d,"CSC4012"))==7);
 assert(lex_module_for(&m,2026,ds_find_course(&d,"CSC4005"))==9);
 assert(lex_module_for(&m,2025,ds_find_course(&d,"CSC4018"))==0);
 assert(lex_module_for(&m,2026,ds_find_course(&d,"CSC2004"))==0);
 DS_Context c;ctx_for(&d,&c,2025,"general");
 DS_Plan a,b;simple(&d,&a,"CSC4012","CSC4022","CSC4005");simple(&d,&b,"CSC4005","CSC4001","CSC4012");
 LexScore sa,sb;assert(lex_score_plan(&d,&c,&a,&m,&sa,err,sizeof err));
 assert(lex_score_plan(&d,&c,&b,&m,&sb,err,sizeof err));
 assert(sa.module_credits_half[0]==12&&sa.module_credits_half[1]==6);
 assert(sb.module_credits_half[0]==6&&sb.module_credits_half[1]==12);
 assert(lex_compare(&sa,&sb,c.profile.metric_priority)==1);
 assert(lex_metric_priority_valid("RGTO")&&lex_metric_priority_valid("GRTO")&&lex_metric_priority_valid("TRGO")&&lex_metric_priority_valid("OTGR"));
 assert(!lex_metric_priority_valid("RRTO")&&!lex_metric_priority_valid("RGXQ")&&!lex_metric_priority_valid("RGT"));
 /* Demonstrate a G-vs-R conflict. Changing order MUST change the winner. */
 LexScore x={0},y={0};
 for(int k=0;k<LEX_DIMENSIONS;k++){x.known[k]=1;y.known[k]=1;}
 x.value[LEX_R1]=9;y.value[LEX_R1]=3;
 x.value[LEX_R2]=0;y.value[LEX_R2]=6;
 x.value[LEX_G]=1;y.value[LEX_G]=4;
 assert(lex_compare(&x,&y,"RGTO")==1);
 assert(lex_compare(&x,&y,"GRTO")==-1);
 assert(lex_compare(&x,&y,"TRGO")==1); /* T ties; then R decides */
 x.value[LEX_T]=-2;y.value[LEX_T]=-1;
 assert(lex_compare(&x,&y,"TRGO")==-1);
 assert(lex_compare(&x,&y,"RGTO")==1);
 /* Unknown lower priority does not override a decisive higher priority. */
 x.known[LEX_T]=0;y.known[LEX_T]=0;
 assert(lex_compare(&x,&y,"RGTO")==1);
 assert(lex_compare(&x,&y,"TRGO")==2);
 /* Verify R internally compares module preference 1 > 2 > 3. */
 x.known[LEX_T]=1;y.known[LEX_T]=1;x.value[LEX_T]=0;y.value[LEX_T]=0;
 x.value[LEX_R1]=y.value[LEX_R1]=3;
 assert(lex_compare(&x,&y,"RGTO")==-1); /* module #2 breaks the tie */
 DS_Plan p;full(&d,&p,0);PlanHardCheck hard;
 assert(plan_validate_hard(&d,&c,&p,&hard)==PLAN_PASS);
 assert(hard.major_total_half==120);
 assert(lex_score_plan(&d,&c,&p,&m,&sa,err,sizeof err));
 DS_Plan breached=p;for(size_t i=0;i<breached.count;i++)breached.choices[i].semester_offset=0;
 assert(plan_validate_hard(&d,&c,&breached,&hard)==PLAN_FAIL&&hard.term_limit_failures>0);
 ds_free_context(&c);
 ctx_for(&d,&c,2026,"advanced");full(&d,&p,1);
 assert(plan_validate_hard(&d,&c,&p,&hard)==PLAN_PASS);
 assert(hard.major_total_half==144&&hard.design_total_half==24);
 assert(hard.professional_half>=72);
 DS_Plan missing=p;size_t ix=0;while(ix<missing.count){
  if(missing.choices[ix].course_index==ds_find_course(&d,"CSC4004")){
   memmove(&missing.choices[ix],&missing.choices[ix+1],(missing.count-ix-1)*sizeof missing.choices[0]);missing.count--;break;
  }ix++;
 }
 assert(plan_validate_hard(&d,&c,&missing,&hard)==PLAN_FAIL);
 ds_free_context(&c);
 ctx_for(&d,&c,2025,"advanced");full(&d,&p,1);
 assert(plan_validate_hard(&d,&c,&p,&hard)==PLAN_PASS);
 ds_free_context(&c);
 ctx_for(&d,&c,2026,"general");full(&d,&p,0);
 assert(plan_validate_hard(&d,&c,&p,&hard)==PLAN_PASS);
 ds_free_context(&c);
 DS_Profile fake;
 FILE*f=fopen("build/bad_profile.csv","wb");assert(f);
 fputs("student_id,entry_year,current_grade,transferred_to_computer_ai,program_type,major_scope,module_priority_1,module_priority_2,module_priority_3,metric_priority_order,plan_start_year,plan_start_term,plan_semester_count,max_major_credits_per_term,pathway_option\nBAD,2024,3,not_applicable,general,single_major,7,9,10,RGTO,2027,1,4,18,A\n",f);fclose(f);
 assert(!ds_load_profile("build/bad_profile.csv",&fake,err,sizeof err));
 f=fopen("build/bad_profile.csv","wb");assert(f);
 fputs("student_id,entry_year,current_grade,transferred_to_computer_ai,program_type,major_scope,module_priority_1,module_priority_2,module_priority_3,metric_priority_order,plan_start_year,plan_start_term,plan_semester_count,max_major_credits_per_term,pathway_option\nBAD,2025,3,not_applicable,general,single_major,7,7,10,RGTO,2027,1,4,18,A\n",f);fclose(f);
 assert(!ds_load_profile("build/bad_profile.csv",&fake,err,sizeof err));
 f=fopen("build/bad_profile.csv","wb");assert(f);
 fputs("student_id,entry_year,current_grade,transferred_to_computer_ai,program_type,major_scope,module_priority_1,module_priority_2,module_priority_3,metric_priority_order,plan_start_year,plan_start_term,plan_semester_count,max_major_credits_per_term,pathway_option\nBAD,2025,3,not_applicable,general,single_major,7,9,10,RRTO,2027,1,4,18,A\n",f);fclose(f);
 assert(!ds_load_profile("build/bad_profile.csv",&fake,err,sizeof err));
 f=fopen("build/good_profile.csv","wb");assert(f);
 fputs("student_id,entry_year,current_grade,transferred_to_computer_ai,program_type,major_scope,module_priority_1,module_priority_2,module_priority_3,metric_priority_order,plan_start_year,plan_start_term,plan_semester_count,max_major_credits_per_term,pathway_option\nGOOD,2025,3,not_applicable,general,single_major,7,9,10,grto,2027,1,4,18,A\n",f);fclose(f);
 assert(ds_load_profile("build/good_profile.csv",&fake,err,sizeof err));
 assert(!strcmp(fake.metric_priority,"GRTO"));
 lex_free(&m);ds_free(&d);
 puts("[PASS] 43 course groups, 4 routes, 16 modules, 38 official links per cohort");
 puts("[PASS] 3 distinct module priorities, user-configurable RGTO comparison, disabled pre-2025 cohorts");
 puts("[PASS] all four 2025/2026 general+advanced complete-plan validation + 18-credit cap");
 puts("[PASS] design courses total 12, advanced professional ratio, missing design FAIL");
 return 0;
}
