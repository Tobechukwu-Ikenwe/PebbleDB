#ifndef PEBBLEDB_FLASH_STORAGE_H
#define PEBBLEDB_FLASH_STORAGE_H
#include "pebbledb.h"

/* Addresses are byte offsets from the start of the PebbleDB flash region.
   program must support a whole erased sector and only change 1 bits to 0.
   erase_sector must erase exactly one page-sized sector to 0xff. */
typedef struct {
    void *context;
    int (*read)(void *, uint64_t address, void *data, uint32_t length);
    int (*program)(void *, uint64_t address, const void *data, uint32_t length);
    int (*erase_sector)(void *, uint64_t address);
    int (*sync)(void *);
    int (*close)(void *);
} pdb_flash_ops;

typedef struct {
    pdb_flash_ops ops;
    uint64_t base_address;
    uint32_t page_size;
    uint32_t page_count;
} pdb_flash;

/* The base must align to page_size. The flash region needs page_count sectors.
   The caller owns the device and its initialization. */
pdb_status pdb_flash_open(pdb_flash *flash, const pdb_flash_ops *ops,
                          uint64_t base_address, uint32_t page_size,
                          uint32_t page_count, pdb_storage *storage);
#endif
