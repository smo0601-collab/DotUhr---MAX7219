#pragma once
#include <Arduino.h>
#define UPDATE_SIZE_UNKNOWN 0xFFFFFFFF
struct UpdateT{ size_t n=0; int begun=0,ended=0; bool begin(size_t){begun++;n=0;return true;} size_t write(uint8_t*,size_t k){n+=k;return k;} size_t progress(){return n;} size_t size(){return 1966080;} bool end(bool){ended++;return true;} void abort(){} bool hasError(){return false;} }; extern UpdateT Update;
