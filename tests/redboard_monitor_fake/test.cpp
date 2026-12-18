#include <cassert>
#include <cstdio>
#include <cstring>
#include "Arduino.h"
#include "EEPROM.h"
unsigned long fake_now=0;
unsigned long fake_echo=0;
FakeSerial Serial;
FakeEEPROM EEPROM;
unsigned long millis() { return fake_now; }
void pinMode(uint8_t,int) {}
void digitalWrite(uint8_t,int) {}
void delayMicroseconds(unsigned int) {}
unsigned long pulseIn(uint8_t,int,unsigned long) { return fake_echo; }
#include "../../examples/redboard_monitor/monitor.cpp"
static void send(const char *s) {
    while (*s) Serial.input.push_back(*s++);
    monitor_loop();
}
static void run_for(unsigned long duration) {
    unsigned long end=fake_now+duration;
    while (fake_now<end) { fake_now+=250; monitor_loop(); }
}
int main(int argc,char **argv) {
    if (argc!=3) return 1;
    if (!strcmp(argv[1],"write")) {
        memset(EEPROM.bytes,0xff,sizeof(EEPROM.bytes));
        monitor_setup();
        assert(database_open);
        assert(config.fixed_value_size==2);
        assert(Serial.output.find("Created database on blank EEPROM.")!=std::string::npos);
        Serial.output.clear();
        run_for(10000);
        send("HISTORY\n");
        assert(Serial.output.find("Total saved=0")!=std::string::npos);
        assert(Serial.output.find("SAVED ")==std::string::npos);
        fake_echo=5831; run_for(6000);
        assert(pdb_count(&db)==0);
        assert(lcd.rows[1].find("CLEAR")!=std::string::npos);
        fake_echo=2041; run_for(6000);
        assert(pdb_count(&db)==1);
        assert(lcd.rows[1].find("DETECTED")!=std::string::npos);
        char read_command[32];
        snprintf(read_command,sizeof(read_command),"READ %lu:%lu\n",
                 (unsigned long)(db.last_key>>32),(unsigned long)(uint32_t)db.last_key);
        Serial.output.clear();
        send(read_command);
        assert(Serial.output.find("key=1:")!=std::string::npos);
        assert(Serial.output.find("state=DETECTED")!=std::string::npos);
        send("REOPEN\n");
        fake_echo=2041; run_for(6000);
        assert(pdb_count(&db)==1); /* Reopen does not duplicate an active event. */
        fake_echo=875; run_for(6000);
        assert(pdb_count(&db)==2);
        send("HISTORY\n");
        assert(Serial.output.find("state=CLEAR")==std::string::npos);
        assert(Serial.output.find("state=DETECTED")!=std::string::npos);
        assert(Serial.output.find("state=CRITICAL")!=std::string::npos);
        assert(lcd.rows[0].find("15.0cm")!=std::string::npos);
        assert(lcd.rows[1].find("CRITICAL")!=std::string::npos);
        uint32_t before=pdb_count(&db);
        fake_echo=0; run_for(6000);
        assert(pdb_count(&db)==before);
        assert(lcd.rows[0].find("NO ECHO")!=std::string::npos);
        assert(lcd.rows[0].find("15.0cm")==std::string::npos);
        fake_echo=875; run_for(6000);
        assert(pdb_count(&db)==before); /* Missing echo does not rearm. */
        send("LCDTEST\n");
        assert(lcd.rows[0]=="LCD TEST 1234567");
        run_for(3000);
        assert(lcd.rows[0].find("15.0cm")!=std::string::npos);
        fake_echo=5831; run_for(6000);
        assert(pdb_count(&db)==before); /* CLEAR is never stored. */
        fake_echo=875; run_for(6000);
        assert(pdb_count(&db)==before+1);
        fake_echo=5831; run_for(2000);
        fake_echo=875; run_for(2000);
        assert(pdb_count(&db)==before+1); /* Brief CLEAR does not rearm. */
        while (pdb_count(&db)<17) {
            fake_echo=5831; run_for(6000);
            before=pdb_count(&db);
            fake_echo=2041; run_for(2000);
            assert(pdb_count(&db)==before+1);
        }
        assert(pdb_count(&db)==17);
        assert(logging_paused);
        assert(Serial.output.find("PebbleDB error=")==std::string::npos);
        assert(Serial.output.find("nothing saved")==std::string::npos);
        assert(Serial.output.find("STATE DETECTED")!=std::string::npos);
        before=pdb_count(&db);
        fake_echo=5831; run_for(2000);
        fake_echo=2041; run_for(2000);
        assert(pdb_count(&db)==before);
        FILE *f=fopen(argv[2],"wb");
        assert(f); assert(fwrite(EEPROM.bytes,1,sizeof(EEPROM.bytes),f)==sizeof(EEPROM.bytes));
        assert(fwrite(&before,sizeof(before),1,f)==1);
        fclose(f);
        printf("simulated writes=%u, invalid readings saved=0\n",(unsigned)before);
        return 0;
    }
    if (!strcmp(argv[1],"old")) {
        memset(EEPROM.bytes,0xff,sizeof(EEPROM.bytes));
        uint8_t old_buffers[256];
        pdb_db old_db;
        pdb_config old_config={};
        old_config.storage.read=eeprom_read_page;
        old_config.storage.write=eeprom_write_page;
        old_config.storage.erase=eeprom_erase_page;
        old_config.storage.flush=eeprom_flush;
        old_config.storage.close=eeprom_close;
        old_config.buffer=old_buffers;
        old_config.buffer_size=sizeof(old_buffers);
        old_config.page_size=kPageSize;
        old_config.page_count=kPageCount;
        old_config.fixed_value_size=2;
        assert(pdb_open(&old_db,&old_config,1)==PDB_OK);
        uint8_t old_value[2]={42,0};
        assert(pdb_put(&old_db,1,old_value,2)==PDB_OK);
        assert(pdb_close(&old_db)==PDB_OK);
        uint8_t before[1024];
        memcpy(before,EEPROM.bytes,sizeof(before));
        monitor_setup();
        assert(database_open);
        assert(config.fixed_value_size==2);
        assert(pdb_count(&db)==1);
        assert(!memcmp(before,EEPROM.bytes,sizeof(before)));
        fake_echo=2041; run_for(6000);
        assert(pdb_count(&db)==2);
        Serial.output.clear();
        send("READ 1\n");
        assert(Serial.output.find("key=1 old_adc=42")!=std::string::npos);
        send("HISTORY\n");
        assert(Serial.output.find("old_adc=42")!=std::string::npos);
        assert(Serial.output.find("state=DETECTED")!=std::string::npos);
        printf("old two-byte database reopened and extended without erase\n");
        return 0;
    }
    if (!strcmp(argv[1],"old8")) {
        memset(EEPROM.bytes,0xff,sizeof(EEPROM.bytes));
        uint8_t old_buffers[256];
        pdb_db old_db;
        pdb_config old_config={};
        old_config.storage.read=eeprom_read_page;
        old_config.storage.write=eeprom_write_page;
        old_config.storage.erase=eeprom_erase_page;
        old_config.storage.flush=eeprom_flush;
        old_config.storage.close=eeprom_close;
        old_config.buffer=old_buffers;
        old_config.buffer_size=sizeof(old_buffers);
        old_config.page_size=kPageSize;
        old_config.page_count=kPageCount;
        old_config.fixed_value_size=8;
        assert(pdb_open(&old_db,&old_config,1)==PDB_OK);
        uint8_t old_value[8]={0xa1,1,0x5e,0x01,0xe8,0x03,0,0};
        assert(pdb_put(&old_db,1,old_value,8)==PDB_OK);
        assert(pdb_close(&old_db)==PDB_OK);
        uint8_t before[1024];
        memcpy(before,EEPROM.bytes,sizeof(before));
        monitor_setup();
        assert(database_open);
        assert(config.fixed_value_size==8);
        assert(pdb_count(&db)==1);
        assert(!memcmp(before,EEPROM.bytes,sizeof(before)));
        fake_echo=2041; run_for(6000);
        assert(pdb_count(&db)==1);
        fake_echo=5831; run_for(2000);
        fake_echo=875; run_for(6000);
        assert(pdb_count(&db)==2);
        printf("eight-byte database reopened and extended without erase\n");
        return 0;
    }
    FILE *f=fopen(argv[2],"rb");
    assert(f); assert(fread(EEPROM.bytes,1,sizeof(EEPROM.bytes),f)==sizeof(EEPROM.bytes));
    uint32_t expected=0;
    assert(fread(&expected,sizeof(expected),1,f)==1);
    fclose(f);
    monitor_setup();
    assert(database_open);
    assert(pdb_count(&db)==expected);
    assert(Serial.output.find("key=1:")!=std::string::npos);
    assert(Serial.output.find("Total saved=17")!=std::string::npos);
    send("HISTORY\n");
    assert(Serial.output.find("key=1")!=std::string::npos);
    assert(Serial.output.find("state=CRITICAL")!=std::string::npos);
    printf("simulated restart recovered %u records\n",(unsigned)pdb_count(&db));
    return 0;
}
