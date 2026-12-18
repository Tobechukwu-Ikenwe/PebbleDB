#ifndef REDBOARD_EEPROM_STORAGE_H
#define REDBOARD_EEPROM_STORAGE_H

#include <Arduino.h>
#include <EEPROM.h>
#include <stdint.h>

/* Shared unchanged EEPROM page adapter for the RedBoard examples. */
static const uint32_t kPageSize=128;
static const uint32_t kPageCount=8;

extern "C" {
static int eeprom_read_page(void *, uint32_t page, void *data) {
    if (page>=kPageCount) return -1;
    uint8_t *out=(uint8_t *)data;
    for (uint32_t i=0;i<kPageSize;i++)
        out[i]=EEPROM.read((int)(page*kPageSize+i));
    return 0;
}
static int eeprom_write_page(void *, uint32_t page, const void *data) {
    if (page>=kPageCount) return -1;
    const uint8_t *input=(const uint8_t *)data;
    for (uint32_t i=0;i<kPageSize;i++)
        EEPROM.update((int)(page*kPageSize+i),input[i]);
    return 0;
}
static int eeprom_erase_page(void *, uint32_t page) {
    if (page>=kPageCount) return -1;
    for (uint32_t i=0;i<kPageSize;i++)
        EEPROM.update((int)(page*kPageSize+i),0xff);
    return 0;
}
static int eeprom_flush(void *) { return 0; }
static int eeprom_close(void *) { return 0; }
}

#endif
