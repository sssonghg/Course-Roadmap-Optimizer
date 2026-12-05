#include "csv_io.h"
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static void errmsg(char *b,size_t z,const char *fmt,...){if(!b||!z)return;va_list v;va_start(v,fmt);vsnprintf(b,z,fmt,v);va_end(v);}
void csv_row_free(CsvRow *r){if(!r)return;for(int i=0;i<r->count;i++)free(r->field[i]);memset(r,0,sizeof(*r));}
static int addch(char **str,size_t *size,size_t *cap,int ch){
 if(*size+1>=*cap){size_t n=*cap?*cap*2:128;if(n>1048576)return 0;char *p=(char*)realloc(*str,n);if(!p)return 0;*str=p;*cap=n;}
 (*str)[(*size)++]=(char)ch;(*str)[*size]=0;return 1;
}
static int push(CsvRow *r,char **str,size_t *len,size_t *cap){
 if(r->count>=CSV_MAX_COLS)return 0;
 if(!*str){*str=(char*)malloc(1);if(!*str)return 0;(*str)[0]=0;}
 r->field[r->count++]=*str;*str=NULL;*len=0;*cap=0;return 1;
}
/* RFC4180-like reader: supports CRLF, UTF-8, commas, doubled quotes and multiline cells. */
static int read_row(FILE *fp,CsvRow *r,char *err,size_t errcap){
 memset(r,0,sizeof *r);char *field=NULL;size_t len=0,cap=0;int ch,seen=0,in_quote=0,after_quote=0,at_field_start=1;
 while((ch=fgetc(fp))!=EOF){seen=1;
  if(in_quote){
   if(ch=='"'){
    int next=fgetc(fp);
    if(next=='"'){if(!addch(&field,&len,&cap,'"'))goto memory;}
    else{in_quote=0;after_quote=1;if(next!=EOF)ungetc(next,fp);}
   }else if(!addch(&field,&len,&cap,ch))goto memory;
   continue;
  }
  if(after_quote){
   if(ch==','){if(!push(r,&field,&len,&cap))goto memory;at_field_start=1;after_quote=0;continue;}
   if(ch=='\n'||ch=='\r'){if(ch=='\r'){int p=fgetc(fp);if(p!='\n'&&p!=EOF)ungetc(p,fp);}break;}
   errmsg(err,errcap,"unexpected character after closing quote");goto malformed;
  }
  if(at_field_start&&ch=='"'){in_quote=1;at_field_start=0;continue;}
  if(ch==','){if(!push(r,&field,&len,&cap))goto memory;at_field_start=1;continue;}
  if(ch=='\n'||ch=='\r'){if(ch=='\r'){int p=fgetc(fp);if(p!='\n'&&p!=EOF)ungetc(p,fp);}break;}
  if(ch=='"'){errmsg(err,errcap,"unquoted double quote inside CSV field");goto malformed;}
  if(!addch(&field,&len,&cap,ch))goto memory;
  at_field_start=0;
 }
 if(!seen){free(field);return 0;}
 if(in_quote){errmsg(err,errcap,"unterminated quoted CSV field");goto malformed;}
 if(!push(r,&field,&len,&cap))goto memory;
 return 1;
 memory:errmsg(err,errcap,"CSV row exceeds capacity or allocation failed");
 malformed:free(field);csv_row_free(r);return -1;
}
int csv_open(CsvFile *f,const char *name,char *err,size_t errcap){
 memset(f,0,sizeof(*f));if(strlen(name)>=sizeof(f->path)){errmsg(err,errcap,"path too long");return 0;}
 strcpy(f->path,name);f->fp=fopen(name,"rb");if(!f->fp){errmsg(err,errcap,"cannot open %s",name);return 0;}
 int rc=read_row(f->fp,&f->header,err,errcap);
 if(rc!=1){errmsg(err,errcap,"CSV is empty or malformed: %s",name);csv_close(f);return 0;}
 if(f->header.count&&strlen(f->header.field[0])>=3&&
  (unsigned char)f->header.field[0][0]==0xEF&&
  (unsigned char)f->header.field[0][1]==0xBB&&
  (unsigned char)f->header.field[0][2]==0xBF)
  memmove(f->header.field[0],f->header.field[0]+3,strlen(f->header.field[0]+3)+1);
 return 1;
}
int csv_next(CsvFile *f,CsvRow *row,char *err,size_t errcap){
 int rc=read_row(f->fp,row,err,errcap);
 if(rc==1){f->record_no++;if(row->count!=f->header.count){errmsg(err,errcap,"column count differs from header in %s row %ld: %d vs %d",f->path,f->record_no,row->count,f->header.count);csv_row_free(row);return -1;}}
 return rc;
}
const char *csv_cell(const CsvFile *f,const CsvRow *row,const char *key){
 for(int i=0;i<f->header.count;i++)if(!strcmp(f->header.field[i],key))return i<row->count?row->field[i]:"";
 return "";
}
void csv_close(CsvFile *f){if(!f)return;if(f->fp)fclose(f->fp);f->fp=NULL;csv_row_free(&f->header);}
void csv_write_str(FILE *f,const char *s){fputc('"',f);if(s)for(;*s;s++){if(*s=='"')fputc('"',f);fputc(*s,f);}fputc('"',f);}
