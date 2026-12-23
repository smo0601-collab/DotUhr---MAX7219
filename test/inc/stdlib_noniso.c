#include <stdio.h>
#define F(n,T,f) char* n(T v,char*s,int r){sprintf(s,r==16?"%llx":f,(unsigned long long)v);return s;}
F(utoa,unsigned,"%llu") F(ultoa,unsigned long,"%llu") F(ulltoa,unsigned long long,"%llu") F(itoa,int,"%lld") F(ltoa,long,"%lld") F(lltoa,long long,"%lld")
char* dtostrf(double v,signed w,unsigned p,char*s){sprintf(s,"%*.*f",w,p,v);return s;}
