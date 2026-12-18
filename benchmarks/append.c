#define _POSIX_C_SOURCE 200809L
#include "pebbledb/pebbledb.h"
#include "pebbledb/file_storage.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

int main(void) {
    char path[]="/tmp/pebbledb-bench-XXXXXX";
    int fd=mkstemp(path); if (fd<0) return 1; close(fd);
    pdb_file file; pdb_storage storage;
    if (pdb_file_open(&file,path,512,2002,1,&storage)) return 1;
    uint8_t buffer[1024];
    pdb_config cfg={storage,buffer,sizeof(buffer),512,2002,8};
    pdb_db db; if (pdb_open(&db,&cfg,1)) return 1;
    struct timespec start,end;
    clock_gettime(CLOCK_MONOTONIC,&start);
    for (uint64_t i=0;i<1000;i++) if (pdb_put(&db,i,&i,8)) return 1;
    clock_gettime(CLOCK_MONOTONIC,&end);
    double secs=(double)(end.tv_sec-start.tv_sec)+(double)(end.tv_nsec-start.tv_nsec)/1e9;
    printf("1000 durable inserts: %.3f wall seconds (%.0f inserts/s)\n",secs,1000.0/secs);
    if (pdb_close(&db)) return 1;
    unlink(path); return 0;
}
