#ifndef PEBBLEDB_H
#define PEBBLEDB_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    PDB_OK = 0, PDB_NOT_FOUND, PDB_INVALID, PDB_IO, PDB_CORRUPT,
    PDB_FULL, PDB_ORDER, PDB_BUFFER_TOO_SMALL, PDB_UNCERTAIN
} pdb_status;

/* All callbacks return 0 on success. read/write transfer exactly one page.
   erase sets one page to 0xff. flush makes preceding writes durable. */
typedef struct {
    void *context;
    int (*read)(void *, uint32_t, void *);
    int (*write)(void *, uint32_t, const void *);
    int (*erase)(void *, uint32_t);
    int (*flush)(void *);
    int (*close)(void *);
} pdb_storage;

typedef struct {
    pdb_storage storage;
    uint8_t *buffer;            /* caller owned, at least two pages */
    size_t buffer_size;
    uint32_t page_size;
    uint32_t page_count;        /* even; two equal banks including bank headers */
    uint16_t fixed_value_size;  /* zero enables variable size values */
} pdb_config;

typedef struct {
    pdb_config config;
    uint32_t count;
    uint64_t last_key;
    uint32_t data_pages;
    uint32_t generation;
    uint32_t bank_pages;
    uint8_t bank;
    uint8_t open;
    uint8_t poisoned;
} pdb_db;

typedef struct {
    uint32_t next;
    uint32_t offset;
    uint32_t end;
    uint32_t generation;
    uint64_t last;
} pdb_iter;

pdb_status pdb_open(pdb_db *db, const pdb_config *config, int create);
pdb_status pdb_close(pdb_db *db);
pdb_status pdb_put(pdb_db *db, uint64_t key, const void *value, uint16_t length);
pdb_status pdb_compact(pdb_db *db);
pdb_status pdb_get(pdb_db *db, uint64_t key, void *value, uint16_t capacity, uint16_t *length);
pdb_status pdb_iter_range(pdb_db *db, uint64_t first, uint64_t last, pdb_iter *iter);
pdb_status pdb_iter_next(pdb_db *db, pdb_iter *iter, uint64_t *key,
                         void *value, uint16_t capacity, uint16_t *length);
uint32_t pdb_count(const pdb_db *db);

#ifdef __cplusplus
}
#endif
#endif
