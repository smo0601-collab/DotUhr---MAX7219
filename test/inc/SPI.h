#pragma once
#define MSBFIRST 1
#define SPI_MODE0 0
struct SPISettings{SPISettings(int,int,int){}};
struct SPIClass{void begin(){} void begin(int,int,int,int){} void end(){} void beginTransaction(SPISettings){} void endTransaction(){} int transfer(int){return 0;}}; extern SPIClass SPI;
