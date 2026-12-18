/* Host-run Cortex-M style device harness. The array below models nonvolatile
   flash; a reset discards database state and page buffers, not flash contents. */
#include "pebbledb/pebbledb.h"
#include "pebbledb/flash_storage.h"
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SECTOR_SIZE 256u
#define SECTORS 16u
#define FLASH_BYTES (SECTOR_SIZE * SECTORS)

typedef struct {
    uint8_t bytes[FLASH_BYTES];
    int64_t bytes_until_power_cut; /* -1 means uninterrupted */
    uint32_t mutation_bytes;
    uint32_t erases[SECTORS];
    uint32_t programs[SECTORS];
} simulated_flash;

static int device_read(void *context, uint64_t address, void *out, uint32_t size) {
    simulated_flash *flash=context;
    if (address>FLASH_BYTES || size>FLASH_BYTES-address) return -1;
    memcpy(out,flash->bytes+address,size);
    return 0;
}

static int change_byte(simulated_flash *flash, uint64_t address, uint8_t value) {
    if (flash->bytes_until_power_cut==0) return -1;
    if (flash->bytes_until_power_cut>0) flash->bytes_until_power_cut--;
    flash->bytes[address]=value;
    flash->mutation_bytes++;
    return 0;
}

static int device_program(void *context, uint64_t address, const void *input,
                          uint32_t size) {
    simulated_flash *flash=context;
    const uint8_t *source=input;
    if (address%SECTOR_SIZE || size!=SECTOR_SIZE ||
        address>FLASH_BYTES-size) return -1;
    for (uint32_t i=0;i<size;i++) {
        /* NOR programming may clear bits, never restore them. */
        if ((flash->bytes[address+i]&source[i])!=source[i]) return -1;
        if (change_byte(flash,address+i,source[i])) return -1;
    }
    flash->programs[address/SECTOR_SIZE]++;
    return 0;
}

static int device_erase(void *context, uint64_t address) {
    simulated_flash *flash=context;
    if (address%SECTOR_SIZE || address>FLASH_BYTES-SECTOR_SIZE) return -1;
    for (uint32_t i=0;i<SECTOR_SIZE;i++)
        if (change_byte(flash,address+i,0xff)) return -1;
    flash->erases[address/SECTOR_SIZE]++;
    return 0;
}

static int device_sync(void *context) {
    (void)context;
    /* Mutations above become persistent immediately. */
    return 0;
}

static int connect_device(simulated_flash *flash, pdb_flash *adapter,
                          uint8_t *buffers, pdb_config *config) {
    pdb_flash_ops ops={flash,device_read,device_program,device_erase,device_sync,0};
    pdb_storage storage;
    if (pdb_flash_open(adapter,&ops,0,SECTOR_SIZE,SECTORS,&storage)!=PDB_OK)
        return -1;
    *config=(pdb_config){storage,buffers,SECTOR_SIZE*2,SECTOR_SIZE,SECTORS,4};
    return 0;
}

static void value_for(uint64_t key, uint8_t value[4]) {
    uint32_t v=(uint32_t)(key*7u+3u);
    for (unsigned i=0;i<4;i++) value[i]=(uint8_t)(v>>(8*i));
}

static int verify_records(pdb_db *db, uint64_t expected_count) {
    if (pdb_count(db)!=expected_count) return -1;
    for (uint64_t key=1;key<=expected_count;key++) {
        uint8_t expected[4], actual[4]; uint16_t length=0;
        value_for(key,expected);
        if (pdb_get(db,key,actual,sizeof(actual),&length)!=PDB_OK ||
            length!=sizeof(actual) || memcmp(actual,expected,sizeof(actual))) return -1;
    }
    pdb_iter it;
    if (pdb_iter_range(db,1,expected_count,&it)!=PDB_OK) return -1;
    for (uint64_t key=1;key<=expected_count;key++) {
        uint8_t expected[4], actual[4]; uint16_t length=0; uint64_t found=0;
        value_for(key,expected);
        if (pdb_iter_next(db,&it,&found,actual,sizeof(actual),&length)!=PDB_OK ||
            found!=key || length!=sizeof(actual) ||
            memcmp(actual,expected,sizeof(actual))) return -1;
    }
    return 0;
}

static int put_key(pdb_db *db, uint64_t key) {
    uint8_t value[4]; value_for(key,value);
    return pdb_put(db,key,value,sizeof(value))==PDB_OK?0:-1;
}

static int run_case(simulated_flash *flash, int64_t cut,
                    const uint8_t baseline[FLASH_BYTES]) {
    memcpy(flash->bytes,baseline,FLASH_BYTES);
    flash->bytes_until_power_cut=-1;
    flash->mutation_bytes=0;
    uint8_t buffers[SECTOR_SIZE*2];
    pdb_flash adapter; pdb_config config; pdb_db db;
    if (connect_device(flash,&adapter,buffers,&config) ||
        pdb_open(&db,&config,0)!=PDB_OK || verify_records(&db,13)) return -1;

    flash->bytes_until_power_cut=cut;
    uint8_t value[4]; value_for(14,value);
    pdb_status result=pdb_put(&db,14,value,sizeof(value));
    if (cut>=0 && result!=PDB_UNCERTAIN && result!=PDB_OK) return -2;

    /* Simulated reset: drop all volatile database state without pdb_close. */
    flash->bytes_until_power_cut=-1;
    memset(&db,0,sizeof(db));
    memset(buffers,0,sizeof(buffers));
    if (pdb_open(&db,&config,0)!=PDB_OK) return -3;
    uint32_t count=pdb_count(&db);
    if (count!=13 && count!=14) return -4;
    if (verify_records(&db,count)) return -5;
    if (count==13 && put_key(&db,14)) return -6;
    if (verify_records(&db,14)) return -7;
    return pdb_close(&db)==PDB_OK?0:-8;
}

int main(void) {
    simulated_flash flash;
    memset(&flash,0,sizeof(flash));
    memset(flash.bytes,0xff,sizeof(flash.bytes));
    flash.bytes_until_power_cut=-1;
    uint8_t buffers[SECTOR_SIZE*2];
    pdb_flash adapter; pdb_config config; pdb_db db;
    if (connect_device(&flash,&adapter,buffers,&config) ||
        pdb_open(&db,&config,1)!=PDB_OK) return 1;
    for (uint64_t key=1;key<=13;key++)
        if (put_key(&db,key)) return 2;
    if (verify_records(&db,13) || pdb_close(&db)!=PDB_OK) return 3;
    uint8_t baseline[FLASH_BYTES];
    memcpy(baseline,flash.bytes,sizeof(baseline));

    if (run_case(&flash,-1,baseline)) return 4;
    uint32_t total_bytes=flash.mutation_bytes;
    for (uint32_t cut=0;cut<total_bytes;cut++) {
        int rc=run_case(&flash,(int64_t)cut,baseline);
        if (rc) {
            fprintf(stderr,"power cut at byte %" PRIu32 ": failure %d\n",cut,rc);
            return 5;
        }
    }
    printf("Simulated NOR: %" PRIu32 " power-cut points passed; "
           "device RAM buffers %zu bytes, core state %zu bytes, "
           "flash %u bytes\n",total_bytes,sizeof(buffers),sizeof(db),FLASH_BYTES);
    return 0;
}
