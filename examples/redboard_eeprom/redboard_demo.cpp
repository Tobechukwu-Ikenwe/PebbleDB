#include <Arduino.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "pebbledb/pebbledb.h"
#include "eeprom_storage.h"

/* Fits the ATmega328P's 1 KiB EEPROM and uses 256 bytes for page buffers. */
static const uint8_t kTrigPin=2;
static const uint8_t kEchoPin=3;
/* The high bit distinguishes new millimetre readings from earlier A0 samples. */
static const uint16_t kDistanceTag=0x8000;
static uint8_t page_buffers[kPageSize*2];
static pdb_db db;
static pdb_config config;
static bool database_open=false;
static char command[24];
static uint8_t command_length=0;
static bool command_overflow=false;
static unsigned long command_last_byte_at=0;

static void print_status(pdb_status status) {
    Serial.print(F("PebbleDB status: "));
    Serial.println((int)status);
}

static void print_record(uint64_t key, const uint8_t value[2]) {
    uint16_t reading=(uint16_t)value[0]|((uint16_t)value[1]<<8);
    Serial.print(F("key="));
    Serial.print((unsigned long)key);
    if (reading&kDistanceTag) {
        Serial.print(F(" distance_mm="));
        Serial.println(reading&~kDistanceTag);
    } else {
        Serial.print(F(" old_adc="));
        Serial.println(reading);
    }
}

static void print_help() {
    Serial.println(F("Commands: MEASURE, ADD, READ <key>, LIST, COUNT, REOPEN, FORMAT, HELP"));
    Serial.println(F("TRIG=D2 ECHO=D3. ADD saves distance in mm. FORMAT erases EEPROM."));
}

static bool measure_distance(uint16_t *millimetres) {
    digitalWrite(kTrigPin,LOW);
    delayMicroseconds(2);
    digitalWrite(kTrigPin,HIGH);
    delayMicroseconds(10);
    digitalWrite(kTrigPin,LOW);
    unsigned long duration=pulseIn(kEchoPin,HIGH,30000UL);
    if (!duration) return false;
    /* Round-trip sound travel at about 343 m/s, rounded to whole mm. */
    unsigned long distance=(duration*343UL+1000UL)/2000UL;
    if (!distance || distance>5000UL) return false;
    *millimetres=(uint16_t)distance;
    return true;
}

static void reopen_database() {
    if (database_open) {
        pdb_status status=pdb_close(&db);
        database_open=false;
        if (status!=PDB_OK) { print_status(status); return; }
    }
    pdb_status status=pdb_open(&db,&config,0);
    if (status!=PDB_OK) {
        Serial.println(F("No readable PebbleDB database. Type FORMAT to create one."));
        print_status(status);
        return;
    }
    database_open=true;
    Serial.print(F("Reopened; count="));
    Serial.println((unsigned long)pdb_count(&db));
}

static void handle_command(const char *line) {
    if (!strcmp(line,"HELP")) { print_help(); return; }
    if (!strcmp(line,"FORMAT")) {
        if (database_open) {
            pdb_status status=pdb_close(&db);
            database_open=false;
            if (status!=PDB_OK) { print_status(status); return; }
        }
        pdb_status status=pdb_open(&db,&config,1);
        database_open=(status==PDB_OK);
        if (database_open) Serial.println(F("Created empty EEPROM database."));
        else print_status(status);
        return;
    }
    if (!strcmp(line,"REOPEN")) { reopen_database(); return; }
    if (!database_open) {
        Serial.println(F("Database closed. Type FORMAT to create or REOPEN to retry."));
        return;
    }
    if (!strcmp(line,"MEASURE") || !strcmp(line,"ADD")) {
        uint16_t millimetres=0;
        if (!measure_distance(&millimetres)) {
            Serial.println(F("No echo; check sensor wiring and target. Nothing saved."));
            return;
        }
        if (!strcmp(line,"MEASURE")) {
            Serial.print(F("distance_mm="));
            Serial.println(millimetres);
            return;
        }
        if (pdb_count(&db) && db.last_key>=UINT32_MAX) {
            Serial.println(F("Demo key limit reached.")); return;
        }
        uint64_t key=pdb_count(&db)?db.last_key+1:1;
        uint16_t reading=millimetres|kDistanceTag;
        uint8_t value[2]={(uint8_t)reading,(uint8_t)(reading>>8)};
        pdb_status status=pdb_put(&db,key,value,sizeof(value));
        if (status==PDB_OK) print_record(key,value);
        else print_status(status);
        return;
    }
    if (!strcmp(line,"COUNT")) {
        Serial.print(F("count="));
        Serial.println((unsigned long)pdb_count(&db));
        return;
    }
    if (!strcmp(line,"LIST")) {
        pdb_iter iterator;
        pdb_status status=pdb_iter_range(&db,0,UINT64_MAX,&iterator);
        if (status!=PDB_OK) { print_status(status); return; }
        for (;;) {
            uint64_t key=0; uint8_t value[2]; uint16_t length=0;
            status=pdb_iter_next(&db,&iterator,&key,value,sizeof(value),&length);
            if (status==PDB_NOT_FOUND) return;
            if (status!=PDB_OK || length!=sizeof(value)) {
                print_status(status==PDB_OK?PDB_CORRUPT:status); return;
            }
            print_record(key,value);
        }
    }
    if (!strncmp(line,"READ ",5)) {
        char *end=0;
        errno=0;
        unsigned long key=strtoul(line+5,&end,10);
        if (errno==ERANGE || end==line+5 || *end!='\0' || key==0) {
            Serial.println(F("Use READ <positive integer>.")); return;
        }
        uint8_t value[2]; uint16_t length=0;
        pdb_status status=pdb_get(&db,(uint64_t)key,value,sizeof(value),&length);
        if (status==PDB_OK && length==sizeof(value)) print_record(key,value);
        else print_status(status==PDB_OK?PDB_CORRUPT:status);
        return;
    }
    Serial.println(F("Unknown command. Type HELP."));
}

void redboard_setup() {
    Serial.begin(115200);
    pinMode(kTrigPin,OUTPUT);
    pinMode(kEchoPin,INPUT);
    digitalWrite(kTrigPin,LOW);
    memset(&config,0,sizeof(config));
    if (EEPROM.length()<(int)(kPageSize*kPageCount)) {
        Serial.println(F("EEPROM too small for this example."));
        return;
    }
    config.storage.context=0;
    config.storage.read=eeprom_read_page;
    config.storage.write=eeprom_write_page;
    config.storage.erase=eeprom_erase_page;
    config.storage.flush=eeprom_flush;
    config.storage.close=eeprom_close;
    config.buffer=page_buffers;
    config.buffer_size=sizeof(page_buffers);
    config.page_size=kPageSize;
    config.page_count=kPageCount;
    config.fixed_value_size=2;
    Serial.println(F("PebbleDB RedBoard distance logger"));
    print_help();
    reopen_database();
}

static void finish_command() {
    if (command_overflow) Serial.println(F("Command too long. Send one command at a time."));
    else {
        command[command_length]='\0';
        if (command_length) handle_command(command);
    }
    command_length=0;
    command_overflow=false;
}

void redboard_loop() {
    while (Serial.available()) {
        char ch=(char)Serial.read();
        command_last_byte_at=millis();
        if (ch=='\r' || ch=='\n') finish_command();
        else if (command_length<sizeof(command)-1) command[command_length++]=ch;
        else command_overflow=true;
    }
    /* Arduino Serial Monitor can send a command with "No line ending". */
    if ((command_length || command_overflow) &&
        (unsigned long)(millis()-command_last_byte_at)>=500UL) finish_command();
}
