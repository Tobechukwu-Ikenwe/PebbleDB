#define _POSIX_C_SOURCE 200809L
#include "pebbledb/file_storage.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static int transfer(int fd, void *buffer, size_t size, off_t offset, int writing) {
    uint8_t *p=buffer;
    while (size) {
        ssize_t n=writing?pwrite(fd,p,size,offset):pread(fd,p,size,offset);
        if (n<0 && errno==EINTR) continue;
        if (n<=0) return -1;
        p+=n; size-=(size_t)n; offset+=n;
    }
    return 0;
}
static int read_page(void *ctx, uint32_t page, void *data) {
    pdb_file *f=ctx;
    if (page>=f->page_count) return -1;
    return transfer(f->fd,data,f->page_size,(off_t)page*f->page_size,0);
}
static int write_page(void *ctx, uint32_t page, const void *data) {
    pdb_file *f=ctx;
    if (page>=f->page_count) return -1;
    return transfer(f->fd,(void *)data,f->page_size,(off_t)page*f->page_size,1);
}
static int erase_page(void *ctx, uint32_t page) {
    pdb_file *f=ctx;
    if (page>=f->page_count) return -1;
    uint8_t block[256];
    for (size_t i=0;i<sizeof(block);i++) block[i]=0xff;
    off_t offset=(off_t)page*f->page_size;
    uint32_t left=f->page_size;
    while (left) {
        size_t n=left<sizeof(block)?left:sizeof(block);
        if (transfer(f->fd,block,n,offset,1)) return -1;
        offset+=(off_t)n; left-=(uint32_t)n;
    }
    return 0;
}
static int flush_file(void *ctx) { return fsync(((pdb_file *)ctx)->fd); }
static int close_file(void *ctx) {
    pdb_file *f=ctx;
    int rc=close(f->fd); f->fd=-1; return rc;
}
static pdb_status open_file(pdb_file *f, const char *path, uint32_t page_size,
                            uint32_t page_count, int flags, int create,
                            pdb_storage *storage) {
    if (!f || !path || !storage || page_size<38 || page_size>UINT16_MAX ||
        page_count<6 || (page_count&1) ||
        (uint64_t)page_size*page_count>INT64_MAX) return PDB_INVALID;
    int fd=open(path,flags|O_CLOEXEC,0600);
    if (fd<0) return PDB_IO;
    off_t size=(off_t)page_size*page_count;
    struct stat st;
    if ((create && ftruncate(fd,size)) || fstat(fd,&st) || st.st_size!=size) {
        int saved_errno=errno;
        close(fd);
        if (flags&O_EXCL) unlink(path);
        errno=saved_errno;
        return PDB_IO;
    }
    f->fd=fd; f->page_size=page_size; f->page_count=page_count;
    storage->context=f; storage->read=read_page; storage->write=write_page;
    storage->erase=erase_page; storage->flush=flush_file; storage->close=close_file;
    return PDB_OK;
}
pdb_status pdb_file_open(pdb_file *f, const char *path, uint32_t page_size,
                         uint32_t page_count, int create, pdb_storage *storage) {
    int flags=O_RDWR|(create?(O_CREAT|O_TRUNC):0);
    return open_file(f,path,page_size,page_count,flags,create,storage);
}
pdb_status pdb_file_create_exclusive(pdb_file *f, const char *path,
                                     uint32_t page_size, uint32_t page_count,
                                     pdb_storage *storage) {
    return open_file(f,path,page_size,page_count,O_RDWR|O_CREAT|O_EXCL,1,storage);
}
