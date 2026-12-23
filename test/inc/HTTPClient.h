#pragma once
#include <Arduino.h>
extern int simHttp, simHttpCalls; extern std::string simBody;
struct HTTPClient{ void setConnectTimeout(int){} void setTimeout(int){} template<class C>bool begin(C&,String){return true;} int GET(){simHttpCalls++;return simHttp;} String getString(){return String(simBody.c_str());} void end(){} };
