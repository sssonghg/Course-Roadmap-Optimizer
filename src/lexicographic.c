#include "lexicographic.h"
#include "csv_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <math.h>

static void seterr(char *dst,size_t cap,const char *message){if(dst&&cap)snprintf(dst,cap,"%s",message);}
static int parse(const char *s,int def){if(!s||!*s)return def;char *end;long n=strtol(s,&end,10);return end==s||*end||n<INT_MIN||n>INT_MAX?def:(int)n;}
static int append(void **p,size_t count,size_t size){void *q=realloc(*p,count*size);if(!q)return 0;*p=q;return 1;}
static int open_csv(CsvFile *f,const char *dir,const char *name,char *err,size_t cap){
 char filename[1024];if(snprintf(filename,sizeof filename,"%s/%s",dir,name)>=(int)sizeof filename){seterr(err,cap,"input path too long");return 0;}
 return csv_open(f,filename,err,cap);
}
static int course_ref(const DS_Dataset *d,const char *subject,const char *code){
 int x=subject&&*subject?ds_find_subject(d,subject):-1;
 return x<0&&code&&*code?ds_find_course(d,code):x;
}
const char *lex_module_name(const LexData *m,int id){return m&&id>=1&&id<=DS_MODULE_COUNT?m->module_name[id]:"UNKNOWN_MODULE";}
int lex_module_for(const LexData *m,int year,int course){
 if(!m||year<2025||year>2026||course<0||(size_t)course>=m->course_count)return 0;
 return m->module_by_year_course[(year-2025)*m->course_count+(size_t)course];
}
void lex_free(LexData *m){if(!m)return;free(m->module_by_year_course);free(m->edges);free(m->external_edges);free(m->recs);free(m->sections);free(m->reach);free(m->offering_mask);memset(m,0,sizeof *m);}
static unsigned char *closure_at(LexData *m,int year,int u,int v){
 return &m->reach[((size_t)(year-2025)*m->course_count+(size_t)u)*m->course_count+(size_t)v];
}
int lex_load(LexData *m,const DS_Dataset *d,const char *source,const char *metrics,char *err,size_t cap){
 memset(m,0,sizeof *m);m->course_count=d->course_count;size_t n=d->course_count;
 m->module_by_year_course=calloc(2*n,sizeof(int));m->sections=calloc(4*n,sizeof(int));
 m->offering_mask=calloc(n,1);m->reach=calloc(2*n*n,1);
 if(!m->module_by_year_course||!m->sections||!m->offering_mask||!m->reach){seterr(err,cap,"out of memory");goto fail;}
 CsvFile f;CsvRow r;int rc;
 if(!open_csv(&f,source,"module_catalog_16.csv",err,cap))goto fail;
 int found[DS_MODULE_COUNT+1]={0};
 while((rc=csv_next(&f,&r,err,cap))==1){
  int id=parse(csv_cell(&f,&r,"module_id"),0);const char *name=csv_cell(&f,&r,"module_name");
  if(id<1||id>DS_MODULE_COUNT||found[id]++||!name[0]){csv_row_free(&r);csv_close(&f);seterr(err,cap,"invalid module catalog");goto fail;}
  snprintf(m->module_name[id],sizeof m->module_name[id],"%s",name);csv_row_free(&r);
 }
 csv_close(&f);if(rc<0)goto fail;
 for(int id=1;id<=DS_MODULE_COUNT;id++)if(found[id]!=1){seterr(err,cap,"missing module ID");goto fail;}
 if(!open_csv(&f,source,"module_membership_2025_2026.csv",err,cap))goto fail;
 while((rc=csv_next(&f,&r,err,cap))==1){
  int year=parse(csv_cell(&f,&r,"entry_year"),0),id=parse(csv_cell(&f,&r,"module_id"),0);
  int ci=ds_find_course(d,csv_cell(&f,&r,"course_code"));
  if(year<2025||year>2026||id<1||id>DS_MODULE_COUNT||ci<0||strcmp(m->module_name[id],csv_cell(&f,&r,"module_name"))){
   csv_row_free(&r);csv_close(&f);seterr(err,cap,"invalid module membership");goto fail;
  }
  int *slot=&m->module_by_year_course[(year-2025)*n+(size_t)ci];
  if(*slot){csv_row_free(&r);csv_close(&f);seterr(err,cap,"course assigned to multiple modules");goto fail;}
  *slot=id;m->module_link_count[year-2025]++;csv_row_free(&r);
 }
 csv_close(&f);if(rc<0)goto fail;
 for(int y=0;y<2;y++)if(m->module_link_count[y]!=36){seterr(err,cap,"PDF §4 requires 36 non-individual module courses per cohort");goto fail;}
 if(!open_csv(&f,metrics,"G_edges_source.csv",err,cap))goto fail;
 while((rc=csv_next(&f,&r,err,cap))==1){
  int year=parse(csv_cell(&f,&r,"entry_year"),0),score=parse(csv_cell(&f,&r,"score_eligible"),0);
  if(year>=2025&&year<=2026&&score){
   int u=course_ref(d,csv_cell(&f,&r,"from_subject_id"),csv_cell(&f,&r,"from_course_code"));
   int v=course_ref(d,csv_cell(&f,&r,"to_subject_id"),csv_cell(&f,&r,"to_course_code"));
   if(u<0||v<0||u==v){csv_row_free(&r);csv_close(&f);seterr(err,cap,"invalid direct G edge");goto fail;}
   if(!append((void**)&m->edges,m->edge_count+1,sizeof *m->edges)){csv_row_free(&r);csv_close(&f);seterr(err,cap,"out of memory");goto fail;}
   LexEdge *e=&m->edges[m->edge_count++];*e=(LexEdge){.year=year,.from=u,.to=v};
   snprintf(e->verification,sizeof e->verification,"%s",csv_cell(&f,&r,"validation_status"));
   *closure_at(m,year,u,v)=1;
  }
  csv_row_free(&r);
 }
 csv_close(&f);if(rc<0)goto fail;
 /* Floyd–Warshall: derive all indirect advisory order relations. */
 for(int year=2025;year<=2026;year++){
  for(size_t k=0;k<n;k++)for(size_t i=0;i<n;i++)if(*closure_at(m,year,(int)i,(int)k))
   for(size_t j=0;j<n;j++)if(*closure_at(m,year,(int)k,(int)j))*closure_at(m,year,(int)i,(int)j)=1;
  for(size_t k=0;k<n;k++)if(*closure_at(m,year,(int)k,(int)k)){
   seterr(err,cap,"advisory G graph contains a cycle; source relationships require review");goto fail;
  }
 }
 if(!open_csv(&f,metrics,"G_general_education_2025_2026.csv",err,cap))goto fail;
 while((rc=csv_next(&f,&r,err,cap))==1){
  int year=parse(csv_cell(&f,&r,"entry_year"),0),to=ds_find_course(d,csv_cell(&f,&r,"to_course_code"));
  if(year<2025||year>2026||to<0){csv_row_free(&r);csv_close(&f);seterr(err,cap,"invalid external G edge");goto fail;}
  if(!append((void**)&m->external_edges,m->external_edge_count+1,sizeof *m->external_edges)){csv_row_free(&r);csv_close(&f);seterr(err,cap,"out of memory");goto fail;}
  LexExternalEdge *e=&m->external_edges[m->external_edge_count++];memset(e,0,sizeof *e);e->year=year;e->to=to;
  snprintf(e->general_course_name,sizeof e->general_course_name,"%s",csv_cell(&f,&r,"general_course_name"));
  snprintf(e->source,sizeof e->source,"%s",csv_cell(&f,&r,"source"));csv_row_free(&r);
 }
 csv_close(&f);if(rc<0)goto fail;
 if(!open_csv(&f,metrics,"T_recommendations_2025_2026.csv",err,cap))goto fail;
 while((rc=csv_next(&f,&r,err,cap))==1){
  int ci=course_ref(d,csv_cell(&f,&r,"subject_id"),csv_cell(&f,&r,"course_code"));
  int policy=parse(csv_cell(&f,&r,"route_index"),-1);
  int lo=parse(csv_cell(&f,&r,"min_year"),-1),hi=parse(csv_cell(&f,&r,"max_year"),-1);
  int gy=parse(csv_cell(&f,&r,"target_year"),-1),term=parse(csv_cell(&f,&r,"target_term"),-1);
  int exact=!strcmp(csv_cell(&f,&r,"rule_type"),"EXACT_CHART");
  if(ci<0||policy<0||(size_t)policy>=d->policy_count||lo<1||hi<lo||hi>4||!exact||gy<1||gy>4||term<1||term>2){
   csv_row_free(&r);csv_close(&f);seterr(err,cap,"PDF T requires exact 2025/2026 chart semester; invalid record");goto fail;
  }
  if(!append((void**)&m->recs,m->rec_count+1,sizeof *m->recs)){csv_row_free(&r);csv_close(&f);seterr(err,cap,"out of memory");goto fail;}
  m->recs[m->rec_count++]=(LexRecommendation){.policy=policy,.course=ci,.min_grade=lo,.max_grade=hi,.target_grade=gy,.target_term=term,.exact_chart=exact};
  csv_row_free(&r);
 }
 csv_close(&f);if(rc<0)goto fail;
 if(!open_csv(&f,metrics,"O_sections_2025_2026_43x4.csv",err,cap))goto fail;
 int *seen=calloc(4*n,sizeof(int));if(!seen){csv_close(&f);seterr(err,cap,"out of memory");goto fail;}
 while((rc=csv_next(&f,&r,err,cap))==1){
  int ci=ds_find_course(d,csv_cell(&f,&r,"course_code"));
  int year=parse(csv_cell(&f,&r,"year"),0),term=parse(csv_cell(&f,&r,"term"),0);
  int count=parse(csv_cell(&f,&r,"sections"),-1);
  if(ci<0||year<2025||year>2026||term<1||term>2||count<0){free(seen);csv_row_free(&r);csv_close(&f);seterr(err,cap,"invalid section record");goto fail;}
  int idx=ci*4+(year-2025)*2+term-1;
  if(seen[idx]++){free(seen);csv_row_free(&r);csv_close(&f);seterr(err,cap,"duplicate section record");goto fail;}
  m->sections[idx]=count;if(count>0)m->offering_mask[ci]|=(unsigned char)(1u<<(term-1));csv_row_free(&r);
 }
 csv_close(&f);
 if(rc<0){free(seen);goto fail;}
 for(size_t i=0;i<4*n;i++)if(seen[i]!=1){free(seen);seterr(err,cap,"missing 2025-2026 section record");goto fail;}
 free(seen);
 /* Route B uses aggregate DAI topic openings ONLY for semester eligibility.
    These counts never become a generic research-section O score. */
 if(!open_csv(&f,metrics,"research_group_offerings_2025_2026.csv",err,cap))goto fail;
 int research=ds_find_course(d,"SPECIAL_RESEARCH"),research_seen[4]={0};
 if(research<0||d->courses[research].credits_half!=2){csv_close(&f);seterr(err,cap,"research group policy missing");goto fail;}
 while((rc=csv_next(&f,&r,err,cap))==1){
  int year=parse(csv_cell(&f,&r,"year"),0),term=parse(csv_cell(&f,&r,"term"),0);
  int groups=parse(csv_cell(&f,&r,"source_group_records"),-1),sections=parse(csv_cell(&f,&r,"source_sections"),-1);
  int codes=parse(csv_cell(&f,&r,"distinct_course_codes"),-1);
  if(year<2025||year>2026||term<1||term>2||groups<0||sections<0||codes<0||
     strcmp(csv_cell(&f,&r,"group_course_id"),"SPECIAL_RESEARCH")||
     strcmp(csv_cell(&f,&r,"all_credits_1"),"yes")||
     research_seen[(year-2025)*2+term-1]++){
    csv_row_free(&r);csv_close(&f);seterr(err,cap,"invalid research term audit");goto fail;
  }
  if(groups>0&&sections>0&&codes>0)m->offering_mask[research]|=(unsigned char)(1u<<(term-1));
  csv_row_free(&r);
 }
 csv_close(&f);if(rc<0)goto fail;
 for(int i=0;i<4;i++)if(research_seen[i]!=1){seterr(err,cap,"research audit missing 2025/26 term");goto fail;}
 return 1;
fail:lex_free(m);return 0;
}
static const LexRecommendation *rec_for(const LexData *m,int policy,int ci){
 for(size_t i=0;i<m->rec_count;i++){if(m->recs[i].policy==policy&&m->recs[i].course==ci)return &m->recs[i];}
 return NULL;
}
static int actual_term(const DS_Profile *p,int off){return (p->start_term-1+off)%2+1;}
static int relative_term(const DS_Profile *p,int off){return 2*(p->current_grade-1)+p->start_term+off;}
static int completed_external(const DS_Context *c,const char *name){
 for(size_t i=0;i<c->completed_count;i++)if(c->completed[i].passed&&
  !strcmp(c->completed[i].name,name))return 1;
 return 0;
}
int lex_score_plan(const DS_Dataset *d,const DS_Context *c,const DS_Plan *p,const LexData *m,LexScore *s,char *err,size_t cap){
 if(!d||!c||!p||!m||!s||!c->in_curriculum||p->count>DS_MAX_PLAN||m->course_count!=d->course_count){seterr(err,cap,"invalid scoring input");return 0;}
 memset(s,0,sizeof *s);s->module_priority_count=c->profile.module_priority_count;
 int *when=malloc(d->course_count*sizeof(int));if(!when){seterr(err,cap,"out of memory");return 0;}
 for(size_t i=0;i<d->course_count;i++)when[i]=c->already_completed[i]?-1:INT_MIN;
 double sumT=0,sumO=0;
 for(size_t j=0;j<p->count;j++){
  int ci=p->choices[j].course_index,off=p->choices[j].semester_offset;
  if(ci<0||(size_t)ci>=d->course_count||off<0||off>=c->profile.semester_count||when[ci]!=INT_MIN||!c->in_curriculum[ci]){
   free(when);seterr(err,cap,"invalid/duplicate/completed course in plan");return 0;
  }
  when[ci]=off;
  const DS_Course *course=&d->courses[ci];if(course->credits_half<0){
   /* Planned research has no generic credit; it cannot be silently scored. */
   s->T_required_courses++;s->O_required_courses++;continue;
  }
  if(!strcmp(course->id,"SPECIAL_RESEARCH"))continue; /* R=not a module; T=no official chart term; O=aggregate topics cannot be compared with normal class sections. */
  int module=lex_module_for(m,c->profile.entry_year,ci);
  for(int k=0;k<c->profile.module_priority_count;k++)if(module&&module==c->profile.module_priority[k])
   s->module_credits_half[k]+=course->credits_half;
  const LexRecommendation *r=rec_for(m,c->policy_index,ci);
  s->T_required_courses++;
  if(r){sumT+=fabs((double)(relative_term(&c->profile,off)-(2*(r->target_grade-1)+r->target_term)));s->T_covered_courses++;}
  int term=actual_term(&c->profile,off);
  int s1=m->sections[ci*4]+m->sections[ci*4+2];
  int s2=m->sections[ci*4+1]+m->sections[ci*4+3];
  int mx=s1>s2?s1:s2;int cnt=term==1?s1:s2;
  s->O_required_courses++;
  if(mx>0){sumO+=(double)cnt/mx;s->O_covered_courses++;}
 }
 for(size_t i=0;i<d->course_count;i++)for(size_t j=0;j<d->course_count;j++){
  if(!m->reach[((size_t)(c->profile.entry_year-2025)*d->course_count+i)*d->course_count+j])continue;
  if(when[i]==INT_MIN||when[j]==INT_MIN||(when[i]==-1&&when[j]==-1))continue;
  s->G_links_eligible++;
  if(when[i]<when[j])s->G_links_satisfied++;
 }
 for(size_t i=0;i<m->external_edge_count;i++){
  const LexExternalEdge *e=&m->external_edges[i];
  if(e->year!=c->profile.entry_year||when[e->to]==INT_MIN||when[e->to]==-1)continue;
  /* External gen-ed courses are pre-completed inputs, not selectable majors. */
  if(completed_external(c,e->general_course_name)){
   s->G_links_eligible++;s->G_links_satisfied++;
   for(size_t v=0;v<d->course_count;v++){
    if((int)v==e->to||when[v]==INT_MIN||when[v]==-1)continue;
    if(m->reach[((size_t)(c->profile.entry_year-2025)*d->course_count+(size_t)e->to)*d->course_count+v]){
     s->G_links_eligible++;s->G_links_satisfied++; /* gen-ed passed prior to this newly assigned downstream major */
    }
   }
  }
 }
 /* Explicit v12 policy for zero-pair roadmap: report 0/0 and G=0, never divide by zero.
    This convention is documented and must be sensitivity-tested for gaming effects. */
 s->G_known=1;s->G=s->G_links_eligible?(double)s->G_links_satisfied/s->G_links_eligible:0.0;
 s->T_known=s->T_covered_courses==s->T_required_courses&&s->T_required_courses>0;
 if(s->T_required_courses==0){s->T_known=1;s->T=0;}
 else s->T=s->T_covered_courses?sumT/s->T_covered_courses:0;
 s->O_known=s->O_covered_courses==s->O_required_courses&&s->O_required_courses>0;
 if(s->O_required_courses==0){s->O_known=1;s->O=0;}
 else s->O=s->O_covered_courses?sumO/s->O_covered_courses:0;
 free(when);return 1;
}
int lex_metric_priority_valid(const char *order){
 if(!order||strlen(order)!=4)return 0;
 unsigned seen=0;
 for(int i=0;i<4;i++){const char *k=strchr("RGTO",order[i]);if(!k)return 0;unsigned v=1u<<(unsigned)(k-"RGTO");if(seen&v)return 0;seen|=v;}
 return seen==15;
}
static int cmp(double a,double b){if(!isfinite(a)||!isfinite(b))return 2;if(a>b+1e-9)return 1;if(a<b-1e-9)return -1;return 0;}
int lex_compare(const LexScore *a,const LexScore *b,const char *priority){
 if(!a||!b||!lex_metric_priority_valid(priority)||a->module_priority_count!=b->module_priority_count)return 2;
 for(int k=0;k<4;k++){
  int outcome=0;
  switch(priority[k]){
   case 'R':for(int j=0;j<a->module_priority_count;j++){outcome=cmp(a->module_credits_half[j],b->module_credits_half[j]);if(outcome)return outcome;}break;
   case 'G':if(!a->G_known||!b->G_known)return 2;outcome=cmp(a->G,b->G);break;
   case 'T':if(!a->T_known||!b->T_known)return 2;outcome=cmp(b->T,a->T);break; /* lower MAE wins */
   case 'O':if(!a->O_known||!b->O_known)return 2;outcome=cmp(a->O,b->O);break;
   default:return 2;
  }
  if(outcome)return outcome;
 }
 return 0;
}
void lex_print_priority_guide(const LexData *m,const DS_Profile *p){
 printf("R: selected official/project module NEW credits in priority order (no NCS, larger is better).\n");
 printf("G: direct+transitive advisory sequencing COMPLIANCE RATIO (larger is better).\n");
 printf("T: mean ABSOLUTE semester distance from curriculum chart (smaller is better).\n");
 printf("O: mean per-course normalized 2025/2026 SECTION COUNT by term (larger is better).\n");
 printf("MODULE CHOICES (%d): ",p->module_priority_count);
 for(int i=0;i<p->module_priority_count;i++)printf("%s%d:%s",i?" > ":"",p->module_priority[i],lex_module_name(m,p->module_priority[i]));
 puts("");
 printf("SYSTEM RGTO ORDER: %s. Hard constraints -> minimum excess credits -> this order.\n",p->metric_priority);
}
void lex_print_score(const LexScore *s){
 printf("  R selected module credits:");for(int i=0;i<s->module_priority_count;i++)printf(" %.1f",s->module_credits_half[i]/2.0);puts("");
 printf("  G = %.4f (%d/%d direct+transitive applicable pairs)",s->G,s->G_links_satisfied,s->G_links_eligible);
 if(s->G_links_eligible==0)printf(" [ZERO-PAIR CONVENTION]");
 puts("");
 if(s->T_known)printf("  T = %.3f mean abs semesters",s->T);else printf("  T = UNKNOWN_DATA");
 printf(" (%d/%d courses)\n",s->T_covered_courses,s->T_required_courses);
 if(s->O_known)printf("  O = %.4f mean normalized sections",s->O);else printf("  O = UNKNOWN_DATA");
 printf(" (%d/%d courses)\n",s->O_covered_courses,s->O_required_courses);
}
