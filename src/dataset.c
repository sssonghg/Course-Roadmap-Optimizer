#include "dataset.h"
#include "csv_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <errno.h>
#include <math.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif
static void msg(char *b,size_t n,const char *f,...){if(!b||!n)return;va_list a;va_start(a,f);vsnprintf(b,n,f,a);va_end(a);}
static void copy(char *dst,size_t cap,const char *src){if(cap){snprintf(dst,cap,"%s",src?src:"");}}
#define CP(dst,val) copy((dst),sizeof(dst),(val))
#define VAL(f,r,k) csv_cell((f),(r),(k))
static int num(const char *s,int def){if(!s||!*s)return def;char *end;long x=strtol(s,&end,10);return *end?def:(int)x;}
static int half(const char *s){if(!s||!*s)return -1;char *end;double x=strtod(s,&end);if(*end||x<0||x>1000)return -1;double y=2*x;return fabs(y-round(y))<.00001?(int)round(y):-1;}
static int yes(const char *s){return !strcmp(s,"yes")||!strcmp(s,"1");}
static int ensure(void **buf,size_t item,size_t count){void *p=realloc(*buf,(count+1)*item);if(!p)return 0;*buf=p;return 1;}
static int open_source(CsvFile *f,const char *dir,const char *file,char *err,size_t cap){char p[1024];if(snprintf(p,sizeof p,"%s/%s",dir,file)>=(int)sizeof p){msg(err,cap,"path too long");return 0;}return csv_open(f,p,err,cap);}
static int get_row(CsvFile *f,CsvRow *r,char *err,size_t cap){int rc=csv_next(f,r,err,cap);if(rc<0){char temp[512];snprintf(temp,sizeof temp,"%.450s",err);msg(err,cap,"%.450s [file %.150s]",temp,f->path);}return rc;}
#define LOAD_BEGIN(filename) CsvFile f; CsvRow r; if(!open_source(&f,dir,filename,err,cap))return 0; int rc;
#define LOAD_EACH while((rc=get_row(&f,&r,err,cap))==1)
#define PUSH(field,countfield,type) if(!ensure((void**)&d->field,sizeof(type),d->countfield)){csv_row_free(&r);csv_close(&f);msg(err,cap,"memory allocation failed");return 0;} type *p=&d->field[d->countfield++];memset(p,0,sizeof(*p));
#define LOAD_END csv_close(&f);if(rc<0)return 0;return 1;
int ds_find_course(const DS_Dataset *d,const char *code){
 if(!strcmp(code,"DAI0000"))return -1; /* legacy pathway placeholder is not a real offered course */
 for(size_t i=0;i<d->course_count;i++)if(!strcmp(code,d->courses[i].id))return (int)i;
 /* DAI research topic codes map to one LOGICAL planning group, not an actual registration code. */
 for(size_t a=0;a<d->special_alias_count;a++)if(!strcmp(code,d->special_aliases[a].code))
  for(size_t i=0;i<d->course_count;i++)if(!strcmp(d->special_aliases[a].subject_id,d->courses[i].subject_id))return (int)i;
 /* When a previous code is not itself in the guide-based catalog, lookup its
    OFFICIALLY marked general-equivalent replacement.  Never normalize retake_only. */
 char canonical[80];
 if(ds_canonical_equivalent(d,code,canonical,sizeof canonical))
  for(size_t i=0;i<d->course_count;i++)if(!strcmp(canonical,d->courses[i].id))return (int)i;
 return -1;
}
int ds_find_subject(const DS_Dataset *d,const char *subject_id){
 for(size_t i=0;i<d->course_count;i++)if(!strcmp(subject_id,d->courses[i].subject_id))return (int)i;
 return -1;
}
int ds_find_policy(const DS_Dataset *d,int year,const char *transfer,const char *program,const char *scope){for(size_t i=0;i<d->policy_count;i++){const DS_Policy *p=&d->policies[i];if(p->entry_year==year&&!strcmp(transfer,p->transfer)&&!strcmp(program,p->program)&&!strcmp(scope,p->scope))return (int)i;}return -1;}
static int route_idx(const DS_Dataset *d,const CsvFile *f,const CsvRow *r){return ds_find_policy(d,num(VAL(f,r,"entry_year"),0),VAL(f,r,"transferred_to_computer_ai"),VAL(f,r,"program_type"),VAL(f,r,"major_scope"));}
int ds_canonical_equivalent(const DS_Dataset *d,const char *code,char *out,size_t cap){copy(out,cap,code);int changed=0;for(int k=0;k<16;k++){int hit=0;for(size_t i=0;i<d->equivalence_count;i++){const DS_Equivalence *e=&d->equivalences[i];if(e->normalization_allowed&&!strcmp(e->rule,"general_equivalent")&&!strcmp(e->old_code,out)){copy(out,cap,e->new_code);hit=1;changed=1;break;}}if(!hit)break;}return changed;}
static int load_policies(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("graduation_policy_routes.csv")
 LOAD_EACH{PUSH(policies,policy_count,DS_Policy);p->entry_year=num(VAL(&f,&r,"entry_year"),0);CP(p->transfer,VAL(&f,&r,"transferred_to_computer_ai"));CP(p->program,VAL(&f,&r,"program_type"));CP(p->scope,VAL(&f,&r,"major_scope"));CP(p->policy_id,VAL(&f,&r,"policy_id"));CP(p->route_status,VAL(&f,&r,"route_status"));p->major_min_half=-1;p->design_min_half=-1;p->professional_min_pct=-1;p->required_credit_min_half=-1;p->elective_credit_min_half=-1;p->required_course_count=-1;csv_row_free(&r);}
 LOAD_END
}
static int load_requirements(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("graduation_requirements.csv")
 LOAD_EACH{int ix=route_idx(d,&f,&r);if(ix<0){csv_row_free(&r);csv_close(&f);msg(err,cap,"requirements route is missing");return 0;}DS_Policy*p=&d->policies[ix];p->major_min_half=half(VAL(&f,&r,"major_total_min"));p->design_min_half=half(VAL(&f,&r,"design_credit_min"));p->professional_min_pct=num(VAL(&f,&r,"major_professional_min_ratio_percent"),-1);p->required_credit_min_half=half(VAL(&f,&r,"major_required_credit_min_verified"));p->elective_credit_min_half=half(VAL(&f,&r,"major_elective_credit_min_explicit"));p->required_course_count=num(VAL(&f,&r,"required_course_count"),-1);CP(p->required_course_rule,VAL(&f,&r,"required_course_rule"));CP(p->thesis_rule,VAL(&f,&r,"thesis_rule"));csv_row_free(&r);}
 LOAD_END
}
static int load_courses(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("course_catalog_master.csv")
 LOAD_EACH{PUSH(courses,course_count,DS_Course);CP(p->id,VAL(&f,&r,"course_id"));CP(p->subject_id,VAL(&f,&r,"subject_id"));CP(p->name,VAL(&f,&r,"name_variants"));CP(p->credit_status,VAL(&f,&r,"credit_status"));p->credits_half=!strcmp(p->credit_status,"unique_confirmed_in_sources")?half(VAL(&f,&r,"credit_candidate")):-1;csv_row_free(&r);}
 LOAD_END
}
/* User-confirmed, project-adopted design policy; not NCS or generic topic inference. */
static int load_research_group_policy(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("research_group_policy_2025_2026.csv")
 int count=0;
 LOAD_EACH{
  int ix=ds_find_course(d,VAL(&f,&r,"group_course_id"));
  if(ix<0||strcmp(VAL(&f,&r,"group_course_id"),"SPECIAL_RESEARCH")||
    strcmp(VAL(&f,&r,"subject_id"),"SUBJ057")||
    strcmp(VAL(&f,&r,"eligible_prefix"),"DAI")||
    strcmp(VAL(&f,&r,"pathway"),"B")||
    strcmp(VAL(&f,&r,"R_T_O_handling"),"exclude_R_T_O")||
    half(VAL(&f,&r,"credits"))!=2||count++){
   csv_row_free(&r);csv_close(&f);msg(err,cap,"invalid research planning group policy");return 0;
  }
  DS_Course *group=&d->courses[ix];
  group->credits_half=2;
  CP(group->credit_status,"user_confirmed_group_1cr_not_actual_registration_code");
  csv_row_free(&r);
 }
 csv_close(&f);if(rc<0)return 0;
 if(count!=1){msg(err,cap,"one research planning group policy required");return 0;}
 return 1;
}
static int load_design_rules(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("design_course_rules.csv")
 int found=0;
 LOAD_EACH{
  const char *code=VAL(&f,&r,"course_id"),*sid=VAL(&f,&r,"subject_id"),*rule=VAL(&f,&r,"design_recognition_rule");
  int ix=ds_find_course(d,code);
  if(ix<0||strcmp(rule,"full_course_credit")||strcmp(d->courses[ix].subject_id,sid)||
     d->courses[ix].is_design_course||d->courses[ix].credits_half<=0||!strcmp(code,"SPECIAL_RESEARCH")){
   csv_row_free(&r);csv_close(&f);msg(err,cap,"invalid or duplicate design rule: %s",code);return 0;
  }
  d->courses[ix].is_design_course=1;
  d->courses[ix].design_credits_half=d->courses[ix].credits_half;
  found++;csv_row_free(&r);
 }
 csv_close(&f);if(rc<0)return 0;
 if(found!=4){msg(err,cap,"design rules must list exactly four course groups; found %d",found);return 0;}
 return 1;
}
static int load_special_aliases(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("special_course_aliases.csv")
 LOAD_EACH{PUSH(special_aliases,special_alias_count,DS_SpecialAlias);CP(p->code,VAL(&f,&r,"course_id"));CP(p->name,VAL(&f,&r,"course_name"));CP(p->subject_id,VAL(&f,&r,"subject_id"));csv_row_free(&r);}
 LOAD_END
}
static int load_equivalences(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("official_course_equivalence.csv")
 LOAD_EACH{PUSH(equivalences,equivalence_count,DS_Equivalence);CP(p->old_code,VAL(&f,&r,"old_course_id"));CP(p->new_code,VAL(&f,&r,"new_course_id"));CP(p->rule,VAL(&f,&r,"recognition_rule"));p->normalization_allowed=yes(VAL(&f,&r,"normalization_allowed"));csv_row_free(&r);}
 LOAD_END
}
static int load_required(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("required_courses.csv")
 LOAD_EACH{PUSH(required,required_count,DS_Required);p->policy_index=route_idx(d,&f,&r);CP(p->name,VAL(&f,&r,"required_course_name"));CP(p->source_code,VAL(&f,&r,"source_course_id"));CP(p->equivalent_code,VAL(&f,&r,"official_equivalent_new_course_id"));CP(p->validation,VAL(&f,&r,"validation_status"));if(p->policy_index<0){csv_row_free(&r);csv_close(&f);msg(err,cap,"orphan required course");return 0;}csv_row_free(&r);}
 LOAD_END
}
static int load_curriculum(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("curriculum_by_entry_year.csv")
 LOAD_EACH{PUSH(curriculum,curriculum_count,DS_Curriculum);p->policy_index=route_idx(d,&f,&r);CP(p->course_code,VAL(&f,&r,"course_id"));CP(p->course_name,VAL(&f,&r,"course_name"));CP(p->category,VAL(&f,&r,"curriculum_category"));CP(p->eligible,VAL(&f,&r,"major_eligibility"));CP(p->general_requirement,VAL(&f,&r,"general_requirement"));CP(p->advanced_requirement,VAL(&f,&r,"advanced_requirement"));CP(p->curriculum_term,VAL(&f,&r,"curriculum_offered_term"));p->recommended_year=num(VAL(&f,&r,"recommended_year"),-1);p->recommended_term=num(VAL(&f,&r,"recommended_term"),-1);if(p->policy_index<0){csv_row_free(&r);csv_close(&f);msg(err,cap,"orphan curriculum course");return 0;}csv_row_free(&r);}
 LOAD_END
}
static int load_offerings(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("course_offerings_2023_2026.csv")
 LOAD_EACH{PUSH(offerings,offering_count,DS_Offering);p->year=num(VAL(&f,&r,"year"),0);p->term=num(VAL(&f,&r,"term"),0);CP(p->canonical_code,VAL(&f,&r,"canonical_course_id"));CP(p->source_codes,VAL(&f,&r,"course_ids"));CP(p->flag,VAL(&f,&r,"flag"));int ix=ds_find_course(d,p->canonical_code);if(ix>=0&&p->term>=1&&p->term<=2)d->courses[ix].historical_term_mask|=(1u<<(p->term-1)); /* Historical source codes may include aliases separated by semicolons. */
 if(p->term>=1&&p->term<=2){char ids[sizeof(p->source_codes)];copy(ids,sizeof ids,p->source_codes);char *token=strtok(ids,";");while(token){int ci=ds_find_course(d,token);if(ci>=0)d->courses[ci].historical_term_mask|=(1u<<(p->term-1));token=strtok(NULL,";");}}csv_row_free(&r);}
 LOAD_END
}
static int load_pathways(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("graduation_pathways.csv")
 LOAD_EACH{PUSH(pathways,pathway_count,DS_Pathway);p->policy_index=route_idx(d,&f,&r);CP(p->path_group,VAL(&f,&r,"path_group"));CP(p->option_id,VAL(&f,&r,"option_id"));CP(p->must_complete,VAL(&f,&r,"must_complete"));CP(p->ordering,VAL(&f,&r,"ordering"));CP(p->status,VAL(&f,&r,"status"));if(p->policy_index<0){csv_row_free(&r);csv_close(&f);msg(err,cap,"orphan pathway");return 0;}csv_row_free(&r);}
 LOAD_END
}
static int load_additional_rules(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("graduation_additional_rules.csv")
 LOAD_EACH{PUSH(additional_rules,additional_rule_count,DS_AdditionalRule);p->policy_index=route_idx(d,&f,&r);CP(p->rule_id,VAL(&f,&r,"rule_id"));CP(p->rule_value,VAL(&f,&r,"rule_value"));CP(p->validation,VAL(&f,&r,"validation"));if(p->policy_index<0){csv_row_free(&r);csv_close(&f);msg(err,cap,"orphan additional rule");return 0;}csv_row_free(&r);}
 LOAD_END
}
static int load_recognition(DS_Dataset*d,const char*dir,char*err,size_t cap){
 LOAD_BEGIN("major_credit_recognition_policies.csv")
 LOAD_EACH{PUSH(recognition,recognition_count,DS_Recognition);p->policy_index=route_idx(d,&f,&r);CP(p->prefix,VAL(&f,&r,"course_prefix"));CP(p->recognition_rule,VAL(&f,&r,"recognition_rule"));if(p->policy_index<0){csv_row_free(&r);csv_close(&f);msg(err,cap,"orphan recognition rule");return 0;}csv_row_free(&r);}
 LOAD_END
}
void ds_free(DS_Dataset*d){if(!d)return;free(d->courses);free(d->special_aliases);free(d->policies);free(d->required);free(d->curriculum);free(d->offerings);free(d->equivalences);free(d->pathways);free(d->additional_rules);free(d->recognition);memset(d,0,sizeof(*d));}
int ds_load(DS_Dataset*d,const char*dir,char*err,size_t cap){
 memset(d,0,sizeof(*d));
 if(!load_policies(d,dir,err,cap)||!load_requirements(d,dir,err,cap)||
    !load_courses(d,dir,err,cap)||!load_research_group_policy(d,dir,err,cap)||!load_design_rules(d,dir,err,cap)||
    !load_special_aliases(d,dir,err,cap)||!load_equivalences(d,dir,err,cap)||
    !load_required(d,dir,err,cap)||!load_curriculum(d,dir,err,cap)||
    !load_offerings(d,dir,err,cap)||!load_pathways(d,dir,err,cap)||
    !load_additional_rules(d,dir,err,cap)||!load_recognition(d,dir,err,cap)){
   ds_free(d);return 0;
 }
 if(d->course_count!=43||d->policy_count!=2){msg(err,cap,"v13 requires exactly 43 groups and 2 2025/2026 general routes");ds_free(d);return 0;}
 for(size_t i=0;i<d->policy_count;i++)if(d->policies[i].entry_year<2025||d->policies[i].entry_year>2026){msg(err,cap,"unsupported cohort");ds_free(d);return 0;}
 return 1;
}
static int mkdir_one(const char *path){
#ifdef _WIN32
 int rc=_mkdir(path);
#else
 int rc=mkdir(path,0777);
#endif
 return rc==0||errno==EEXIST;
}
static FILE* out(const char*dir,const char*name,char*err,size_t cap){char path[1024];snprintf(path,sizeof path,"%s/%s",dir,name);FILE*f=fopen(path,"wb");if(!f){msg(err,cap,"cannot write %s",path);return NULL;}if(strstr(name,".csv"))fwrite("\xEF\xBB\xBF",1,3,f);return f;}
static void cell(FILE*f,const char*s,int last){csv_write_str(f,s);fputc(last?'\n':',',f);}
static void integer(FILE*f,int n,int last){if(n==DS_UNKNOWN){if(last)fputc('\n',f);else fputc(',',f);}else fprintf(f,last?"%d\n":"%d,",n);}
static void halfval(FILE*f,int n,int last){if(n<0){fputc(last?'\n':',',f);}else fprintf(f,last?"%.1f\n":"%.1f,",n/2.0);}
int ds_export(const DS_Dataset*d,const char*dir,char*err,size_t cap){if(!mkdir_one(dir)){msg(err,cap,"cannot create %s",dir);return 0;}FILE*f;
 f=out(dir,"dataset_courses.csv",err,cap);if(!f)return 0;
 fprintf(f,"course_id,course_name,credits,credit_status,historical_term_1,historical_term_2,subject_id,is_design_course,design_credits,design_recognition_rule\n");
 for(size_t i=0;i<d->course_count;i++){
  const DS_Course*c=&d->courses[i];cell(f,c->id,0);cell(f,c->name,0);
  halfval(f,c->credits_half,0);cell(f,c->credit_status,0);
  fprintf(f,"%d,%d,",!!(c->historical_term_mask&1),!!(c->historical_term_mask&2));
  cell(f,c->subject_id,0);fprintf(f,"%d,",c->is_design_course);
  halfval(f,c->design_credits_half,0);cell(f,c->is_design_course?"full_course_credit":"not_design",1);
 }
 fclose(f);
 f=out(dir,"dataset_design_courses.csv",err,cap);if(!f)return 0;
 fprintf(f,"course_id,course_name,credits,design_credits,design_recognition_rule,source_basis\n");
 for(size_t i=0;i<d->course_count;i++)if(d->courses[i].is_design_course){
  const DS_Course *c=&d->courses[i];cell(f,c->id,0);cell(f,c->name,0);
  halfval(f,c->credits_half,0);halfval(f,c->design_credits_half,0);
  cell(f,"full_course_credit",0);cell(f,"user_confirmed_2026-11-26",1);
 }
 fclose(f);
 f=out(dir,"dataset_policies.csv",err,cap);if(!f)return 0;fprintf(f,"route_index,entry_year,transferred_to_computer_ai,program_type,major_scope,policy_id,route_status,major_min_credits,professional_min_pct,design_min_credits,required_credit_min,explicit_elective_credit_min,required_course_count,required_course_rule,thesis_rule\n");for(size_t i=0;i<d->policy_count;i++){const DS_Policy*p=&d->policies[i];fprintf(f,"%zu,%d,",i,p->entry_year);cell(f,p->transfer,0);cell(f,p->program,0);cell(f,p->scope,0);cell(f,p->policy_id,0);cell(f,p->route_status,0);halfval(f,p->major_min_half,0);integer(f,p->professional_min_pct,0);halfval(f,p->design_min_half,0);halfval(f,p->required_credit_min_half,0);halfval(f,p->elective_credit_min_half,0);integer(f,p->required_course_count,0);cell(f,p->required_course_rule,0);cell(f,p->thesis_rule,1);}fclose(f);
 f=out(dir,"dataset_curriculum.csv",err,cap);if(!f)return 0;fprintf(f,"route_index,course_id,course_name,category,major_eligibility,general_requirement,advanced_requirement,reference_term,recommended_year,recommended_term,course_in_catalog\n");for(size_t i=0;i<d->curriculum_count;i++){const DS_Curriculum*p=&d->curriculum[i];fprintf(f,"%d,",p->policy_index);cell(f,p->course_code,0);cell(f,p->course_name,0);cell(f,p->category,0);cell(f,p->eligible,0);cell(f,p->general_requirement,0);cell(f,p->advanced_requirement,0);cell(f,p->curriculum_term,0);integer(f,p->recommended_year,0);integer(f,p->recommended_term,0);fprintf(f,"%d\n",ds_find_course(d,p->course_code)>=0);}fclose(f);
 /* One record per (academic route, guide-defined logical course). 2024 cross-year source rows can duplicate a subject. */
 f=out(dir,"dataset_guide_route_subjects.csv",err,cap);if(!f)return 0;
 fprintf(f,"route_index,entry_year,transfer,program,subject_id,representative_course_code,guide_name,source_rows,required_by_route\n");
 int route_subject_count=0;
 for(size_t pi=0;pi<d->policy_count;pi++)for(size_t ci=0;ci<d->course_count;ci++){
   int count=0,required=0;
   for(size_t ki=0;ki<d->curriculum_count;ki++){
    const DS_Curriculum*x=&d->curriculum[ki];
    if(x->policy_index!=(int)pi||ds_find_course(d,x->course_code)!=(int)ci)continue;
    count++;
    if(!strcmp(!strcmp(d->policies[pi].program,"general")?x->general_requirement:x->advanced_requirement,"required"))required=1;
   }
   if(!count)continue;
   fprintf(f,"%zu,%d,",pi,d->policies[pi].entry_year);cell(f,d->policies[pi].transfer,0);cell(f,d->policies[pi].program,0);
   cell(f,d->courses[ci].subject_id,0);cell(f,d->courses[ci].id,0);cell(f,d->courses[ci].name,0);
   fprintf(f,"%d,%d\n",count,required);route_subject_count++;
 }
 fclose(f);
 f=out(dir,"dataset_required.csv",err,cap);if(!f)return 0;fprintf(f,"route_index,course_name,source_course_id,official_equivalent_new_course_id,validation_status\n");for(size_t i=0;i<d->required_count;i++){const DS_Required*p=&d->required[i];fprintf(f,"%d,",p->policy_index);cell(f,p->name,0);cell(f,p->source_code,0);cell(f,p->equivalent_code,0);cell(f,p->validation,1);}fclose(f);
 f=out(dir,"dataset_offerings_history.csv",err,cap);if(!f)return 0;fprintf(f,"year,term,canonical_course_id,source_course_ids,flag\n");for(size_t i=0;i<d->offering_count;i++){const DS_Offering*p=&d->offerings[i];fprintf(f,"%d,%d,",p->year,p->term);cell(f,p->canonical_code,0);cell(f,p->source_codes,0);cell(f,p->flag,1);}fclose(f);
 /* Guide-based offering history: historical only, not a future guarantee. */
 f=out(dir,"dataset_guide_offerings_history.csv",err,cap);if(!f)return 0;
 fprintf(f,"subject_id,representative_course_code,year,term,source_row_count,historical_only\n");
 int scoped_offering_count=0;
 for(size_t ci=0;ci<d->course_count;ci++)for(int year=2023;year<=2026;year++)for(int term=1;term<=2;term++){
  int count=0;
  for(size_t oi=0;oi<d->offering_count;oi++){
   const DS_Offering*x=&d->offerings[oi];if(x->year!=year||x->term!=term)continue;
   int match=ds_find_course(d,x->canonical_code)==(int)ci;
   if(!match){char buf[sizeof(x->source_codes)];copy(buf,sizeof buf,x->source_codes);
    char*token=strtok(buf,";");while(token){if(ds_find_course(d,token)==(int)ci){match=1;break;}token=strtok(NULL,";");}}
   if(match)count++;
  }
  if(count){cell(f,d->courses[ci].subject_id,0);cell(f,d->courses[ci].id,0);fprintf(f,"%d,%d,%d,1\n",year,term,count);scoped_offering_count++;}
 }
 fclose(f);
 f=out(dir,"dataset_special_group_aliases.csv",err,cap);if(!f)return 0;
 fprintf(f,"original_course_code,original_course_name,subject_id,logical_group_name,group_only_not_credit_equivalence\n");
 for(size_t i=0;i<d->special_alias_count;i++){const DS_SpecialAlias*a=&d->special_aliases[i];cell(f,a->code,0);cell(f,a->name,0);cell(f,a->subject_id,0);cell(f,"개별연구",0);fprintf(f,"1\n");}fclose(f);
 f=out(dir,"dataset_special_group_routes.csv",err,cap);if(!f)return 0;
 fprintf(f,"route_index,entry_year,transfer,program,subject_id,route_usage,automatic_credit_recognition\n");
 for(size_t p=0;p<d->policy_count;p++){
  int research_req=0,research_path=0;
  for(size_t i=0;i<d->required_count;i++)if(d->required[i].policy_index==(int)p&&strstr(d->required[i].name,"개별연구"))research_req=1;
  for(size_t i=0;i<d->pathway_count;i++)if(d->pathways[i].policy_index==(int)p&&strstr(d->pathways[i].must_complete,"DAI0000"))research_path=1;
  if(!research_req&&!research_path)continue;
  fprintf(f,"%zu,%d,",p,d->policies[p].entry_year);cell(f,d->policies[p].transfer,0);cell(f,d->policies[p].program,0);cell(f,"SUBJ057",0);cell(f,research_req?"REQUIRED_RESEARCH_1_2_RULE":"PATHWAY_OPTION",0);fprintf(f,"USER_CONFIRMED_DAI_1_CREDIT_ONE_TOPIC\n");
 }
 fclose(f);
 f=out(dir,"dataset_equivalences.csv",err,cap);if(!f)return 0;fprintf(f,"old_course_id,new_course_id,recognition_rule,normalization_allowed\n");for(size_t i=0;i<d->equivalence_count;i++){const DS_Equivalence*p=&d->equivalences[i];cell(f,p->old_code,0);cell(f,p->new_code,0);cell(f,p->rule,0);fprintf(f,"%d\n",p->normalization_allowed);}fclose(f);
 f=out(dir,"dataset_pathways.csv",err,cap);if(!f)return 0;fprintf(f,"route_index,path_group,option_id,must_complete,ordering,validation_status\n");for(size_t i=0;i<d->pathway_count;i++){const DS_Pathway*p=&d->pathways[i];fprintf(f,"%d,",p->policy_index);cell(f,p->path_group,0);cell(f,p->option_id,0);cell(f,p->must_complete,0);cell(f,p->ordering,0);cell(f,p->status,1);}fclose(f);
 f=out(dir,"dataset_additional_rules.csv",err,cap);if(!f)return 0;fprintf(f,"route_index,rule_id,rule_value,validation\n");for(size_t i=0;i<d->additional_rule_count;i++){const DS_AdditionalRule*p=&d->additional_rules[i];fprintf(f,"%d,",p->policy_index);cell(f,p->rule_id,0);cell(f,p->rule_value,0);cell(f,p->validation,1);}fclose(f);
 f=out(dir,"dataset_credit_recognition.csv",err,cap);if(!f)return 0;fprintf(f,"route_index,course_prefix,recognition_rule\n");for(size_t i=0;i<d->recognition_count;i++){const DS_Recognition*p=&d->recognition[i];fprintf(f,"%d,",p->policy_index);cell(f,p->prefix,0);cell(f,p->recognition_rule,1);}fclose(f);
 f=out(dir,"DATA_QUALITY.txt",err,cap);if(!f)return 0;int missing=0,conflicts=0;for(size_t i=0;i<d->course_count;i++){if(d->courses[i].credits_half<0)missing++;if(strstr(d->courses[i].credit_status,"conflicting"))conflicts++;}
 fprintf(f,"V13: 2025/2026 general academic routes; route B accepts one 1-credit DAI research topic; group is NOT real registration code.\n");
 fprintf(f,"Academic routes=%zu; active course groups=%zu; research group counts as one and is not in any module.\n",d->policy_count,d->course_count);
 fprintf(f,"Credits unknown=%d, conflicting=%d; curriculum records=%zu; offerings history=%zu; equivalences=%zu; pathways=%zu.\n",missing,conflicts,d->curriculum_count,d->offering_count,d->equivalence_count,d->pathway_count);
 fprintf(f,"Route-subject pairs=%d; historical offering observations=%d.\n",route_subject_count,scoped_offering_count);
 fprintf(f,"Historical offerings 2023..2026 do not guarantee future availability. Graduation validation is MAJOR_ONLY, not registrar certification.\n");
 fclose(f);return 1;
}
