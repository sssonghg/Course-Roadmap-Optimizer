#include "dataset.h"
#include <stdio.h>
#include <string.h>
int main(int argc,char**argv){const char*in=argc>1?argv[1]:"data/source";const char*out=argc>2?argv[2]:"generated";DS_Dataset d;char err[1024]={0};if(!ds_load(&d,in,err,sizeof(err))){fprintf(stderr,"LOAD ERROR: %s\n",err);return 1;}
 printf("[C loader] courses=%zu routes=%zu curriculum=%zu offerings=%zu equivalences=%zu (official module R in the separate 16-module dataset)\n",d.course_count,d.policy_count,d.curriculum_count,d.offering_count,d.equivalence_count);
 printf("[C loader] active cohorts=2025/2026; user max MAJOR credits/term <=18; PDF remaining credits input; entry year/current grade separate\n");
 if(!ds_export(&d,out,err,sizeof(err))){fprintf(stderr,"EXPORT ERROR: %s\n",err);ds_free(&d);return 2;}printf("[C loader] output: %s\n",out);
 if(argc==6){DS_Context ctx={0};if(!ds_load_profile(argv[3],&ctx.profile,err,sizeof err)||!ds_load_completed(argv[4],ctx.profile.student_id,&ctx,err,sizeof err)||!ds_build_context(&d,&ctx,err,sizeof err)||!ds_export_context(&d,&ctx,argv[5],err,sizeof err)){fprintf(stderr,"PROFILE ERROR: %s\n",err);ds_free_context(&ctx);ds_free(&d);return 3;}printf("[C loader] profile dataset: %s, student: %s\n",argv[5],ctx.profile.student_id);ds_free_context(&ctx);}
 else if(argc>3){fprintf(stderr,"usage: dataset_builder [source_csv_dir] [generated_dir] [profile_csv] [completed_csv] [profile_outdir]\n");ds_free(&d);return 4;}
 ds_free(&d);return 0;}
