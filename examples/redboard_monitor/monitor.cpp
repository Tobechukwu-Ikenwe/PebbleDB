#include <Arduino.h>
#include <LiquidCrystal.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "pebbledb/pebbledb.h"
#include "eeprom_storage.h"

/* Hardware and application settings. The PebbleDB implementation is unchanged. */
static const uint8_t kTrigPin=2;
static const uint8_t kEchoPin=3;
static const uint16_t kCriticalMm=200;
static const uint16_t kDetectedMm=500;
static const uint16_t kRearmMm=600;
static const unsigned long kMeasureIntervalMs=250UL;
static const unsigned long kRearmHoldMs=3000UL;
static const uint8_t kValueSize=8;
static const uint8_t kCompactSize=2;
static const uint8_t kValueTag=0xa1;
/* Compact events use 0xC/0xD in the high nibble; older two-byte values do not. */
static const uint16_t kDetectedTag=0xc000;
static const uint16_t kCriticalTag=0xd000;

LiquidCrystal lcd(13,12,11,10,9,8);
static uint8_t page_buffers[kPageSize*2];
static pdb_db db;
static pdb_config config;
static bool database_open=false;
static bool logging_paused=false;
static bool sensor_valid=false;
static bool sensor_no_echo=false;
static bool epoch_initialized=false;
static uint32_t boot_epoch=0;
static uint16_t current_mm=0;
static uint8_t stable_state=3;
static uint8_t last_recorded_state=0; /* CLEAR arms the next alert. */
static uint8_t candidate_state=3;
static uint8_t candidate_count=0;
static bool clear_timer_active=false;
static unsigned long clear_since=0;
static uint16_t recent_mm[3];
static uint8_t recent_count=0;
static uint8_t recent_next=0;
static unsigned long next_measure_at=0;
static unsigned long lcd_test_until=0;
static char command[32];
static uint8_t command_length=0;
static bool command_overflow=false;
static unsigned long command_last_byte_at=0;

static const char *state_name(uint8_t state) {
    switch (state) {
    case 0: return "CLEAR";
    case 1: return "DETECTED";
    case 2: return "CRITICAL";
    default: return "CHECKING";
    }
}

static uint8_t classify(uint16_t mm) {
    if (mm<=kCriticalMm) return 2;
    if (mm<=kDetectedMm) return 1;
    return 0;
}

static uint8_t max_records() { return config.fixed_value_size==kCompactSize?17:11; }

static uint16_t median3(uint16_t a, uint16_t b, uint16_t c) {
    if (a>b) { uint16_t t=a; a=b; b=t; }
    if (b>c) { uint16_t t=b; b=c; c=t; }
    if (a>b) { uint16_t t=a; a=b; b=t; }
    return b;
}

static bool measure_mm(uint16_t *mm) {
    digitalWrite(kTrigPin,LOW);
    delayMicroseconds(2);
    digitalWrite(kTrigPin,HIGH);
    delayMicroseconds(10);
    digitalWrite(kTrigPin,LOW);
    unsigned long echo_us=pulseIn(kEchoPin,HIGH,30000UL);
    if (!echo_us) return false;
    /* Round-trip sound travel at about 343 m/s. */
    unsigned long distance=(echo_us*343UL+1000UL)/2000UL;
    if (distance<20UL || distance>4000UL) return false;
    *mm=(uint16_t)distance;
    return true;
}

static void encode_value(uint8_t value[kValueSize], unsigned long timestamp,
                         uint16_t mm, uint8_t state) {
    value[0]=kValueTag;
    value[1]=state;
    value[2]=(uint8_t)mm;
    value[3]=(uint8_t)(mm>>8);
    for (uint8_t i=0;i<4;i++) value[4+i]=(uint8_t)(timestamp>>(8*i));
}

static bool decode_value(const uint8_t value[kValueSize], uint16_t *mm,
                         uint8_t *state, uint32_t *timestamp) {
    if (value[0]!=kValueTag || value[1]>2) return false;
    *state=value[1];
    *mm=(uint16_t)value[2]|((uint16_t)value[3]<<8);
    if (*mm<20 || *mm>4000) return false;
    *timestamp=0;
    for (uint8_t i=0;i<4;i++) *timestamp|=(uint32_t)value[4+i]<<(8*i);
    return true;
}

static bool decode_event(uint64_t key, const uint8_t *value, uint16_t length,
                         uint16_t *mm, uint8_t *state, uint32_t *timestamp) {
    if (length==kValueSize) return decode_value(value,mm,state,timestamp);
    if (length!=kCompactSize) return false;
    uint16_t packed=(uint16_t)value[0]|((uint16_t)value[1]<<8);
    uint16_t tag=packed&0xf000;
    if (tag!=kDetectedTag && tag!=kCriticalTag) return false;
    *mm=packed&0x0fff;
    if (*mm<20 || *mm>4000) return false;
    *state=tag==kDetectedTag?1:2;
    *timestamp=(uint32_t)key;
    return true;
}

static void print_status_code(pdb_status status) {
    Serial.print(F("PebbleDB error="));
    Serial.print((int)status);
    Serial.print(' ');
    switch (status) {
    case PDB_NOT_FOUND: Serial.println(F("not found")); break;
    case PDB_INVALID: Serial.println(F("invalid configuration or input")); break;
    case PDB_IO: Serial.println(F("storage I/O")); break;
    case PDB_CORRUPT: Serial.println(F("no compatible or valid database")); break;
    case PDB_FULL: Serial.println(F("storage full")); break;
    case PDB_ORDER: Serial.println(F("key order")); break;
    case PDB_BUFFER_TOO_SMALL: Serial.println(F("output buffer too small")); break;
    case PDB_UNCERTAIN: Serial.println(F("write outcome uncertain; reopen")); break;
    default: Serial.println(F("unknown")); break;
    }
}

static void print_distance(uint16_t mm) {
    Serial.print(mm/10);
    Serial.print('.');
    Serial.print(mm%10);
    Serial.print(F(" cm"));
}

static void print_record(uint64_t key, const uint8_t value[kValueSize], uint16_t length) {
    uint16_t mm=0;
    uint8_t state=3;
    uint32_t timestamp=0;
    Serial.print(F("key="));
    if (length==kCompactSize) {
        uint16_t packed=(uint16_t)value[0]|((uint16_t)value[1]<<8);
        if ((packed&0xf000)!=kDetectedTag && (packed&0xf000)!=kCriticalTag) {
            Serial.print((unsigned long)key);
            if (packed&0x8000) {
                Serial.print(F(" old_distance_mm="));
                Serial.println(packed&0x7fff);
            } else {
                Serial.print(F(" old_adc="));
                Serial.println(packed);
            }
            return;
        }
        Serial.print((unsigned long)(key>>32));
        Serial.print(':');
        Serial.print((unsigned long)(uint32_t)key);
    } else Serial.print((unsigned long)key);
    if (!decode_event(key,value,length,&mm,&state,&timestamp)) {
        Serial.println(F(" invalid application event"));
        return;
    }
    Serial.print(F(" uptime_ms="));
    Serial.print((unsigned long)timestamp);
    Serial.print(F(" distance="));
    print_distance(mm);
    Serial.print(F(" state="));
    Serial.println(state_name(state));
}

static void lcd_row(uint8_t row, const char *message) {
    lcd.setCursor(0,row);
    lcd.print(F("                "));
    lcd.setCursor(0,row);
    lcd.print(message);
}

static void show_lcd() {
    if (lcd_test_until && (int32_t)(millis()-lcd_test_until)<0) return;
    lcd.setCursor(0,0);
    lcd.print(F("                "));
    lcd.setCursor(0,0);
    if (sensor_valid) {
        lcd.print(F("DIST: "));
        lcd.print(current_mm/10);
        lcd.print('.');
        lcd.print(current_mm%10);
        lcd.print(F("cm"));
    } else if (sensor_no_echo) lcd.print(F("DIST: NO ECHO"));
    else lcd.print(F("DIST: WAITING"));
    lcd_row(1,state_name(stable_state));
    lcd.setCursor((uint8_t)strlen(state_name(stable_state)),1);
    if (database_open) {
        lcd.print(F(" N:"));
        lcd.print((unsigned long)pdb_count(&db));
    } else lcd.print(F(" NO DB"));
}

static bool restore_last_event() {
    last_recorded_state=0;
    if (!pdb_count(&db)) return true;
    uint8_t value[kValueSize];
    uint16_t length=0;
    pdb_status status=pdb_get(&db,db.last_key,value,sizeof(value),&length);
    if (status!=PDB_OK || length!=config.fixed_value_size) {
        print_status_code(status==PDB_OK?PDB_CORRUPT:status);
        return false;
    }
    uint16_t mm=0;
    uint8_t state=3;
    uint32_t timestamp=0;
    if (decode_event(db.last_key,value,length,&mm,&state,&timestamp))
        last_recorded_state=state;
    else if (length!=kCompactSize) {
        Serial.println(F("Last record has an invalid application value."));
        return false;
    }
    return true;
}

static bool eeprom_is_blank() {
    for (int address=0;address<(int)(kPageSize*kPageCount);address++)
        if (EEPROM.read(address)!=0xff) return false;
    return true;
}

static void print_history();

static void open_existing() {
    if (database_open) {
        pdb_status close_status=pdb_close(&db);
        database_open=false;
        if (close_status!=PDB_OK) {
            print_status_code(close_status);
            logging_paused=true;
            return;
        }
    }
    config.fixed_value_size=kCompactSize;
    pdb_status status=pdb_open(&db,&config,0);
    if (status==PDB_CORRUPT) {
        config.fixed_value_size=kValueSize;
        status=pdb_open(&db,&config,0);
    }
    if (status==PDB_CORRUPT && eeprom_is_blank()) {
        config.fixed_value_size=kCompactSize;
        status=pdb_open(&db,&config,1);
        if (status==PDB_OK) Serial.println(F("Created database on blank EEPROM."));
    }
    database_open=(status==PDB_OK);
    if (!database_open) {
        Serial.println(F("PebbleDB could not open nonblank EEPROM; data was not erased."));
        print_status_code(status);
        logging_paused=true;
    } else {
        if (!epoch_initialized) {
            uint32_t high=(uint32_t)(db.last_key>>32);
            boot_epoch=high==UINT32_MAX?UINT32_MAX:high+1;
            epoch_initialized=true;
        }
        logging_paused=(pdb_count(&db)>=max_records() ||
                        (config.fixed_value_size==kCompactSize &&
                         boot_epoch==UINT32_MAX) || !restore_last_event());
        Serial.print(F("PebbleDB reopened; saved records="));
        Serial.println((unsigned long)pdb_count(&db));
        Serial.print(F("Value bytes="));
        Serial.println((int)config.fixed_value_size);
        if (logging_paused) Serial.println(F("Alert logging stopped; inspect STATUS and HISTORY."));
        print_history();
    }
    show_lcd();
}

static void save_event(unsigned long now) {
    if (!sensor_valid || stable_state>2) { clear_timer_active=false; return; }
    if (stable_state==0) {
        if (current_mm<kRearmMm) { clear_timer_active=false; return; }
        if (!clear_timer_active) { clear_timer_active=true; clear_since=now; }
        if ((unsigned long)(now-clear_since)>=kRearmHoldMs)
            last_recorded_state=0;
        return;
    }
    clear_timer_active=false;
    if (!database_open || logging_paused || stable_state==last_recorded_state) return;
    if (pdb_count(&db)>=max_records()) {
        logging_paused=true;
        Serial.println(F("Storage full; alert logging stopped."));
        return;
    }
    uint8_t value[kValueSize];
    uint64_t key=0;
    uint16_t length=config.fixed_value_size;
    if (length==kCompactSize) {
        if (boot_epoch==UINT32_MAX) {
            logging_paused=true;
            Serial.println(F("Key epoch exhausted; logging stopped."));
            return;
        }
        key=((uint64_t)boot_epoch<<32)|now;
        if (key<=db.last_key) {
            uint32_t high=(uint32_t)(db.last_key>>32);
            if (high==UINT32_MAX) {
                logging_paused=true;
                Serial.println(F("Key epoch exhausted; logging stopped."));
                return;
            }
            boot_epoch=high+1;
            key=((uint64_t)boot_epoch<<32)|now;
        }
        uint16_t packed=(stable_state==1?kDetectedTag:kCriticalTag)|current_mm;
        value[0]=(uint8_t)packed;
        value[1]=(uint8_t)(packed>>8);
    } else {
        if (db.count && db.last_key==UINT64_MAX) {
            logging_paused=true;
            Serial.println(F("Key limit reached; logging stopped."));
            return;
        }
        key=db.count?db.last_key+1:1;
        encode_value(value,now,current_mm,stable_state);
    }
    pdb_status status=pdb_put(&db,key,value,length);
    if (status==PDB_OK) {
        last_recorded_state=stable_state;
        Serial.print(F("SAVED "));
        print_record(key,value,length);
        Serial.print(F("Total saved="));
        Serial.println((unsigned long)pdb_count(&db));
        if (pdb_count(&db)>=max_records()) {
            logging_paused=true;
            Serial.println(F("Storage full; alert logging stopped. HISTORY remains available."));
        }
    } else {
        print_status_code(status);
        Serial.println(F("Logging stopped. Use REOPEN to inspect committed records."));
        logging_paused=true;
    }
    show_lcd();
}

static void measure_once(unsigned long now) {
    uint16_t mm=0;
    if (!measure_mm(&mm)) {
        sensor_valid=false;
        sensor_no_echo=true;
        clear_timer_active=false;
        stable_state=3;
        candidate_state=3;
        candidate_count=0;
        recent_count=0;
        recent_next=0;
        show_lcd();
        return;
    }
    recent_mm[recent_next]=mm;
    sensor_no_echo=false;
    recent_next=(uint8_t)((recent_next+1)%3);
    if (recent_count<3) recent_count++;
    if (recent_count<3) {
        sensor_valid=false;
        stable_state=3;
        show_lcd();
        return;
    }
    current_mm=median3(recent_mm[0],recent_mm[1],recent_mm[2]);
    sensor_valid=true;
    uint8_t observed=classify(current_mm);
    if (observed==candidate_state) {
        if (candidate_count<3) candidate_count++;
    } else {
        candidate_state=observed;
        candidate_count=1;
    }
    uint8_t previous_state=stable_state;
    if (candidate_count>=3) stable_state=observed;
    else if (stable_state!=observed) stable_state=3;
    if (stable_state!=previous_state && (stable_state==1 || stable_state==2)) {
        Serial.print(F("STATE "));
        Serial.print(state_name(stable_state));
        Serial.print(F(" distance="));
        print_distance(current_mm);
        Serial.println();
    }
    show_lcd();
    save_event(now);
}

static void print_help() {
    Serial.println(F("Commands: STATUS, HISTORY, READ <key>, REOPEN, LCDTEST, FORMAT YES, HELP"));
    Serial.println(F("Starts automatically. FORMAT YES erases EEPROM if requested."));
}

static void print_system_status() {
    Serial.print(F("sensor="));
    if (sensor_valid) { print_distance(current_mm); Serial.print(' '); }
    else Serial.print(F("invalid "));
    Serial.print(F("state="));
    Serial.println(state_name(stable_state));
    Serial.print(F("database="));
    Serial.print(database_open?F("open"):F("unavailable"));
    Serial.print(F(" saved="));
    Serial.print(database_open?(unsigned long)pdb_count(&db):0UL);
    Serial.print(F(" logging="));
    Serial.println(database_open&&!logging_paused?F("active"):F("stopped"));
}

static void print_history() {
    if (!database_open) { Serial.println(F("Database unavailable.")); return; }
    pdb_iter iterator;
    pdb_status status=pdb_iter_range(&db,0,UINT64_MAX,&iterator);
    if (status!=PDB_OK) { print_status_code(status); return; }
    for (;;) {
        uint64_t key=0;
        uint8_t value[kValueSize];
        uint16_t length=0;
        status=pdb_iter_next(&db,&iterator,&key,value,sizeof(value),&length);
        if (status==PDB_NOT_FOUND) break;
        if (status!=PDB_OK) { print_status_code(status); return; }
        if (length!=config.fixed_value_size) {
            Serial.println(F("Unexpected record length.")); return;
        }
        print_record(key,value,length);
    }
    Serial.print(F("Total saved="));
    Serial.println((unsigned long)pdb_count(&db));
}

static void handle_command(const char *line) {
    if (!strcmp(line,"HELP")) { print_help(); return; }
    if (!strcmp(line,"STATUS")) { print_system_status(); return; }
    if (!strcmp(line,"HISTORY")) { print_history(); return; }
    if (!strcmp(line,"REOPEN")) { open_existing(); return; }
    if (!strcmp(line,"LCDTEST")) {
        lcd_row(0,"LCD TEST 1234567");
        lcd_row(1,"ROW 2 WORKS");
        lcd_test_until=millis()+3000UL;
        Serial.println(F("LCD test shown for 3 seconds."));
        return;
    }
    if (!strcmp(line,"FORMAT YES")) {
        if (database_open) {
            pdb_status status=pdb_close(&db);
            database_open=false;
            if (status!=PDB_OK) { print_status_code(status); return; }
        }
        config.fixed_value_size=kCompactSize;
        pdb_status status=pdb_open(&db,&config,1);
        database_open=(status==PDB_OK);
        logging_paused=!database_open;
        last_recorded_state=0;
        boot_epoch=1;
        epoch_initialized=true;
        if (database_open) Serial.println(F("Created empty monitoring database; old EEPROM records erased."));
        else print_status_code(status);
        show_lcd();
        return;
    }
    if (!strncmp(line,"READ ",5)) {
        if (!database_open) { Serial.println(F("Database unavailable.")); return; }
        if (line[5]<'0' || line[5]>'9') {
            Serial.println(F("Use READ <key> or READ <epoch>:<uptime>.")); return;
        }
        errno=0;
        char *end=0;
        unsigned long first=strtoul(line+5,&end,10);
        bool invalid=(errno==ERANGE || first>UINT32_MAX);
        uint64_t requested=first;
        if (*end==':' && !invalid) {
            const char *second_text=end+1;
            if (*second_text<'0' || *second_text>'9') invalid=true;
            else {
                errno=0;
                unsigned long second=strtoul(second_text,&end,10);
                invalid=(errno==ERANGE || second>UINT32_MAX);
                requested=((uint64_t)first<<32)|second;
            }
        }
        if (invalid || *end!='\0' || !requested) {
            Serial.println(F("Use READ <key> or READ <epoch>:<uptime>.")); return;
        }
        uint8_t value[kValueSize];
        uint16_t length=0;
        pdb_status status=pdb_get(&db,requested,value,sizeof(value),&length);
        if (status==PDB_OK && length==config.fixed_value_size)
            print_record(requested,value,length);
        else if (status==PDB_NOT_FOUND) Serial.println(F("Key not found."));
        else print_status_code(status==PDB_OK?PDB_CORRUPT:status);
        return;
    }
    Serial.println(F("Unknown command. Type HELP."));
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

void monitor_setup() {
    Serial.begin(115200);
    lcd.begin(16,2);
    pinMode(kTrigPin,OUTPUT);
    pinMode(kEchoPin,INPUT);
    digitalWrite(kTrigPin,LOW);
    lcd_row(0,"PebbleDB monitor");
    lcd_row(1,"Starting...");
    lcd_test_until=millis()+2000UL;
    Serial.println(F("PebbleDB RedBoard proximity monitor"));
    print_help();
    memset(&config,0,sizeof(config));
    if (EEPROM.length()<(int)(kPageSize*kPageCount)) {
        Serial.println(F("EEPROM too small; logging disabled."));
        logging_paused=true;
    } else {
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
        config.fixed_value_size=kCompactSize;
        open_existing();
    }
    next_measure_at=millis();
    show_lcd();
}

void monitor_loop() {
    while (Serial.available()) {
        char ch=(char)Serial.read();
        command_last_byte_at=millis();
        if (ch=='\r' || ch=='\n') finish_command();
        else if (command_length<sizeof(command)-1) command[command_length++]=ch;
        else command_overflow=true;
    }
    unsigned long now=millis();
    if ((command_length || command_overflow) &&
        (unsigned long)(now-command_last_byte_at)>=500UL) finish_command();
    if (lcd_test_until && (int32_t)(now-lcd_test_until)>=0) {
        lcd_test_until=0;
        show_lcd();
    }
    if ((int32_t)(now-next_measure_at)>=0) {
        next_measure_at=now+kMeasureIntervalMs;
        measure_once(now);
    }
}
