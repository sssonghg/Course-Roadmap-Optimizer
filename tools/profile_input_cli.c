#include "csv_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>
static char buf[512];
static void ask(const char *msg,char *out,size_t n,const char *def){
 printf("%s [%s]: ",msg,def?def:"");fflush(stdout);
 if(!fgets(buf,sizeof buf,stdin)){snprintf(out,n,"%s",def?def:"");return;}
 buf[strcspn(buf,"\r\n")]=0;
 char *begin=buf;while(*begin&&isspace((unsigned char)*begin))begin++;
 char *end=begin+strlen(begin);while(end>begin&&isspace((unsigned char)end[-1]))*--end=0;
 const char *src=*begin?begin:(def?def:"");
 size_t used=strlen(src);if(used>=n)used=n-1;memcpy(out,src,used);out[used]=0;
}
static int num(const char *s){if(!s||!*s)return -1;char *end;long x=strtol(s,&end,10);return end==s||*end?-1:(int)x;}
static int half(const char *s){
 if(!s||!*s)return -1;
 char *end;double value=strtod(s,&end);
 if(end==s||*end||!isfinite(value)||value<0||value>500)return -1;
 double scaled=value*2;int result=(int)(scaled+.5);
 return fabs(scaled-result)<1e-8?result:-1;
}
static int invalid_input(const char *field,const char *value,const char *expected){
 fprintf(stderr,"Invalid %s: \"%s\". Expected %s. CSV NOT saved.\n",field,value,expected);
 return 1;
}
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
 char id[80],entry[12],grade[12],rem[20],mods[128],start[20],term[12],sems[16],limit[16],path[12];
 puts("2025-2026 GENERAL curriculum / PDF based major roadmap / C11");
 puts("Major graduation requirements are mandatory; avoid over-credits BEFORE comparing the system RGTO policy.");
 show_menu(catalog);
 ask("Student ID (ASCII alphanumeric)",id,sizeof id,"USER_001");
 ask("Entry year 2025/2026",entry,sizeof entry,"2025");
 ask("Current grade at planned start (1..12)",grade,sizeof grade,"3");
 ask("Remaining major credits (user verified; e.g. 24)",rem,sizeof rem,"24");
 ask("Preferred module IDs (semicolon separated, 1..16, any count)",mods,sizeof mods,"7;9;10");
 ask("Calendar year of starting term",start,sizeof start,"2027");
 ask("Starting semester 1/2",term,sizeof term,"1");
 ask("Number of semesters (1..16)",sems,sizeof sems,"4");
 ask("Max major credits in each term (0.5..18)",limit,sizeof limit,"18");
 ask("Graduation route A (capstone1,2) or B (capstone1,research)",path,sizeof path,"A");
 int picked[16]={0},n=0;char tmp[128];snprintf(tmp,sizeof tmp,"%s",mods);char *t=strtok(tmp,"; ");
 while(t){int k=num(t);if(k<1||k>16||picked[k-1]||n>=16){fprintf(stderr,"Bad module preference: %s\n",t);return 1;}picked[k-1]=1;n++;t=strtok(NULL,"; ");}
 for(size_t i=0;path[i];i++)path[i]=(char)toupper((unsigned char)path[i]);
 if(!n)return invalid_input("Preferred module IDs",mods,"one or more unique IDs 1..16, separated by semicolons");
 if(!safe(id))return invalid_input("Student ID",id,"ASCII letters, digits, underscore or hyphen");
 if(num(entry)!=2025&&num(entry)!=2026)return invalid_input("Entry year",entry,"2025 or 2026 (supported curricula)");
 if(num(grade)<1||num(grade)>12)return invalid_input("Current grade",grade,"an integer from 1 to 12");
 if(half(rem)<0)return invalid_input("Remaining major credits",rem,"0..500 in 0.5-credit increments, without units");
 if(num(start)<num(entry))return invalid_input("Calendar year of starting term",start,"an integer year not earlier than entry year");
 if(num(term)<1||num(term)>2)return invalid_input("Starting semester",term,"1 or 2");
 if(num(sems)<1||num(sems)>16)return invalid_input("Number of semesters",sems,"an integer from 1 to 16");
 if(half(limit)<1||half(limit)>36)return invalid_input("Max major credits",limit,"0.5..18 in 0.5-credit increments, without units");
 if(strcmp(path,"A")&&strcmp(path,"B"))return invalid_input("Graduation route",path,"A or B");
 FILE *f=fopen(dest,"wb");if(!f){perror("profile output");return 2;}
 fprintf(f,"student_id,entry_year,current_grade,transferred_to_computer_ai,program_type,major_scope,remaining_major_credits,module_priority_ids,plan_start_year,plan_start_term,plan_semester_count,max_major_credits_per_term,pathway_option\n");
 fprintf(f,"%s,%s,%s,not_applicable,general,single_major,%s,%s,%s,%s,%s,%s,%s\n",id,entry,grade,rem,mods,start,term,sems,limit,path);
 fclose(f);printf("Saved %s, modules=%s, remaining credits=%s.\n",dest,mods,rem);
 puts("Edit data/examples/completed_courses_user.csv to list previously passed courses.\n");return 0;
}
