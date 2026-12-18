#ifndef PEBBLEDB_FILE_STORAGE_H
#define PEBBLEDB_FILE_STORAGE_H
#include "pebbledb.h"

typedef struct { int fd; uint32_t page_size; uint32_t page_count; } pdb_file;
/* create truncates the file; otherwise an existing exact-size file is required. */
pdb_status pdb_file_open(pdb_file *file, const char *path, uint32_t page_size,
                         uint32_t page_count, int create, pdb_storage *storage);
/* Create a new file only; fails if path already exists. */
pdb_status pdb_file_create_exclusive(pdb_file *file, const char *path,
                                     uint32_t page_size, uint32_t page_count,
                                     pdb_storage *storage);
#endif
