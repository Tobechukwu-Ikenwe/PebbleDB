#include "pebbledb/flash_storage.h"
#include <stdint.h>

static uint64_t address(const pdb_flash *f, uint32_t page) {
    return f->base_address+(uint64_t)page*f->page_size;
}
static int flash_read(void *ctx, uint32_t page, void *data) {
    pdb_flash *f=ctx;
    return page<f->page_count?f->ops.read(f->ops.context,address(f,page),data,f->page_size):-1;
}
static int flash_write(void *ctx, uint32_t page, const void *data) {
    pdb_flash *f=ctx;
    return page<f->page_count?f->ops.program(f->ops.context,address(f,page),data,f->page_size):-1;
}
static int flash_erase(void *ctx, uint32_t page) {
    pdb_flash *f=ctx;
    return page<f->page_count?f->ops.erase_sector(f->ops.context,address(f,page)):-1;
}
static int flash_flush(void *ctx) {
    pdb_flash *f=ctx;
    return f->ops.sync?f->ops.sync(f->ops.context):0;
}
static int flash_close(void *ctx) {
    pdb_flash *f=ctx;
    return f->ops.close?f->ops.close(f->ops.context):0;
}
pdb_status pdb_flash_open(pdb_flash *f, const pdb_flash_ops *ops,
                          uint64_t base_address, uint32_t page_size,
                          uint32_t page_count, pdb_storage *storage) {
    if (!f || !ops || !storage || !ops->read || !ops->program || !ops->erase_sector ||
        page_size<38 || page_size>UINT16_MAX || page_count<6 || (page_count&1) ||
        base_address%page_size ||
        (uint64_t)page_size*page_count>UINT64_MAX-base_address) return PDB_INVALID;
    f->ops=*ops; f->base_address=base_address; f->page_size=page_size;
    f->page_count=page_count;
    storage->context=f; storage->read=flash_read; storage->write=flash_write;
    storage->erase=flash_erase; storage->flush=flash_flush; storage->close=flash_close;
    return PDB_OK;
}
