#pragma once
#include <Arduino.h>
enum{WL_CONNECTED=3,WL_DISCONNECTED=6}; enum{WIFI_STA=1,WIFI_AP=2,WIFI_AP_STA=3}; enum{WIFI_AUTH_OPEN=0}; enum{WIFI_POWER_8_5dBm=34};
#define WIFI_SCAN_RUNNING (-1)
struct IPA{String s; String toString(){return s;}};
struct WiFiT{ bool net=true; int st=6,begins=0,stations=0,mode_=0,scan=-2; bool ap=false;
 int status(){return st;} void mode(int m){mode_=m;} void setHostname(const char*){} void setAutoReconnect(bool){} void persistent(bool){}
 void begin(const char*,const char*){begins++; st=net?3:6;} void disconnect(){st=6;} void setTxPower(int){}
 void softAP(const char*){ap=true;} void softAPdisconnect(bool){ap=false;} IPA softAPIP(){return{"192.168.4.1"};} IPA localIP(){return{st==3?"192.168.178.42":"0.0.0.0"};}
 int softAPgetStationNum(){return stations;} String SSID(){return st==3?"Heimnetz":"";} String SSID(int i){return i?"Gast":"Heimnetz";} int RSSI(int i=0){return -55-i*9;} int encryptionType(int i){return i?0:3;}
 int scanComplete(){ if(scan==-1){scan=2;return -1;} return scan;} void scanNetworks(bool){scan=-1;} void scanDelete(){scan=-2;} }; extern WiFiT WiFi;
