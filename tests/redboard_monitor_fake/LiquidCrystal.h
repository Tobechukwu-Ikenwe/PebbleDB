#ifndef FAKE_LCD_H
#define FAKE_LCD_H
#include <string>
class LiquidCrystal {
public:
    std::string rows[2];
    int column=0,row=0;
    LiquidCrystal(int,int,int,int,int,int) {}
    void begin(int,int) { rows[0]=rows[1]=std::string(16,' '); }
    void setCursor(int c,int r) { column=c; row=r; }
    void print(const char *s) { while (*s && column<16) rows[row][column++]=*s++; }
    void print(char c) { if (column<16) rows[row][column++]=c; }
    void print(int n) { print(std::to_string(n).c_str()); }
    void print(unsigned int n) { print(std::to_string(n).c_str()); }
    void print(unsigned long n) { print(std::to_string(n).c_str()); }
};
#endif
