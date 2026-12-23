#include "common.h"
int main(){ simReal=true; simNvs="{\"v\":2,\"ssid\":\"Heimnetz\",\"pass\":\"geheim\",\"showText\":true,\"ldrEn\":true,\"alarms\":[{\"en\":true,\"h\":6,\"m\":30,\"days\":62},{\"en\":true,\"h\":8,\"m\":30,\"days\":65},{\"en\":false,\"h\":7,\"m\":0,\"days\":0}]}"; simNv2["text"]="Schönen Tag!"; simNv2["events"]="23.12.1990 Anna hat Geburtstag\n24.12. Frohe Weihnachten!"; Wire.present=true; simAdc=1480;
 setenv("TZ","CET-1CEST,M3.5.0,M10.5.0/3",1);tzset(); setTime(2026,12,23,12,47,20); rtcStore(time(nullptr)); Wire.r[0x11]=26;Wire.r[0x12]=64; simBody=wxJson(); setup(); if(simNtp)simNtp(nullptr);
 for(;;){loop(); if(simRestarts){simRestarts=0;restartPending=false;}} }
