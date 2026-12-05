#include "csv_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
static char buf[512];
static void ask(const char *msg,char *out,size_t n,const char *def){
 printf("%s [%s]: ",msg,def?def:"");fflush(stdout);
 if(!fgets(buf,sizeof buf,stdin)){snprintf(out,n,"%s",def?def:"");return;}
 buf[strcspn(buf,"\r\n")]=0;const char *src=buf[0]?buf:(def?def:"");
 size_t used=strlen(src);if(used>=n)used=n-1;memcpy(out,src,used);out[used]=0;
}
static int num(const char *s){if(!s||!*s)return -1;char *end;long x=strtol(s,&end,10);return end==s||*end?-1:(int)x;}
static int safe(const char *s){for(;*s;s++)if(!isalnum((unsigned char)*s)&&*s!='_'&&*s!='-')return 0;return 1;}
static void show_menu(const char *path){
 CsvFile f;CsvRow r;char e[256]={0};if(!csv_open(&f,path,e,sizeof e)){fprintf(stderr,"MODULE DATA: %s\n",e);return;}
 puts("\n=== 16 school/project module choices; select 1..16 in preference order ===");int rc;
 while((rc=csv_next(&f,&r,e,sizeof e))==1){printf("%2s. %s (%s courses)\n",csv_cell(&f,&r,"module_id"),csv_cell(&f,&r,"module_name"),csv_cell(&f,&r,"course_count"));csv_row_free(&r);}
 csv_close(&f);
}
int main(int argc,char **argv){
 const char *dest=argc>1?argv[1]:"data/examples/student_profile_user.csv";
 const char *catalog=argc>2?argv[2]:"data/source/module_catalog_16.csv";
 char id[80],entry[12],grade[12],rem[20],mods[128],metric[16],start[20],term[12],sems[16],limit[16],path[12];
 puts("2025-2026 GENERAL curriculum / PDF based major roadmap / C11");
 puts("Major graduation requirements are mandatory; avoid over-credits BEFORE comparing user RGTO preferences.");
 show_menu(catalog);
 ask("Student ID (ASCII alphanumeric)",id,sizeof id,"USER_001");
 ask("Entry year 2025/2026",entry,sizeof entry,"2025");
 ask("Current grade at planned start (1..12)",grade,sizeof grade,"3");
 ask("Remaining major credits (user verified; e.g. 24)",rem,sizeof rem,"24");
 ask("Preferred module IDs (semicolon separated, 1..16, any count)",mods,sizeof mods,"7;9;10");
 puts("\n=== User RGTO priority ===");
 puts("R: selected-module NEW credit vector (max); G: direct/transitive advisory order rate (max)");
 puts("T: average absolute recommended-term deviation (min); O: normalized 2025/26 section choice (max)");
 ask("RGTO order (4 letters, no duplicates)",metric,sizeof metric,"RGTO");
 for(size_t i=0;metric[i];i++)metric[i]=(char)toupper((unsigned char)metric[i]);
 ask("Calendar year of starting term",start,sizeof start,"2027");
 ask("Starting semester 1/2",term,sizeof term,"1");
 ask("Number of semesters (1..16)",sems,sizeof sems,"4");
 ask("Max major credits in each term (1..18)",limit,sizeof limit,"18");
 ask("Graduation route A (capstone1,2) or B (capstone1,research)",path,sizeof path,"A");
 int picked[16]={0},n=0;char tmp[128];snprintf(tmp,sizeof tmp,"%s",mods);char *t=strtok(tmp,"; ");
 while(t){int k=num(t);if(k<1||k>16||picked[k-1]||n>=16){fprintf(stderr,"Bad module preference: %s\n",t);return 1;}picked[k-1]=1;n++;t=strtok(NULL,"; ");}
 if(!n||!safe(id)||(num(entry)!=2025&&num(entry)!=2026)||num(grade)<1||num(grade)>12||
 num(rem)<0||num(start)<num(entry)||num(term)<1||num(term)>2||num(sems)<1||num(sems)>16||
 num(limit)<1||num(limit)>18||(strcmp(path,"A")&&strcmp(path,"B"))||strlen(metric)!=4||strspn(metric,"RGTO")!=4){
  fprintf(stderr,"Invalid input; CSV NOT saved.\n");return 1;
 }
 for(int i=0;i<4;i++)for(int j=0;j<i;j++)if(metric[i]==metric[j]){fprintf(stderr,"Duplicate RGTO character.\n");return 1;}
 FILE *f=fopen(dest,"wb");if(!f){perror("profile output");return 2;}
 fprintf(f,"student_id,entry_year,current_grade,transferred_to_computer_ai,program_type,major_scope,remaining_major_credits,module_priority_ids,metric_priority_order,plan_start_year,plan_start_term,plan_semester_count,max_major_credits_per_term,pathway_option\n");
 fprintf(f,"%s,%s,%s,not_applicable,general,single_major,%s,%s,%s,%s,%s,%s,%s,%s\n",id,entry,grade,rem,mods,metric,start,term,sems,limit,path);
 fclose(f);printf("Saved %s, modules=%s, RGTO=%s, remaining credits=%s.\n",dest,mods,metric,rem);
 puts("Edit data/examples/completed_courses_user.csv to list previously passed courses.\n");return 0;
}
