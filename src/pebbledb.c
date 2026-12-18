#include "pebbledb/pebbledb.h"
#include <string.h>

#define META_MAGIC 0x32424450u
#define DATA_MAGIC 0x32444350u
#define HEAD 24u
#define FOOT 4u
#define ENTRY 10u

static void w16(uint8_t *p, uint16_t v) { p[0]=(uint8_t)v; p[1]=(uint8_t)(v>>8); }
static void w32(uint8_t *p, uint32_t v) { for (int i=0;i<4;i++) p[i]=(uint8_t)(v>>(8*i)); }
static void w64(uint8_t *p, uint64_t v) { for (int i=0;i<8;i++) p[i]=(uint8_t)(v>>(8*i)); }
static uint16_t r16(const uint8_t *p) { return (uint16_t)(p[0]|(uint16_t)p[1]<<8); }
static uint32_t r32(const uint8_t *p) { uint32_t v=0; for (int i=3;i>=0;i--) v=(v<<8)|p[i]; return v; }
static uint64_t r64(const uint8_t *p) { uint64_t v=0; for (int i=7;i>=0;i--) v=(v<<8)|p[i]; return v; }
static uint32_t hash(const uint8_t *p, uint32_t n) {
    uint32_t v=2166136261u;
    for (uint32_t i=0;i<n;i++) { v^=p[i]; v*=16777619u; }
    return v;
}
static int all_ff(const uint8_t *p, uint32_t n) {
    for (uint32_t i=0;i<n;i++) if (p[i]!=0xff) return 0;
    return 1;
}
static uint32_t physical(const pdb_db *db, uint8_t bank, uint32_t relative) {
    return (uint32_t)bank*db->bank_pages+relative;
}
static int valid_meta(pdb_db *db, uint8_t *p, uint32_t *generation) {
    if (r32(p)!=META_MAGIC || r32(p+4)!=db->config.page_size ||
        r32(p+8)!=db->config.page_count || r16(p+12)!=db->config.fixed_value_size ||
        r16(p+14)!=2 || r32(p+20)!=hash(p,20) ||
        r32(p+db->config.page_size-FOOT)!=~r32(p+20)) return 0;
    for (uint32_t i=HEAD;i<db->config.page_size-FOOT;i++) if (p[i]!=0xff) return 0;
    *generation=r32(p+16);
    return 1;
}
static void make_meta(pdb_db *db, uint8_t *p, uint32_t generation) {
    uint32_t size=db->config.page_size;
    memset(p,0xff,size);
    w32(p,META_MAGIC); w32(p+4,size); w32(p+8,db->config.page_count);
    w16(p+12,db->config.fixed_value_size); w16(p+14,2); w32(p+16,generation);
    w32(p+20,hash(p,20)); w32(p+size-FOOT,~r32(p+20));
}
/* Returns the number of entries and last key only after checking the entire page. */
static int valid_data(pdb_db *db, uint8_t *p, uint32_t page,
                      uint16_t *count, uint64_t *last) {
    uint32_t size=db->config.page_size;
    if (r32(p)!=DATA_MAGIC || r32(p+4)!=page) return 0;
    uint16_t n=r16(p+16), used=r16(p+18);
    if (!n || used<HEAD+ENTRY || used>size-FOOT) return 0;
    uint32_t offset=HEAD;
    uint64_t previous=0;
    for (uint16_t i=0;i<n;i++) {
        if (offset+ENTRY>used) return 0;
        uint64_t key=r64(p+offset);
        uint16_t len=r16(p+offset+8);
        if ((i==0 && key!=r64(p+8)) || (i && key<=previous) ||
            (db->config.fixed_value_size && len!=db->config.fixed_value_size) ||
            offset+ENTRY+len>used) return 0;
        previous=key;
        offset+=ENTRY+len;
    }
    if (offset!=used) return 0;
    uint32_t saved=r32(p+20);
    w32(p+20,0);
    uint32_t actual=hash(p,used);
    w32(p+20,saved);
    if (saved!=actual || r32(p+size-FOOT)!=~saved) return 0;
    if (!all_ff(p+used,size-FOOT-used)) return 0;
    *count=n; *last=previous;
    return 1;
}
static pdb_status read_data(pdb_db *db, uint32_t relative, uint16_t *count, uint64_t *last) {
    uint32_t page=physical(db,db->bank,relative);
    if (db->config.storage.read(db->config.storage.context,page,db->config.buffer)) return PDB_IO;
    return valid_data(db,db->config.buffer,page,count,last)?PDB_OK:PDB_CORRUPT;
}
static uint32_t append_entry(uint8_t *p, uint32_t offset, uint64_t key,
                             const uint8_t *value, uint16_t len) {
    w64(p+offset,key); w16(p+offset+8,len);
    if (len) memcpy(p+offset+ENTRY,value,len);
    return offset+ENTRY+len;
}
static void begin_data(pdb_db *db, uint8_t *p, uint32_t page) {
    memset(p,0xff,db->config.page_size);
    w32(p,DATA_MAGIC); w32(p+4,page); w16(p+16,0); w16(p+18,HEAD); w32(p+20,0);
}
static int write_data(pdb_db *db, uint8_t *p, uint32_t page) {
    uint16_t used=r16(p+18);
    w32(p+20,0); w32(p+20,hash(p,used));
    w32(p+db->config.page_size-FOOT,~r32(p+20));
    return db->config.storage.write(db->config.storage.context,page,p);
}
static pdb_status lower_page(pdb_db *db, uint64_t key, uint32_t *relative) {
    uint32_t lo=1, hi=db->data_pages+1;
    while (lo<hi) {
        uint32_t mid=lo+(hi-lo)/2;
        uint16_t count; uint64_t last;
        pdb_status s=read_data(db,mid,&count,&last);
        if (s!=PDB_OK) return s;
        if (last<key) lo=mid+1; else hi=mid;
    }
    *relative=lo;
    return PDB_OK;
}
static pdb_status recover_bank(pdb_db *db) {
    uint8_t *p=db->config.buffer;
    uint8_t ended=0;
    for (uint32_t i=1;i<db->bank_pages;i++) {
        uint32_t page=physical(db,db->bank,i);
        if (db->config.storage.read(db->config.storage.context,page,p)) return PDB_IO;
        if (all_ff(p,db->config.page_size)) { ended=1; continue; }
        if (ended) return PDB_CORRUPT;
        uint16_t n; uint64_t last;
        if (!valid_data(db,p,page,&n,&last)) {
            for (uint32_t j=i+1;j<db->bank_pages;j++) {
                if (db->config.storage.read(db->config.storage.context,
                                            physical(db,db->bank,j),p)) return PDB_IO;
                if (!all_ff(p,db->config.page_size)) return PDB_CORRUPT;
            }
            if (db->config.storage.erase(db->config.storage.context,page) ||
                db->config.storage.flush(db->config.storage.context)) return PDB_IO;
            break;
        }
        if (db->count && r64(p+8)<=db->last_key) return PDB_CORRUPT;
        if (UINT32_MAX-db->count<n) return PDB_CORRUPT;
        db->count+=n; db->last_key=last; db->data_pages++;
    }
    return PDB_OK;
}
pdb_status pdb_open(pdb_db *db, const pdb_config *cfg, int create) {
    if (!db || !cfg || !cfg->buffer || cfg->page_size<HEAD+ENTRY+FOOT ||
        cfg->page_size>UINT16_MAX || cfg->page_count<6 || (cfg->page_count&1) ||
        cfg->buffer_size<(size_t)cfg->page_size*2 ||
        !cfg->storage.read || !cfg->storage.write || !cfg->storage.erase || !cfg->storage.flush ||
        cfg->fixed_value_size>cfg->page_size-HEAD-ENTRY-FOOT) return PDB_INVALID;
    memset(db,0,sizeof(*db)); db->config=*cfg; db->bank_pages=cfg->page_count/2;
    uint8_t *p=cfg->buffer;
    if (create) {
        for (uint32_t i=0;i<cfg->page_count;i++)
            if (cfg->storage.erase(cfg->storage.context,i)) return PDB_IO;
        if (cfg->storage.flush(cfg->storage.context)) return PDB_IO;
        make_meta(db,p,1);
        if (cfg->storage.write(cfg->storage.context,0,p) ||
            cfg->storage.flush(cfg->storage.context)) return PDB_IO;
        db->generation=1;
    } else {
        uint32_t gen[2]={0,0}; uint8_t valid[2]={0,0};
        for (uint8_t b=0;b<2;b++) {
            if (cfg->storage.read(cfg->storage.context,physical(db,b,0),p)) return PDB_IO;
            valid[b]=(uint8_t)valid_meta(db,p,&gen[b]);
        }
        if (!valid[0] && !valid[1]) return PDB_CORRUPT;
        db->bank=(uint8_t)(valid[1] && (!valid[0] || gen[1]>gen[0]));
        db->generation=gen[db->bank];
    }
    pdb_status s=recover_bank(db);
    if (s!=PDB_OK) return s;
    db->open=1; return PDB_OK;
}
pdb_status pdb_close(pdb_db *db) {
    if (!db || !db->open) return PDB_INVALID;
    int rc=db->config.storage.flush(db->config.storage.context);
    if (db->config.storage.close) rc|=db->config.storage.close(db->config.storage.context);
    db->open=0; return rc?PDB_IO:PDB_OK;
}
pdb_status pdb_compact(pdb_db *db) {
    if (!db || !db->open) return PDB_INVALID;
    if (db->poisoned) return PDB_UNCERTAIN;
    if (db->generation==UINT32_MAX) return PDB_FULL;
    uint8_t target=(uint8_t)(1-db->bank);
    uint32_t base=physical(db,target,0), out_rel=1;
    uint8_t *input=db->config.buffer, *output=input+db->config.page_size;
    pdb_storage *s=&db->config.storage;
    for (uint32_t i=0;i<db->bank_pages;i++)
        if (s->erase(s->context,base+i)) { db->poisoned=1; return PDB_UNCERTAIN; }
    if (s->flush(s->context)) { db->poisoned=1; return PDB_UNCERTAIN; }
    uint16_t out_count=0;
    begin_data(db,output,base+out_rel);
    for (uint32_t i=1;i<=db->data_pages;i++) {
        uint16_t n; uint64_t last;
        pdb_status status=read_data(db,i,&n,&last);
        if (status!=PDB_OK) { db->poisoned=1; return status; }
        uint32_t offset=HEAD;
        for (uint16_t j=0;j<n;j++) {
            uint64_t key=r64(input+offset);
            uint16_t len=r16(input+offset+8);
            uint32_t needed=ENTRY+len;
            if (r16(output+18)+needed>db->config.page_size-FOOT) {
                if (out_rel>=db->bank_pages) return PDB_FULL;
                if (write_data(db,output,base+out_rel)) { db->poisoned=1; return PDB_UNCERTAIN; }
                out_rel++;
                if (out_rel>=db->bank_pages) return PDB_FULL;
                begin_data(db,output,base+out_rel); out_count=0;
            }
            if (!out_count) w64(output+8,key);
            uint32_t next=append_entry(output,r16(output+18),key,input+offset+ENTRY,len);
            w16(output+18,(uint16_t)next); w16(output+16,++out_count);
            offset+=needed;
        }
    }
    if (out_count) {
        if (write_data(db,output,base+out_rel)) { db->poisoned=1; return PDB_UNCERTAIN; }
    } else out_rel=0;
    if (s->flush(s->context)) { db->poisoned=1; return PDB_UNCERTAIN; }
    make_meta(db,output,db->generation+1);
    if (s->write(s->context,base,output) || s->flush(s->context)) {
        db->poisoned=1; return PDB_UNCERTAIN;
    }
    db->bank=target; db->generation++; db->data_pages=out_rel;
    return PDB_OK;
}
pdb_status pdb_put(pdb_db *db, uint64_t key, const void *value, uint16_t length) {
    if (!db || !db->open || (length && !value) ||
        length>db->config.page_size-HEAD-ENTRY-FOOT ||
        (db->config.fixed_value_size && length!=db->config.fixed_value_size)) return PDB_INVALID;
    if (db->poisoned) return PDB_UNCERTAIN;
    if (db->count && key<=db->last_key) return PDB_ORDER;
    if (db->data_pages==db->bank_pages-1) {
        pdb_status status=pdb_compact(db);
        if (status!=PDB_OK) return status;
        if (db->data_pages==db->bank_pages-1) return PDB_FULL;
    }
    uint32_t page=physical(db,db->bank,db->data_pages+1);
    uint8_t *p=db->config.buffer;
    begin_data(db,p,page); w64(p+8,key);
    w16(p+16,1);
    w16(p+18,(uint16_t)append_entry(p,HEAD,key,value,length));
    if (write_data(db,p,page) || db->config.storage.flush(db->config.storage.context)) {
        db->poisoned=1; return PDB_UNCERTAIN;
    }
    db->data_pages++; db->count++; db->last_key=key;
    return PDB_OK;
}
pdb_status pdb_get(pdb_db *db, uint64_t key, void *value, uint16_t capacity, uint16_t *length) {
    if (!db || !db->open || !length) return PDB_INVALID;
    uint32_t page; pdb_status status=lower_page(db,key,&page);
    if (status!=PDB_OK || page>db->data_pages) return status==PDB_OK?PDB_NOT_FOUND:status;
    uint16_t n; uint64_t last;
    status=read_data(db,page,&n,&last); if (status!=PDB_OK) return status;
    uint8_t *p=db->config.buffer; uint32_t offset=HEAD;
    for (uint16_t i=0;i<n;i++) {
        uint64_t found=r64(p+offset); uint16_t len=r16(p+offset+8);
        if (found==key) {
            *length=len;
            if (capacity<len) return PDB_BUFFER_TOO_SMALL;
            if (len && !value) return PDB_INVALID;
            if (len) memcpy(value,p+offset+ENTRY,len);
            return PDB_OK;
        }
        if (found>key) break;
        offset+=ENTRY+len;
    }
    return PDB_NOT_FOUND;
}
pdb_status pdb_iter_range(pdb_db *db, uint64_t first, uint64_t last, pdb_iter *it) {
    if (!db || !db->open || !it || first>last) return PDB_INVALID;
    pdb_status status=lower_page(db,first,&it->next);
    if (status!=PDB_OK) return status;
    it->offset=HEAD; it->last=last;
    it->end=db->data_pages; it->generation=db->generation;
    if (it->next<=it->end) {
        uint16_t count; uint64_t page_last;
        status=read_data(db,it->next,&count,&page_last);
        if (status!=PDB_OK) return status;
        uint8_t *p=db->config.buffer;
        while (it->offset<r16(p+18) && r64(p+it->offset)<first)
            it->offset+=ENTRY+r16(p+it->offset+8);
    }
    return PDB_OK;
}
pdb_status pdb_iter_next(pdb_db *db, pdb_iter *it, uint64_t *key,
                         void *value, uint16_t capacity, uint16_t *length) {
    if (!db || !db->open || !it || !key || !length) return PDB_INVALID;
    if (it->generation!=db->generation) return PDB_INVALID;
    while (it->next<=it->end) {
        uint16_t n; uint64_t last;
        pdb_status status=read_data(db,it->next,&n,&last);
        if (status!=PDB_OK) return status;
        uint8_t *p=db->config.buffer;
        if (it->offset>=r16(p+18)) { it->next++; it->offset=HEAD; continue; }
        uint64_t found=r64(p+it->offset);
        if (found>it->last) return PDB_NOT_FOUND;
        uint16_t len=r16(p+it->offset+8);
        *length=len;
        if (capacity<len) return PDB_BUFFER_TOO_SMALL;
        if (len && !value) return PDB_INVALID;
        *key=found;
        if (len) memcpy(value,p+it->offset+ENTRY,len);
        it->offset+=ENTRY+len;
        return PDB_OK;
    }
    return PDB_NOT_FOUND;
}
uint32_t pdb_count(const pdb_db *db) { return db && db->open?db->count:0; }
