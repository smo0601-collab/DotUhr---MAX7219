#pragma once
#include <Arduino.h>
extern std::string simNvs; extern std::map<std::string,std::string> simNv2;
struct Preferences{ void begin(const char*,bool){} void end(){} void clear(){simNvs="";} String getString(const char*k,const char*d){if(*k!='c')return simNv2.count(k)?String(simNv2[k].c_str()):String(d);return simNvs.size()?String(simNvs.c_str()):String(d);} size_t putString(const char*k,const String&s){ if(s.length()>=4000)return 0; if(*k!='c'){simNv2[k]=s.c_str();return s.length();} simNvs=s.c_str(); return s.length();} };
