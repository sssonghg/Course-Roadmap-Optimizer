#include "dataset.h"
#include "lexicographic.h"
#include "plan_validation.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void context(DS_Dataset *d,DS_Context *c,int entry,int grade,int remaining,const char *modules){
 memset(c,0,sizeof *c);DS_Profile *p=&c->profile;
 snprintf(p->student_id,sizeof p->student_id,"FAKE_%d",entry);
 p->entry_year=entry;p->current_grade=grade;p->start_year=2027;p->start_term=1;
 p->semester_count=4;p->max_credits_half=36;p->remaining_major_half=remaining*2;
 strcpy(p->program,"general");strcpy(p->transfer,"not_applicable");strcpy(p->scope,"single_major");strcpy(p->pathway_option,"A");strcpy(p->metric_priority,"RGTO");
 char buf[200];snprintf(buf,sizeof buf,"%s",modules);char *t=strtok(buf,";");
 while(t){p->module_priority[p->module_priority_count++]=atoi(t);t=strtok(NULL,";");}
 char err[200]={0};assert(ds_build_context(d,c,err,sizeof err));
}
static void add(DS_Dataset *d,DS_Plan *p,const char *code,int off){
 int ci=ds_find_course(d,code);assert(ci>=0);assert(p->count<DS_MAX_PLAN);
 p->choices[p->count++]=(DS_PlanChoice){ci,off};
}
static void sample(DS_Dataset *d,DS_Plan *p,int alt){
 *p=(DS_Plan){0};
 add(d,p,"CSC2001",0);add(d,p,"CSC2007",0);add(d,p,"CSC2011",0);add(d,p,"CSC4018",0);
 add(d,p,"CSC2008",1);add(d,p,"CSC4012",1);
 add(d,p,alt?"CSC4023":"CSC4005",1);
 add(d,p,"CSC4019",3);
}
static void write_profile(const char *name,const char *modules,const char *rgto,int year,int grade){
 FILE *f=fopen(name,"wb");assert(f);
 fputs("student_id,entry_year,current_grade,transferred_to_computer_ai,program_type,major_scope,remaining_major_credits,module_priority_ids,metric_priority_order,plan_start_year,plan_start_term,plan_semester_count,max_major_credits_per_term,pathway_option\n",f);
 fprintf(f,"TEST,%d,%d,not_applicable,general,single_major,24,%s,%s,2027,1,4,18,A\n",year,grade,modules,rgto);
 fclose(f);
}
int main(void){
 DS_Dataset d;char err[512]={0};assert(ds_load(&d,"data/source",err,sizeof err));
 assert(d.course_count==43&&d.policy_count==2);
 LexData m;assert(lex_load(&m,&d,"data/source","data/metrics",err,sizeof err));
 assert(m.module_link_count[0]==36&&m.module_link_count[1]==36);
 assert(!strcmp(lex_module_name(&m,3),"설계"));
 assert(lex_module_for(&m,2025,ds_find_course(&d,"CSC2004"))==3);
 assert(lex_module_for(&m,2026,ds_find_course(&d,"CSC4004"))==3);
 assert(lex_module_for(&m,2025,ds_find_course(&d,"CSC2001"))==0);
 assert(lex_module_for(&m,2025,ds_find_course(&d,"CSC4018"))==0);
 assert(lex_module_for(&m,2025,ds_find_course(&d,"CSC4012"))==7);
 assert(m.offering_mask[ds_find_course(&d,"CSC4012")]==2);
 assert(m.offering_mask[ds_find_course(&d,"SPECIAL_RESEARCH")]==3);
 assert(d.courses[ds_find_course(&d,"SPECIAL_RESEARCH")].credits_half==2);
 assert(ds_find_course(&d,"DAI0000")==-1);
 assert(m.edges&&m.edge_count>0&&m.reach);
 /* Floyd-Warshall must infer at least one new pair, not just copy direct edges. */
 int extra=0;
 for(size_t u=0;u<d.course_count;u++)for(size_t v=0;v<d.course_count;v++){
  if(!m.reach[u*d.course_count+v])continue;
  int direct=0;for(size_t k=0;k<m.edge_count;k++)if(m.edges[k].year==2025 &&
   m.edges[k].from==(int)u&&m.edges[k].to==(int)v){direct=1;break;}
  if(!direct)extra++;
 }
 assert(extra>0);

 assert(lex_metric_priority_valid("RGTO")&&lex_metric_priority_valid("OTGR")&&!lex_metric_priority_valid("RRTO"));
 DS_Profile parsed;
 write_profile("build/test_profile.csv","3;7;9;10","grto",2025,5);
 assert(ds_load_profile("build/test_profile.csv",&parsed,err,sizeof err));
 assert(parsed.module_priority_count==4&&parsed.module_priority[0]==3&&parsed.current_grade==5&&parsed.remaining_major_half==48);
 assert(!strcmp(parsed.metric_priority,"RGTO"));
 write_profile("build/test_profile.csv","7","RGTO",2026,3);
 assert(ds_load_profile("build/test_profile.csv",&parsed,err,sizeof err)&&parsed.module_priority_count==1);
 write_profile("build/test_profile.csv","7;7","RGTO",2025,3);
 assert(!ds_load_profile("build/test_profile.csv",&parsed,err,sizeof err));
 write_profile("build/test_profile.csv","7;9","RRTO",2025,3);
 assert(ds_load_profile("build/test_profile.csv",&parsed,err,sizeof err));
 assert(!strcmp(parsed.metric_priority,"RGTO")); /* legacy user field cannot override policy */
 write_profile("build/test_profile.csv","7;9","RGTO",2024,3);
 assert(!ds_load_profile("build/test_profile.csv",&parsed,err,sizeof err));
 DS_Context c;context(&d,&c,2025,3,24,"7;9;10");
 PlanPrecheck pre;
 plan_precheck(&d,&c,&m,&pre);assert(!pre.obviously_infeasible&&pre.candidate_half>=c.profile.remaining_major_half);
 DS_Plan a,b;sample(&d,&a,0);sample(&d,&b,1);
 PlanHardCheck ah,bh;assert(plan_validate_hard(&d,&c,&a,&m,&ah)==PLAN_PASS);
 assert(plan_validate_hard(&d,&c,&b,&m,&bh)==PLAN_PASS);
 assert(ah.planned_half==48&&ah.excess_half==0&&bh.excess_half==0);
 LexScore as,bs;assert(lex_score_plan(&d,&c,&a,&m,&as,err,sizeof err));
 assert(lex_score_plan(&d,&c,&b,&m,&bs,err,sizeof err));
 assert(as.module_credits_half[0]==6&&as.module_credits_half[1]==6);
 assert(bs.module_credits_half[0]==12&&bs.module_credits_half[1]==0);
 assert(bs.G>=0&&bs.G<=1&&bs.O>=0&&bs.O<=1&&bs.T>=0);
 /* Same planned courses but delayed academic grade must increase T MAE for this sample. */
 int oldgrade=c.profile.current_grade;c.profile.current_grade=5;LexScore late;
 assert(lex_score_plan(&d,&c,&b,&m,&late,err,sizeof err));assert(late.T>bs.T);
 c.profile.current_grade=oldgrade;

 assert(plan_compare_valid(&ah,&as,&bh,&bs,"RGTO")==-1);
 DS_Plan bad=a;bad.choices[bad.count++]=(DS_PlanChoice){ds_find_course(&d,"CSC4009"),2};
 assert(plan_validate_hard(&d,&c,&bad,&m,&ah)==PLAN_FAIL&&ah.selection_failures>0);
 bad=a;for(size_t i=0;i<bad.count;i++)if(bad.choices[i].course_index==ds_find_course(&d,"CSC4012"))bad.choices[i].semester_offset=0;
 assert(plan_validate_hard(&d,&c,&bad,&m,&ah)==PLAN_FAIL&&ah.offering_failures>0);
 bad=a;for(size_t i=0;i<bad.count;i++)bad.choices[i].semester_offset=0;
 assert(plan_validate_hard(&d,&c,&bad,&m,&ah)==PLAN_FAIL&&ah.term_limit_failures>0);
 bad=a;for(size_t i=0;i<bad.count;i++)if(bad.choices[i].course_index==ds_find_course(&d,"CSC4019"))bad.choices[i].semester_offset=0;
 assert(plan_validate_hard(&d,&c,&bad,&m,&ah)==PLAN_FAIL);
 bad=a;bad.count--;assert(plan_validate_hard(&d,&c,&bad,&m,&ah)==PLAN_FAIL);
 bad=a;bad.choices[bad.count++]=(DS_PlanChoice){ds_find_course(&d,"CSC4001"),2};
 /* Unselected course is prohibited; testing the comparator on independent valid fixtures instead. */
 LexScore x={0},y={0};x.module_priority_count=y.module_priority_count=2;
 x.module_credits_half[0]=6;y.module_credits_half[0]=12;
 x.G=0.9;y.G=0.5;x.G_known=y.G_known=1;
 x.T=y.T=1;x.T_known=y.T_known=1;x.O=y.O=0.8;x.O_known=y.O_known=1;
 PlanHardCheck hx={0},hy={0};hx.status=hy.status=PLAN_PASS;
 assert(plan_compare_valid(&hx,&x,&hy,&y,"RGTO")==-1);
 assert(plan_compare_valid(&hx,&x,&hy,&y,"GRTO")==1);
 hx.excess_half=0;hy.excess_half=2;
 assert(plan_compare_valid(&hx,&x,&hy,&y,"RGTO")==1); /* excess outranks R */
 hy.status=PLAN_FAIL;assert(plan_compare_valid(&hx,&x,&hy,&y,"RGTO")==2);
 c.profile.remaining_major_half=120;plan_precheck(&d,&c,&m,&pre);
 assert(pre.obviously_infeasible&&pre.shortfall_half>0);
 ds_free_context(&c);
 context(&d,&c,2026,3,24,"7;9;10");assert(plan_validate_hard(&d,&c,&a,&m,&ah)==PLAN_PASS);
 ds_free_context(&c);
 /* 2025 and 2026 route B: one 1-credit logical DAI research group in a historically opened term. */
 for(int year=2025;year<=2026;year++){
  context(&d,&c,year,3,22,"7;9;10");
  /* context helper defaults to A; rebuild it for B to set the special mandatory candidate. */
  ds_free_context(&c);
  strcpy(c.profile.pathway_option,"B");
  assert(ds_build_context(&d,&c,err,sizeof err));
  int research=ds_find_course(&d,"SPECIAL_RESEARCH");
  assert(research>=0&&c.in_curriculum[research]&&m.offering_mask[research]==3);
  assert(plan_course_allowed(&d,&c,&m,research));
  DS_Plan bp;sample(&d,&bp,0);
  bp.choices[bp.count-1].course_index=research; /* capstone 2 replaced by research */
  assert(plan_validate_hard(&d,&c,&bp,&m,&ah)==PLAN_PASS);
  assert(ah.planned_half==44&&ah.excess_half==0);
  assert(lex_score_plan(&d,&c,&bp,&m,&as,err,sizeof err));
  assert(as.T_known&&as.O_known&&as.T_covered_courses==7&&as.O_covered_courses==7);
  assert(as.T_required_courses==7&&as.O_required_courses==7); /* research has no comparable T/O */
  bp.choices[bp.count-1].semester_offset=2; /* 1st term also observed */
  assert(plan_validate_hard(&d,&c,&bp,&m,&ah)==PLAN_PASS);
  bp.count--;assert(plan_validate_hard(&d,&c,&bp,&m,&ah)==PLAN_FAIL); /* path B H3 */
  ds_free_context(&c);
 }
 /* Actual completed 1-credit DAI code satisfies B once, and cannot be scheduled again. */
 context(&d,&c,2025,3,21,"7;9;10");
 ds_free_context(&c);strcpy(c.profile.pathway_option,"B");
 c.completed_count=1;
 strcpy(c.completed[0].course_code,"DAI3069");
 strcpy(c.completed[0].name,"개별연구(주제 예시)");
 c.completed[0].passed=1;c.completed[0].earned_half=2;
 c.completed[0].recognized_major_half=2;c.completed[0].recognized_prof_half=0;
 assert(ds_build_context(&d,&c,err,sizeof err));
 assert(c.already_completed[ds_find_course(&d,"SPECIAL_RESEARCH")]);
 /* Completed course is filtered by already_completed even though group is path-B allowed. */
 DS_Plan cp;sample(&d,&cp,0);cp.count--; /* capstone 2 omitted, research already completed */
 assert(plan_validate_hard(&d,&c,&cp,&m,&ah)==PLAN_PASS);
 add(&d,&cp,"SPECIAL_RESEARCH",3);
 assert(plan_validate_hard(&d,&c,&cp,&m,&ah)==PLAN_FAIL); /* duplicate completed */
 ds_free_context(&c);
 /* A non-1-credit DAI completion must never be silently counted as route B. */
 c.completed[0].earned_half=6;
 assert(!ds_build_context(&d,&c,err,sizeof err));
 ds_free_context(&c);
 puts("[PASS] route B 2025/26: user-confirmed 1-credit DAI group, both term types, correct hard/score handling");
 puts("[PASS] passed 1-credit DAI alias fulfills B; duplicate blocked; non-1-credit DAI rejected");
 puts("[PASS] PDF 25/26 general, 43 groups; 7 individual and 36 mapped module courses per cohort");
 puts("[PASS] flexible module count, system RGTO policy, over-grade 5 and remaining credits");
 puts("[PASS] 2025/26 sections H9, mandatory courses/route A, module filtering, 18-credit cap");
 puts("[PASS] R vector, G graph closure, T MAE, O normalized sections, excess-first comparator");
 lex_free(&m);ds_free(&d);return 0;
}
