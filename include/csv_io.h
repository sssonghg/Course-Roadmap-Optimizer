#ifndef COURSE_CSV_IO_H
#define COURSE_CSV_IO_H
#include <stdio.h>
#include <stddef.h>
#define CSV_MAX_COLS 64
typedef struct { char *field[CSV_MAX_COLS]; int count; } CsvRow;
typedef struct { FILE *fp; CsvRow header; char path[1024]; long record_no; } CsvFile;
int csv_open(CsvFile *f, const char *filename, char *err, size_t err_cap);
/* Returns 1 row, 0 EOF, -1 malformed or memory error. */
int csv_next(CsvFile *f, CsvRow *row, char *err, size_t err_cap);
const char *csv_cell(const CsvFile *file, const CsvRow *row, const char *header);
void csv_row_free(CsvRow *row);
void csv_close(CsvFile *file);
void csv_write_str(FILE *f, const char *s);
#endif
