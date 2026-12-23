#pragma once
#include <Arduino.h>
struct TwoWire{ bool present=false; uint8_t r[32]={0}; uint8_t ptr=0; int n=0; bool first;
 void begin(int,int){} void end(){} void setTimeOut(int){} void beginTransmission(int){first=true;}
 void write(uint8_t b){ if(first){ptr=b;first=false;} else r[ptr++]=b; } int endTransmission(){return present?0:2;}
 uint8_t requestFrom(uint8_t,uint8_t k){return present?k:0;} int read(){return r[ptr++];} }; extern TwoWire Wire;
