#include "common.h"
int fails=0,n=0; 
#define OK(c,m) do{n++; bool r_=(c); if(!r_)fails++; printf("%s %s\n",r_?"  ok  ":"FEHLER",m);}while(0)
void run(uint32_t ms){ uint32_t t=millis(); while((uint32_t)(millis()-t)<ms) loop(); }
void coarse(uint64_t ms){ for(uint64_t i=0;i<ms;i+=1000){simMs+=999;loop();} }
JsonDocument J(){ JsonDocument d; deserializeJson(d,server.body); return d; }
void quiet(){ for(auto&a:cfg.alarms)a.en=false; cfg.showWeather=cfg.showDate=cfg.showText=false; cfg.nightEn=false; cfg.chime=false; }
int main(){
  // Alte v1.4-Einstellungen: volle Stunden müssen umgerechnet werden
  simNvs="{\"ssid\":\"Heimnetz\",\"pass\":\"geheim\",\"nightFrom\":22,\"nightTo\":7,\"webPass\":\"pw\",\"bright\":3,\"alarms\":[{\"en\":true,\"h\":6,\"m\":30,\"days\":62}]}";
  WiFi.net=false; setup();
  OK(cfg.nightFrom==1320&&cfg.nightTo==420,"alte Nachtzeiten uebernommen"); OK(cfg.ssid=="Heimnetz"&&cfg.alarms[0].m==30,"alte Einstellungen uebernommen");
  saveConfig(); cfg.nightFrom=0; loadConfig(); OK(cfg.nightFrom==1320,"v2-Format bleibt beim Neuladen gleich");
  run(24000); OK(!apActive,"kein Setup-WLAN vor 25 s"); run(3000); OK(apActive&&WiFi.ap,"Setup-WLAN bei Router-Ausfall");
  server.cred=false; OK(server.call(HTTP_GET,"/api/config")==401,"Router-Ausfall: Passwort gilt weiter (war Luecke)");
  int b=WiFi.begins; WiFi.stations=1; run(130000); OK(WiFi.begins==b,"keine WLAN-Versuche solange jemand im Setup-WLAN ist");
  WiFi.stations=0; WiFi.net=true; simBody=wxJson(); run(70000); OK(WiFi.st==3,"verbindet sich, wenn Router zurueck"); 
  setTime(2026,12,24,12,0); simBody=wxJson(); weatherRequested=true; if(simNtp)simNtp(nullptr); run(3000); OK(wx.valid&&wx.code2==73,"Wetter inkl. morgen");
  OK(wx.sunset==954&&wx.sunrise==493,"Sonnenzeiten"); printf("      %s\n",weatherLine().c_str());
  run(200000); OK(!apActive,"Setup-WLAN schaltet nach 2 min ab");
  server.cred=true;server.user="admin";server.pass="pw"; OK(server.call(HTTP_GET,"/api/status")==200,"Login klappt");
  server.hdr["Origin"]="http://boese.example"; server.hdr["Host"]="dotuhr.local"; OK(server.call(HTTP_POST,"/api/config","{\"bright\":9}")==403&&cfg.bright==3,"fremde Webseite abgewiesen");
  server.hdr["Origin"]="http://dotuhr.local"; OK(server.call(HTTP_POST,"/api/config","{\"bright\":4}")==200&&cfg.bright==4,"eigene Seite darf speichern"); server.hdr.clear();
  // Wetter veraltet
  WiFi.net=false; WiFi.st=6; coarse(2*3600*1000+60000); OK(!sceneEnabled(S_WEATHER),"altes Wetter verschwindet nach 2 h"); WiFi.net=true; coarse(30000);
  // Termine
  setTime(2026,12,24,12,0); cfg.events="24.12. Heiligabend\r\n24.12.1990 Anna\n1.1. Neujahr\nMist\n24.12.\n"; OK(eventsToday()=="Heiligabend  -  Anna (36)","Termine/Geburtstag mit Alter"); cfg.events="";
  // Wecker
  quiet(); cfg.gentle=false; cfg.nightEn=true; cfg.nightOff=true; auto&a=cfg.alarms[0]; a={true,6,30,0x3E};
  setTime(2026,12,24,6,29,50); lastAlarmMin=-1; run(5000); OK(displayOff,"nachts aus"); OK(nextAlarmIn()==1,"naechster Wecker in 1 min"); simTones=0; run(7000);
  OK(alarmRinging&&!displayOff&&simTones>0,"Wecker klingelt trotz Nacht-Aus (Do)"); simPin[PIN_TOUCH]=1; run(200); simPin[PIN_TOUCH]=0; run(200);
  OK(!alarmRinging&&snoozeUntil,"Tippen = Schlummern"); run(8*60000); OK(!alarmRinging,"schlummert noch"); run(61000); OK(alarmRinging,"klingelt nach 9 min wieder");
  simPin[PIN_TOUCH]=1; run(1700); simPin[PIN_TOUCH]=0; run(200); OK(!alarmRinging&&!snoozeUntil,"Halten = Wecker aus"); run(10000); OK(displayOff,"danach wieder dunkel");
  setTime(2026,12,26,6,29,55); lastAlarmMin=-1; run(8000); OK(!alarmRinging,"Samstag: Mo-Fr-Wecker bleibt still");
  setTime(2026,12,28,6,29,55); lastAlarmMin=-1; run(500); simMs+=130000; run(500); OK(alarmRinging,"Wecker nach 2 min Blockade nachgeholt"); stopAlarm(false);
  setTime(2026,12,29,6,29,58); lastAlarmMin=-1; run(4000); stopAlarm(false); setTime(2026,12,29,6,29,58); run(5000); OK(!alarmRinging,"Zeitkorrektur: kein doppeltes Klingeln");
  a={true,9,0,0}; setTime(2026,12,29,8,59,58); run(4000); OK(alarmRinging&&!a.en,"einmaliger Wecker schaltet sich ab"); coarse(11*60000); OK(!alarmRinging,"hoert nach 10 min auf");
  a={true,0,0,1<<1}; setTime(2026,12,27,23,59,58); lastAlarmMin=-1; run(4000); OK(alarmRinging,"Mitternacht am richtigen Wochentag"); stopAlarm(false); a.en=false;
  // 25-Tage-Ueberlauf
  cfg.nightEn=true;cfg.nightOff=true; run(8000); simMs=0x7FFFFF00u; millis(); setTime(2027,1,20,23,0); run(5000); OK(displayOff,"nach 25 Tagen: Nacht-Aus klappt (war Fehler)");
  simMs=0xFFFFF000u; millis(); setTime(2027,2,10,23,0); run(10000); OK(displayOff,"nach 50 Tagen: Zaehler-Ueberlauf ok");
  // Nacht nach Sonne
  cfg.nightSun=true; setTime(2027,1,20,16,30); OK(isNight(),"Nacht ab Sonnenuntergang"); setTime(2027,1,20,12,0); OK(!isNight(),"mittags keine Nacht"); cfg.nightSun=false;
  cfg.nightFrom=1350; setTime(2027,1,20,22,29); OK(!isNight(),"22:29 noch Tag"); setTime(2027,1,20,22,30); OK(isNight(),"22:30 Nacht (minutengenau)"); cfg.nightOff=false; setTime(2027,1,20,12,0); run(1500);
  // Timer
  server.call(HTTP_GET,"/api/timer?min=1&sec=5"); run(200); OK(active==S_TIMER,"Timer laeuft"); show("Timer"); run(66000); OK(alarmRinging&&ringIdx==RING_TIMER,"Timer klingelt"); simPin[PIN_TOUCH]=1;run(200);simPin[PIN_TOUCH]=0;run(200); OK(!alarmRinging&&!snoozeUntil,"Tippen beendet Timer"); run(500); OK(active==S_CLOCK,"zurueck zur Uhr");
  // RTC
  Wire.present=true; rtcFound=true; setTime(2028,2,29,23,59,58); rtcWrite=true; run(1500); time_t want=time(nullptr); OK(llabs(rtcRead()-want)<=2,"DS3231 schreiben/lesen (Schaltjahr)"); Wire.r[15]=0x80; OK(rtcRead()==0,"leere RTC-Batterie wird erkannt");
  setTime(2026,7,1,12,0); rtcStore(time(nullptr)); timeval z={0,0}; settimeofday(&z,nullptr); rtcBegin(); struct tm t; getLocalTime(&t); OK(t.tm_hour==12&&t.tm_mon==6&&timeSource==3,"Start ohne Internet: Zeit aus RTC, Sommerzeit"); rtcFound=false;
  // Datum
  int bad=0; for(int i=0;i<366;i++){ setTime(2028,1,1,12,0); timeval v={time(nullptr)+i*86400,0}; settimeofday(&v,nullptr); drawDate(); struct tm q; getLocalTime(&q); const char*w[]={"So","Mo","Di","Mi","Do","Fr","Sa"}; int k=textWidth(w[q.tm_wday])+(q.tm_mday>9?7:3)+(q.tm_mon>8?7:3)+3; if(k>=W)bad++; } OK(!bad,"Datum passt an allen 366 Tagen auf 32 Pixel");
  setTime(2026,12,23,12,0); drawDate(); show("Datum"); utf8ToLatin1("5\xe2\x82\xac \xc3\x9f",txtBuf,900); mx->clear(); drawString(0,txtBuf); show("Euro");
  // OTA
  auto&u=server.r["/update"][0]; auto up=[&](std::vector<uint8_t> f){ server.up.status=UPLOAD_FILE_START;u.u(); server.up.status=UPLOAD_FILE_WRITE; for(size_t i=0;i<f.size();i+=1436){server.up.currentSize=min<size_t>(1436,f.size()-i);memcpy(server.up.buf,&f[i],server.up.currentSize);u.u();} server.up.status=UPLOAD_FILE_END;u.u(); return server.call(HTTP_POST,"/update"); };
  auto rd=[](const char*p){FILE*f=fopen(p,"rb");std::vector<uint8_t>v(3000000);v.resize(fread(v.data(),1,v.size(),f));fclose(f);return v;};
  int bg=Update.begun; OK(up(rd("../firmware/bin/DotUhr_komplett_0x0.bin"))==400&&Update.begun==bg&&!restartPending,"falsche Update-Datei abgelehnt (war Fehler)"); OK(up(std::vector<uint8_t>(5000,'x'))==400,"beliebige Datei abgelehnt");
  OK(up(rd("../firmware/bin/DotUhr_update_OTA.bin"))==200&&restartPending,"richtige Update-Datei angenommen"); restartPending=false;
  // Speichergrenze
  cfg.text="";cfg.events="";for(int i=0;i<900;i++){cfg.text+="ü";cfg.events+="\"\n";} {JsonDocument d;cfgToJson(d,true);cfgFromJson(d.as<JsonVariantConst>());} simNvs=""; saveConfig(); OK(simNvs.size()>0,"maximal lange Texte lassen sich speichern"); printf("      %zu Byte\n",simNvs.size()); cfg.text="Hallo";cfg.events="";
  {String a=cfg.events,b=cfg.text; cfg.events="x"; loadConfig();} cfg.text="Hallo";
  // Passwort-Reset
  quiet(); cfg.webPass="pw"; simPin[PIN_TOUCH]=1; run(40000); simPin[PIN_TOUCH]=0; run(300); OK(cfg.webPass=="pw","klemmender Sensor loescht Passwort nicht"); simPin[PIN_TOUCH]=1; run(11000); simPin[PIN_TOUCH]=0; run(300); OK(cfg.webPass=="","10 s halten setzt Passwort zurueck"); manualOff=false;
  // LDR
  cfg.ldrEn=true;cfg.bright=12; simAdc=100;ldrValue=-1;readLdr(); OK(ldrLevel(12)==0,"LDR dunkel"); simAdc=4000;ldrValue=-1;readLdr(); OK(ldrLevel(12)==12,"LDR hell"); cfg.ldrEn=false;
  // Dauerlauf: 3 Tage im Ablauf mit Zufalls-Touch und Nachrichten
  cfg=Config(); cfg.ssid="x"; cfg.showText=true; cfg.chime=true; cfg.alarms[1]={true,7,15,0x7F}; simBody=wxJson(); int rings=0; bool was=false; std::map<int,int> seen; srand(5); setTime(2026,12,1,0,0);
  for(int i=0;i<3*86400*4;i++){ simMs+=249; loop(); seen[active]++; if(alarmRinging&&!was)rings++; was=alarmRinging; if(rand()%9000==0)simPin[PIN_TOUCH]^=1; if(rand()%20000==0)server.call(HTTP_GET,"/api/message?text=Test+%C3%A4&wake=1&sound=1"); }
  printf("      klingelte %d x, Szenen:",rings); for(auto&x:seen)printf(" %s=%d",x.first<0?"-":sceneNames[x.first],x.second); puts(""); OK(rings>=3,"3 Tage Dauerlauf ohne Absturz");
  printf("\n%d Tests, %d Fehler\n",n,fails); return fails; }
