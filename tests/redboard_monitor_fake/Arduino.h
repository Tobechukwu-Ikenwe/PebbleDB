#ifndef FAKE_ARDUINO_H
#define FAKE_ARDUINO_H
#include <stdint.h>
#include <string>
#include <deque>
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT 0
#define F(x) x
extern unsigned long fake_now;
extern unsigned long fake_echo;
unsigned long millis();
void pinMode(uint8_t,int);
void digitalWrite(uint8_t,int);
void delayMicroseconds(unsigned int);
unsigned long pulseIn(uint8_t,int,unsigned long);
class FakeSerial {
public:
    std::string output;
    std::deque<char> input;
    void begin(unsigned long) {}
    int available() { return (int)input.size(); }
    int read() { int c=input.front(); input.pop_front(); return c; }
    void print(const char *s) { output+=s; }
    void print(char c) { output+=c; }
    void print(int n) { output+=std::to_string(n); }
    void print(unsigned int n) { output+=std::to_string(n); }
    void print(long n) { output+=std::to_string(n); }
    void print(unsigned long n) { output+=std::to_string(n); }
    template <typename T> void println(T value) { print(value); output+='\n'; }
    void println() { output+='\n'; }
};
extern FakeSerial Serial;
#endif
