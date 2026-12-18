#ifndef FAKE_EEPROM_H
#define FAKE_EEPROM_H
#include <stdint.h>
class FakeEEPROM {
public:
    uint8_t bytes[1024];
    int length() const { return 1024; }
    uint8_t read(int address) const { return bytes[address]; }
    void update(int address,uint8_t value) { bytes[address]=value; }
};
extern FakeEEPROM EEPROM;
#endif
