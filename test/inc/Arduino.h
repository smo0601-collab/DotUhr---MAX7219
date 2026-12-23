#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <time.h>
#include <sys/time.h>
#include <functional>
#include <algorithm>
#include <string>
#include <map>
#include <vector>
#include "pgmspace.h"
#include "WString.h"
using std::min; using std::max;
#define ESP_ARDUINO_VERSION_MAJOR 2
#define HIGH 1
#define LOW 0
#define OUTPUT 1
#define INPUT 0
typedef uint8_t byte; typedef bool boolean;
#define constrain(a,l,h) ((a)<(l)?(l):((a)>(h)?(h):(a)))
#define bitRead(v,b) (((v)>>(b))&1)
#define bitSet(v,b) ((v)|=(1UL<<(b)))
#define bitClear(v,b) ((v)&=~(1UL<<(b)))
#define bitWrite(v,b,x) ((x)?bitSet(v,b):bitClear(v,b))
#define highByte(w) ((uint8_t)((w)>>8))
#define lowByte(w) ((uint8_t)((w)&0xff))
#define pdPASS 1
extern uint32_t simMs; extern int simPin[32], simAdc, simTone, simTones, simRestarts; extern bool simReal;
uint32_t millis(); void delay(uint32_t);
inline void pinMode(int,int){} inline int digitalRead(int p){return simPin[p];}
inline void digitalWrite(int p,int v){simPin[p]=v;} inline int analogRead(int){return simAdc;}
inline void tone(int,unsigned f){simTone=f;simTones++;} inline void noTone(int){simTone=0;}
bool getLocalTime(struct tm*,uint32_t=5000);
inline int xTaskCreate(void(*f)(void*),const char*,int,void* a,int,void*){f(a);return 1;}
inline void vTaskDelete(void*){}
struct SerialT{ void begin(int){} void println(const String&s){printf("%s\n",s.c_str());} void println(const char*s){printf("%s\n",s);} void print(const char*s){printf("%s",s);} template<class...A>void printf(const char*f,A...a){::printf(f,a...);} }; extern SerialT Serial;
struct EspT{ void restart(){simRestarts++;} int getFreeHeap(){return 200000;} }; extern EspT ESP;
inline void shiftOut(int,int,int,uint8_t){}
#ifndef MSBFIRST
#define MSBFIRST 1
#endif
struct Print{ virtual size_t write(uint8_t)=0; virtual size_t write(const uint8_t*b,size_t n){size_t k=0;while(n--)k+=write(*b++);return k;} size_t write(const char*s){return write((const uint8_t*)s,strlen(s));} size_t print(const char*s){return write(s);} };
inline long random(long a){return ::rand()%a;} inline long random(long a,long b){return a+::rand()%(b-a);} inline void randomSeed(int){}
