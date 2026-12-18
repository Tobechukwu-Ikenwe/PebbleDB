#define _POSIX_C_SOURCE 200809L
#include "pebbledb/pebbledb.h"
#include "pebbledb/file_storage.h"
#include "pebbledb/flash_storage.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(call, expected) assert((call)==(expected))
#define PAGE 128
#define PAGES 40
static uint8_t buffer[PAGE*2];

static pdb_config file_config(pdb_file *f, const char *path, int create, uint16_t fixed) {
    pdb_config c={0};
    CHECK(pdb_file_open(f,path,PAGE,PAGES,create,&c.storage),PDB_OK);
    c.buffer=buffer; c.buffer_size=sizeof(buffer); c.page_size=PAGE;
    c.page_count=PAGES; c.fixed_value_size=fixed;
    return c;
}
static void file_tests(void) {
    char path[]="/tmp/pebbledb-test-XXXXXX";
    int fd=mkstemp(path); assert(fd>=0); close(fd);
    pdb_file f; pdb_db db;
    pdb_config c=file_config(&f,path,1,0);
    CHECK(pdb_open(&db,&c,1),PDB_OK);
    uint8_t data[PAGE-38];
    for (unsigned i=0;i<sizeof(data);i++) data[i]=(uint8_t)i;
    CHECK(pdb_put(&db,10,data,sizeof(data)),PDB_OK);
    CHECK(pdb_put(&db,20,"x",1),PDB_OK);
    CHECK(pdb_put(&db,20,"x",1),PDB_ORDER);
    CHECK(pdb_put(&db,19,"x",1),PDB_ORDER);
    uint16_t len=0; uint8_t out[sizeof(data)];
    CHECK(pdb_get(&db,10,out,sizeof(out),&len),PDB_OK);
    assert(len==sizeof(data) && memcmp(out,data,len)==0);
    CHECK(pdb_get(&db,10,out,2,&len),PDB_BUFFER_TOO_SMALL);
    assert(len==sizeof(data));
    CHECK(pdb_get(&db,11,out,sizeof(out),&len),PDB_NOT_FOUND);
    pdb_iter it;
    CHECK(pdb_iter_range(&db,11,20,&it),PDB_OK);
    uint64_t key=0;
    CHECK(pdb_iter_next(&db,&it,&key,out,sizeof(out),&len),PDB_OK);
    assert(key==20 && len==1 && out[0]=='x');
    CHECK(pdb_iter_next(&db,&it,&key,out,sizeof(out),&len),PDB_NOT_FOUND);
    CHECK(pdb_close(&db),PDB_OK);
    pdb_file existing; pdb_storage unused;
    CHECK(pdb_file_create_exclusive(&existing,path,PAGE,PAGES,&unused),PDB_IO);
    c=file_config(&f,path,0,0);
    CHECK(pdb_open(&db,&c,0),PDB_OK);
    assert(pdb_count(&db)==2);
    CHECK(pdb_get(&db,10,out,sizeof(out),&len),PDB_OK);
    assert(memcmp(out,data,sizeof(data))==0);
    uint64_t i=21;
    for (;i<500;i++) {
        pdb_status status=pdb_put(&db,i,&i,sizeof(i));
        if (status==PDB_FULL) break;
        assert(status==PDB_OK);
    }
    assert(i>58 && i<500);
    for (uint64_t k=21;k<i;k++) {
        uint64_t actual=0;
        CHECK(pdb_get(&db,k,&actual,sizeof(actual),&len),PDB_OK);
        assert(len==sizeof(actual) && actual==k);
    }
    CHECK(pdb_iter_range(&db,21,i-1,&it),PDB_OK);
    for (uint64_t k=21;k<i;k++) {
        uint64_t actual=0;
        CHECK(pdb_iter_next(&db,&it,&key,&actual,sizeof(actual),&len),PDB_OK);
        assert(key==k && len==sizeof(actual) && actual==k);
    }
    CHECK(pdb_iter_next(&db,&it,&key,out,sizeof(out),&len),PDB_NOT_FOUND);
    CHECK(pdb_close(&db),PDB_OK);
    unlink(path);
}

typedef struct {
    uint8_t pages[8][PAGE];
    int fail_write, partial_write, fail_flush;
} memory_store;
static int mem_read(void *ctx,uint32_t n,void *p) {
    if (n>=8) return -1;
    memcpy(p,((memory_store *)ctx)->pages[n],PAGE); return 0;
}
static int mem_write(void *ctx,uint32_t n,const void *p) {
    memory_store *m=ctx;
    if (n>=8 || m->fail_write) return -1;
    memcpy(m->pages[n],p,m->partial_write?(size_t)m->partial_write:PAGE);
    return m->partial_write?-1:0;
}
static int mem_erase(void *ctx,uint32_t n) {
    if (n>=8) return -1;
    memset(((memory_store *)ctx)->pages[n],0xff,PAGE); return 0;
}
static int mem_flush(void *ctx) { return ((memory_store *)ctx)->fail_flush?-1:0; }
static pdb_config mem_config(memory_store *m, uint8_t *buf, uint16_t fixed) {
    pdb_config c={0};
    c.storage.context=m; c.storage.read=mem_read; c.storage.write=mem_write;
    c.storage.erase=mem_erase; c.storage.flush=mem_flush;
    c.buffer=buf; c.buffer_size=PAGE*2; c.page_size=PAGE;
    c.page_count=8; c.fixed_value_size=fixed; return c;
}
static void memory_tests(void) {
    memory_store m={0}; uint8_t buf[PAGE*2]; pdb_db db;
    pdb_config c=mem_config(&m,buf,4);
    CHECK(pdb_open(&db,&c,1),PDB_OK);
    CHECK(pdb_put(&db,1,"abc",3),PDB_INVALID);
    CHECK(pdb_put(&db,1,"abcd",4),PDB_OK);
    m.partial_write=1;
    CHECK(pdb_put(&db,2,"efgh",4),PDB_UNCERTAIN);
    CHECK(pdb_put(&db,3,"ijkl",4),PDB_UNCERTAIN);
    m.partial_write=0;
    CHECK(pdb_close(&db),PDB_OK);
    CHECK(pdb_open(&db,&c,0),PDB_OK);
    assert(pdb_count(&db)==1);
    CHECK(pdb_put(&db,2,"efgh",4),PDB_OK);
    CHECK(pdb_close(&db),PDB_OK);
    CHECK(pdb_open(&db,&c,0),PDB_OK);
    assert(pdb_count(&db)==2);
    m.fail_flush=1;
    CHECK(pdb_put(&db,3,"ijkl",4),PDB_UNCERTAIN);
    m.fail_flush=0;
    CHECK(pdb_close(&db),PDB_OK);
    CHECK(pdb_open(&db,&c,0),PDB_OK);
    assert(pdb_count(&db)==3); /* durable outcome of failed flush is ambiguous */
    m.fail_write=1;
    CHECK(pdb_put(&db,4,"mnop",4),PDB_UNCERTAIN);
    m.fail_write=0;
    CHECK(pdb_close(&db),PDB_OK);
    CHECK(pdb_open(&db,&c,0),PDB_OK);
    assert(pdb_count(&db)==3);
    CHECK(pdb_put(&db,4,"mnop",4),PDB_OK);
    CHECK(pdb_close(&db),PDB_OK);
    m.pages[db.bank*db.bank_pages+1][24]^=1;
    CHECK(pdb_open(&db,&c,0),PDB_CORRUPT);
    c.buffer_size=PAGE-1;
    CHECK(pdb_open(&db,&c,0),PDB_INVALID);
}
static void instance_tests(void) {
    memory_store a={0}, b={0};
    uint8_t abuf[PAGE*2], bbuf[PAGE*2];
    pdb_config ac=mem_config(&a,abuf,0), bc=mem_config(&b,bbuf,0);
    pdb_db ad, bd;
    CHECK(pdb_open(&ad,&ac,1),PDB_OK);
    CHECK(pdb_open(&bd,&bc,1),PDB_OK);
    CHECK(pdb_put(&ad,4,"a",1),PDB_OK);
    CHECK(pdb_put(&bd,4,"b",1),PDB_OK);
    uint8_t out=0; uint16_t len=0;
    CHECK(pdb_get(&ad,4,&out,1,&len),PDB_OK); assert(out=='a');
    CHECK(pdb_get(&bd,4,&out,1,&len),PDB_OK); assert(out=='b');
    CHECK(pdb_close(&ad),PDB_OK);
    CHECK(pdb_close(&bd),PDB_OK);
    CHECK(pdb_open(&ad,&ac,0),PDB_OK);
    CHECK(pdb_open(&bd,&bc,0),PDB_OK);
    CHECK(pdb_get(&ad,4,&out,1,&len),PDB_OK); assert(out=='a');
    CHECK(pdb_get(&bd,4,&out,1,&len),PDB_OK); assert(out=='b');
    CHECK(pdb_close(&ad),PDB_OK);
    CHECK(pdb_close(&bd),PDB_OK);
}
static void torn_prefix_tests(void) {
    for (int prefix=1;prefix<PAGE;prefix++) {
        memory_store m={0}; uint8_t buf[PAGE*2]; pdb_db db;
        pdb_config c=mem_config(&m,buf,0);
        CHECK(pdb_open(&db,&c,1),PDB_OK);
        CHECK(pdb_put(&db,10,"first",5),PDB_OK);
        m.partial_write=prefix;
        CHECK(pdb_put(&db,20,"second",6),PDB_UNCERTAIN);
        m.partial_write=0;
        CHECK(pdb_close(&db),PDB_OK);
        CHECK(pdb_open(&db,&c,0),PDB_OK);
        assert(pdb_count(&db)==1);
        CHECK(pdb_put(&db,20,"second",6),PDB_OK);
        CHECK(pdb_close(&db),PDB_OK);
    }
}
typedef struct {
    uint8_t bytes[8*PAGE];
    int program_calls;
    int fail_program_call;
    int partial_bytes;
} fake_nor;
static int nor_read(void *ctx,uint64_t addr,void *data,uint32_t len) {
    fake_nor *n=ctx;
    if (addr+len>sizeof(n->bytes)) return -1;
    memcpy(data,n->bytes+addr,len); return 0;
}
static int nor_program(void *ctx,uint64_t addr,const void *data,uint32_t len) {
    fake_nor *n=ctx;
    if (addr+len>sizeof(n->bytes)) return -1;
    n->program_calls++;
    int failing=n->program_calls==n->fail_program_call;
    if (failing) len=(uint32_t)n->partial_bytes;
    const uint8_t *source=data;
    for (uint32_t i=0;i<len;i++)
        if ((uint8_t)(~n->bytes[addr+i]) & source[i]) return -1;
    for (uint32_t i=0;i<len;i++) n->bytes[addr+i]&=source[i];
    return failing?-1:0;
}
static int nor_erase(void *ctx,uint64_t addr) {
    fake_nor *n=ctx;
    if (addr%PAGE || addr+PAGE>sizeof(n->bytes)) return -1;
    memset(n->bytes+addr,0xff,PAGE); return 0;
}
static int nor_sync(void *ctx) { (void)ctx; return 0; }
static void flash_tests(void) {
    fake_nor nor={0};
    memset(nor.bytes,0xff,sizeof(nor.bytes));
    pdb_flash flash; pdb_storage storage;
    pdb_flash_ops ops={&nor,nor_read,nor_program,nor_erase,nor_sync,NULL};
    CHECK(pdb_flash_open(&flash,&ops,0,PAGE,8,&storage),PDB_OK);
    uint8_t buf[PAGE*2]; pdb_config cfg={storage,buf,sizeof(buf),PAGE,8,0};
    pdb_db db;
    CHECK(pdb_open(&db,&cfg,1),PDB_OK);
    CHECK(pdb_put(&db,1,"one",3),PDB_OK);
    CHECK(pdb_put(&db,2,"two",3),PDB_OK);
    CHECK(pdb_put(&db,3,"three",5),PDB_OK);
    nor.program_calls=0; nor.fail_program_call=2; nor.partial_bytes=PAGE/2;
    CHECK(pdb_compact(&db),PDB_UNCERTAIN);
    nor.fail_program_call=0;
    CHECK(pdb_close(&db),PDB_OK);
    CHECK(pdb_open(&db,&cfg,0),PDB_OK);
    assert(pdb_count(&db)==3 && db.bank==0);
    pdb_iter old_iter;
    CHECK(pdb_iter_range(&db,1,3,&old_iter),PDB_OK);
    CHECK(pdb_compact(&db),PDB_OK);
    assert(db.bank==1 && db.data_pages==1);
    uint8_t out[8]; uint16_t len; uint64_t iter_key;
    CHECK(pdb_iter_next(&db,&old_iter,&iter_key,out,sizeof(out),&len),PDB_INVALID);
    CHECK(pdb_put(&db,4,"four",4),PDB_OK);
    CHECK(pdb_put(&db,5,"five",4),PDB_OK);
    CHECK(pdb_put(&db,6,"six",3),PDB_OK); /* compacts again */
    for (uint64_t key=1;key<=6;key++)
        CHECK(pdb_get(&db,key,out,sizeof(out),&len),PDB_OK);
    CHECK(pdb_close(&db),PDB_OK);
    CHECK(pdb_open(&db,&cfg,0),PDB_OK);
    assert(pdb_count(&db)==6);
    CHECK(pdb_close(&db),PDB_OK);
}
int main(void) {
    file_tests(); memory_tests(); instance_tests(); torn_prefix_tests(); flash_tests();
    puts("all PebbleDB tests passed");
}
