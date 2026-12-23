// DotUhr – Hauptprogramm (Einstellungen: siehe Pinbelegung unten)
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Update.h>
#include <SPI.h>
#include <Wire.h>
#include <MD_Parola.h>
#include <MD_MAX72xx.h>
#include <ArduinoJson.h>
#include <time.h>
#include <sys/time.h>
#include "esp_sntp.h"
#include "esp_task_wdt.h"
#include "webui.h"
#include "clockfonts.h"

// ---------------------------------------------------------------------------
//  Pinbelegung ESP32-C3 Super Mini  ->  MAX7219-Modul (Eingang, linke Seite)
// ---------------------------------------------------------------------------
#define PIN_CLK  4    // GPIO4  -> CLK
#define PIN_DIN  6    // GPIO6  -> DIN
#define PIN_CS   7    // GPIO7  -> CS
// VCC -> 5V-Pin,  GND -> GND

#define PIN_TOUCH   3   // TTP223 Touch-Sensor:  I/O -> GPIO3,  VCC -> 3V3,  GND -> GND
#define PIN_BUZZER 10   // Buzzer:  + (bzw. I/O) -> GPIO10,  - -> GND

// Optional – die Uhr läuft auch ohne diese Teile:
#define PIN_SDA     5   // Uhrenbaustein DS3231:  SDA -> GPIO5   (wird automatisch erkannt)
#define PIN_SCL    20   //                        SCL -> GPIO20,  VCC -> 3V3,  GND -> GND
#define PIN_LDR     0   // Lichtsensor:  3V3 -- LDR -- GPIO0 -- 10 kOhm -- GND

#define FW_VERSION   "2.0.0"
#define AP_NAME      "DotUhr-Setup"    // Einrichtungs-WLAN (offen, ohne Passwort)

// ---------------------------------------------------------------------------
//  Konfiguration
// ---------------------------------------------------------------------------
struct Config {
  String ssid, pass;
  String host     = "dotuhr";
  String tz       = "CET-1CEST,M3.5.0,M10.5.0/3";   // Europa/Berlin
  uint8_t hw      = 0;      // 0=FC16 1=GENERIC 2=PAROLA 3=ICSTATION
  uint8_t modules = 4;      // Anzahl 8x8-Module
  bool lowTx      = true;   // reduzierte Sendeleistung (hilft vielen Super-Mini-Boards)

  uint8_t bright  = 3;      // 0..15
  bool nightEn    = true;
  uint16_t nightFrom = 22 * 60, nightTo = 7 * 60;   // Minuten seit Mitternacht
  bool nightSun   = false;  // Nacht = Sonnenuntergang bis Sonnenaufgang (aus den Wetterdaten)
  uint8_t nightBright = 0;
  bool nightOff   = false;  // nachts Anzeige ganz aus
  bool ldrEn      = false;  // Helligkeit nach Lichtsensor
  uint16_t ldrDark = 200, ldrLight = 2500;          // Messwerte für "dunkel" und "hell"

  bool showClock  = true;  uint16_t clockSec = 20;
  uint8_t clockStyle = 1;   // 0=HH:MM 1=HH:MM+Sekundenbalken 2=HH:MM:SS klein
  bool blink      = true;  bool h24 = true;
  uint8_t clockFont = 0;   // 0=Klassik 1=Rund

  // Wecker
  struct Alarm { bool en = false; uint8_t h = 7, m = 0; uint8_t days = 0x3E; } alarms[3];  // days: Bit0=So … Bit6=Sa
  uint8_t sound   = 0;      // 0=Piepen 1=Melodie 2=Klingel
  uint8_t buzType = 0;      // 0=passiv (Ton) 1=aktiv (an/aus)
  uint8_t snooze  = 9;      // Schlummerzeit [min]
  uint8_t ringMax = 10;     // max. Klingeldauer [min]
  bool gentle     = true;   // sanft wecken: anfangs lange Pausen zwischen den Tönen
  bool chime      = false;  // Stundensignal (nicht nachts)
  // Touch
  bool touchEn = true, touchInv = false, touchBeep = true;
  bool touchToggle = false; // TTP223 im Selbsthalte-Modus (jede Berührung wechselt den Ausgang)
  // Zugang zur Web-Oberfläche (HTTP Basic Auth)
  bool authEn = true;
  String webUser = "admin";
  String webPass = "";      // Standard: leer

  bool showDate   = true;  uint16_t dateSec = 4;
  uint8_t dateStyle = 1;    // 0="12.11." 1="Do 12.11." 2=lang (Laufschrift)

  bool showWeather = true; uint16_t weatherSec = 6;
  bool weatherScroll = true;
  bool weatherTomorrow = true;   // Vorhersage für morgen in der Laufschrift
  float lat = 52.52f, lon = 13.405f;
  String city = "Berlin";

  bool showText   = false;
  String text     = "Hallo von der DotUhr!";
  bool showEvents = true;
  String events   = "";     // je Zeile "TT.MM. Text" oder "TT.MM.JJJJ Name" (mit Alter)
  uint8_t speed   = 35;     // ms pro Scroll-Schritt (kleiner = schneller)
} cfg;

Preferences prefs;
WebServer   server(80);
DNSServer   dns;

MD_Parola*  P  = nullptr;
MD_MAX72XX* mx = nullptr;
int16_t     W  = 32;        // Breite in Pixeln

// ---------------------------------------------------------------------------
//  Laufzeit-Zustand
// ---------------------------------------------------------------------------
bool     apActive = false;
uint32_t apStopAt = 0;
bool     mdnsUp = false;
bool     timeValid = false;
bool     nightActive = false;
bool     displayOff = false;
bool     restartPending = false;
uint32_t restartAt = 0;

struct Weather {
  bool valid = false;
  float temp = 0, feels = 0, tmax = 0, tmin = 0, wind = 0;
  int hum = 0, code = 0;
  int rain = -1;                              // Regenwahrscheinlichkeit heute [%]
  float tmax2 = 0, tmin2 = 0; int code2 = -1, rain2 = -1;    // morgen
  int sunrise = -1, sunset = -1;              // Minuten seit Mitternacht
  bool isDay = true;
  uint32_t fetchedAt = 0;
} wx;
uint32_t nextWeatherFetch = 0;
bool     weatherRequested = true;
#define WEATHER_MAX_AGE  (2UL * 3600 * 1000)  // ältere Daten nicht mehr anzeigen
bool weatherFresh() { return wx.valid && millis() - wx.fetchedAt < WEATHER_MAX_AGE; }

enum Scene : int8_t { S_CLOCK = 0, S_DATE, S_WEATHER, S_WTEXT, S_EVENT, S_TEXT, S_COUNT, S_MSG, S_INFO, S_TIMER };
const char* sceneNames[] = {"Uhr", "Datum", "Wetter", "Wetter-Text", "Termin", "Laufschrift", "", "Nachricht", "Info", "Timer"};
int8_t   scene = -1;          // aktuelle Szene im Ablauf
int8_t   active = -1;         // tatsächlich laufende Anzeige (inkl. MSG/INFO)
uint32_t sceneStart = 0;
bool     parolaRunning = false;
char     txtBuf[900];         // Puffer für Parola (Latin-1)

String   pendingMsg;  int pendingRepeat = 0;
String   infoMsg;     // z.B. Einrichtungs-Hinweis

bool     alarmRinging = false;
int8_t   ringIdx = -1;
uint32_t ringStart = 0, snoozeUntil = 0;
int      lastAlarmMin = -1;
bool     wakeOn = false;      // Anzeige trotz Nacht-Aus kurz eingeschaltet
uint32_t wakeUntil = 0;
void wakeDisplay(uint32_t ms) { wakeOn = ms > 0; wakeUntil = millis() + ms; }

bool     timerOn = false;     // Kurzzeit-Timer
uint32_t timerStopAt = 0, timerLen = 0;

bool     rtcFound = false;    // DS3231 vorhanden
float    rtcTemp = NAN;
volatile bool rtcWrite = false;   // Zeit wurde gestellt -> in den DS3231 übernehmen
float    ldrValue = -1;       // geglätteter Messwert
bool     manualOff = false;   // per Touch (lang drücken) ausgeschaltet
volatile uint8_t timeSource = 0;   // 0=nicht gestellt 1=Internet (NTP) 2=manuell 3=DS3231

// ---------------------------------------------------------------------------
//  Hilfsfunktionen: Text / Zeichensatz
// ---------------------------------------------------------------------------
// UTF-8 (Browser) -> Latin-1 (MD_MAX72XX-Schriftart enthält ä ö ü ß ° usw.)
void utf8ToLatin1(const String& in, char* out, size_t outLen) {
  size_t o = 0;
  const uint8_t* s = (const uint8_t*)in.c_str();
  while (*s && o < outLen - 1) {
    uint8_t c = *s++;
    if (c < 0x80) { out[o++] = (char)c; continue; }
    if ((c & 0xE0) == 0xC0 && *s) {                     // 2-Byte-Sequenz
      uint16_t cp = ((c & 0x1F) << 6) | (*s++ & 0x3F);
      out[o++] = cp < 256 ? (char)cp : '?';
      continue;
    }
    // 3/4-Byte-Sequenzen: Sonderfälle, sonst überspringen
    uint32_t cp = 0; int extra = 0;
    if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
    else if ((c & 0xF8) == 0xF0) { cp = c & 0x07; extra = 3; }
    while (extra-- && *s) cp = (cp << 6) | (*s++ & 0x3F);
    if (cp == 0x20AC) out[o++] = (char)0x80;             // €
    else if (cp == 0x2026) { for (uint8_t k = 0; k < 3 && o < outLen - 1; k++) out[o++] = '.'; }
    else if (cp == 0x2018 || cp == 0x2019 || cp == 0x201A) out[o++] = '\'';
    else if (cp == 0xFE0F || cp == 0x200D) continue;     // unsichtbare Emoji-Zusätze
    else if (cp == 0x2665 || cp == 0x2764) out[o++] = 3; // ♥ / ❤ -> Herz
    else if (cp == 0x2022) out[o++] = 7;                 // •
    else if (cp == 0x2013 || cp == 0x2014) out[o++] = '-';
    else if (cp == 0x201E || cp == 0x201C || cp == 0x201D) out[o++] = '"';
    else out[o++] = '?';
  }
  out[o] = 0;
}

int16_t textWidth(const char* s) {
  uint8_t buf[16]; int16_t w = 0;
  while (*s) { w += mx->getChar((uint8_t)*s++, sizeof(buf), buf) + 1; }
  return w > 0 ? w - 1 : 0;
}

// Pixel-Zeichnen mit x=0 links
inline void setCol(int16_t x, uint8_t v) { if (x >= 0 && x < W) mx->setColumn(W - 1 - x, v); }
inline void px(int16_t x, int16_t y, bool on = true) {
  if (x >= 0 && x < W && y >= 0 && y < 8) mx->setPoint(y, W - 1 - x, on);
}
int16_t drawChar(int16_t x, uint8_t c) {
  uint8_t buf[16];
  uint8_t w = mx->getChar(c, sizeof(buf), buf);
  for (uint8_t i = 0; i < w; i++) setCol(x + i, buf[i]);
  return w;
}
int16_t drawString(int16_t x, const char* s) {
  while (*s) x += drawChar(x, (uint8_t)*s++) + 1;
  return x;
}
// Zeichen zentriert in einer festen Zelle (Ziffern ohne "Springen")
void drawCharCell(int16_t x, uint8_t c, uint8_t cell = 5) {
  uint8_t buf[16];
  uint8_t w = mx->getChar(c, sizeof(buf), buf);
  int16_t off = (cell - w + 1) / 2;
  for (uint8_t i = 0; i < w; i++) setCol(x + off + i, buf[i]);
}

// Kleine 3x5-Ziffern für HH:MM:SS
const uint8_t DIGIT3x5[10][5] = {
  {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
  {7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7}};
void drawSmallDigit(int16_t x, int16_t y, uint8_t d) {
  for (uint8_t r = 0; r < 5; r++)
    for (uint8_t c = 0; c < 3; c++)
      if (DIGIT3x5[d][r] & (4 >> c)) px(x + c, y + r);
}

// ---------------------------------------------------------------------------
//  Wettersymbole 8x8 ('#' = an)
// ---------------------------------------------------------------------------
const char* ICONS[][8] = {
  { "...#....", ".#...#..", "..###...", "#.###.#.", "..###...", ".#...#..", "...#....", "........" }, // 0 Sonne
  { "..###...", ".###....", "###.....", "###.....", "###.....", ".###....", "..###...", "........" }, // 1 Mond
  { "#.#.....", ".##.##..", "##.####.", "..######", ".#######", "########", ".######.", "........" }, // 2 heiter/wolkig
  { "........", "...##...", "..####..", ".######.", "########", "########", ".######.", "........" }, // 3 Wolke
  { "...##...", "..####..", ".######.", "########", "........", ".#..#..#", "#..#..#.", "........" }, // 4 Regen
  { "...#....", ".#.#.#..", "..###...", "###.###.", "..###...", ".#.#.#..", "...#....", "........" }, // 5 Schnee
  { "...##...", "..####..", ".######.", "########", "...##...", "..##....", "...##...", "..##...." }, // 6 Gewitter
  { "........", "#######.", "........", ".#######", "........", "#######.", "........", ".#######" }, // 7 Nebel
};
uint8_t iconFor(int code, bool day) {
  if (code <= 1) return day ? 0 : 1;
  if (code == 2) return day ? 2 : 3;
  if (code == 3) return 3;
  if (code == 45 || code == 48) return 7;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return 5;
  if (code >= 95) return 6;
  return 4;   // Niesel, Regen, Schauer
}
void drawIcon(int16_t x, uint8_t idx) {
  for (uint8_t r = 0; r < 8; r++)
    for (uint8_t c = 0; c < 8; c++)
      if (ICONS[idx][r][c] == '#') px(x + c, r);
}
const char* wmoText(int c) {
  switch (c) {
    case 0: return "klar";            case 1: return "überwiegend klar";
    case 2: return "teils bewölkt";   case 3: return "bedeckt";
    case 45: return "Nebel";          case 48: return "Reifnebel";
    case 51: case 53: case 55: return "Nieselregen";
    case 56: case 57: return "gefrierender Niesel";
    case 61: return "leichter Regen"; case 63: return "Regen";  case 65: return "starker Regen";
    case 66: case 67: return "Eisregen";
    case 71: return "leichter Schnee"; case 73: return "Schnee"; case 75: return "starker Schnee";
    case 77: return "Schneegriesel";
    case 80: case 81: case 82: return "Regenschauer";
    case 85: case 86: return "Schneeschauer";
    case 95: return "Gewitter";
    case 96: case 99: return "Gewitter mit Hagel";
  }
  return "?";
}

// ---------------------------------------------------------------------------
//  Konfiguration laden / speichern
// ---------------------------------------------------------------------------
void cfgToJson(JsonDocument& d, bool withSecrets) {
  d["ssid"] = cfg.ssid;  if (withSecrets) d["pass"] = cfg.pass;
  d["host"] = cfg.host;  d["tz"] = cfg.tz;  d["hw"] = cfg.hw;  d["modules"] = cfg.modules;
  d["lowTx"] = cfg.lowTx;
  d["bright"] = cfg.bright; d["nightEn"] = cfg.nightEn; d["nightFrom"] = cfg.nightFrom;
  d["nightTo"] = cfg.nightTo; d["nightBright"] = cfg.nightBright; d["nightOff"] = cfg.nightOff;
  d["v"] = 2; d["nightSun"] = cfg.nightSun; d["ldrEn"] = cfg.ldrEn; d["ldrDark"] = cfg.ldrDark; d["ldrLight"] = cfg.ldrLight;
  d["gentle"] = cfg.gentle; d["chime"] = cfg.chime; d["weatherTomorrow"] = cfg.weatherTomorrow;
  d["showEvents"] = cfg.showEvents; d["events"] = cfg.events;
  d["showClock"] = cfg.showClock; d["clockSec"] = cfg.clockSec; d["clockStyle"] = cfg.clockStyle;
  d["blink"] = cfg.blink; d["h24"] = cfg.h24; d["clockFont"] = cfg.clockFont;
  JsonArray al = d["alarms"].to<JsonArray>();
  for (auto& a : cfg.alarms) { JsonObject o = al.add<JsonObject>(); o["en"] = a.en; o["h"] = a.h; o["m"] = a.m; o["days"] = a.days; }
  d["sound"] = cfg.sound; d["buzType"] = cfg.buzType; d["snooze"] = cfg.snooze; d["ringMax"] = cfg.ringMax;
  d["touchEn"] = cfg.touchEn; d["touchInv"] = cfg.touchInv; d["touchBeep"] = cfg.touchBeep; d["touchToggle"] = cfg.touchToggle;
  d["authEn"] = cfg.authEn; d["webUser"] = cfg.webUser;
  if (withSecrets) d["webPass"] = cfg.webPass; else d["hasWebPass"] = cfg.webPass.length() > 0;
  d["showDate"] = cfg.showDate; d["dateSec"] = cfg.dateSec; d["dateStyle"] = cfg.dateStyle;
  d["showWeather"] = cfg.showWeather; d["weatherSec"] = cfg.weatherSec; d["weatherScroll"] = cfg.weatherScroll;
  d["lat"] = cfg.lat; d["lon"] = cfg.lon; d["city"] = cfg.city;
  d["showText"] = cfg.showText; d["text"] = cfg.text; d["speed"] = cfg.speed;
}

template <typename T> void getIf(JsonVariantConst v, T& target) { if (!v.isNull()) target = v.as<T>(); }

// Nachtzeiten: ab v2 Minuten seit Mitternacht (oder "HH:MM"), in alten Einstellungen volle Stunden
void getMinutes(JsonVariantConst v, uint16_t& target, bool oldFormat) {
  if (v.isNull()) return;
  if (v.is<const char*>()) {
    int h, m; if (sscanf(v.as<const char*>(), "%d:%d", &h, &m) == 2) target = (h * 60 + m) % 1440;
  } else target = (v.as<int>() * (oldFormat ? 60 : 1)) % 1440;
}
// Text auf eine Byte-Länge kürzen, ohne ein UTF-8-Zeichen zu zerteilen
void limitBytes(String& t, unsigned n) {
  if (t.length() <= n) return;
  while (n && ((uint8_t)t[n] & 0xC0) == 0x80) n--;
  t = t.substring(0, n);
}

void cfgFromJson(JsonVariantConst d) {
  getIf(d["ssid"], cfg.ssid);
  if (!d["pass"].isNull() && d["pass"].as<String>().length()) cfg.pass = d["pass"].as<String>();
  getIf(d["host"], cfg.host); getIf(d["tz"], cfg.tz); getIf(d["hw"], cfg.hw); getIf(d["modules"], cfg.modules);
  getIf(d["lowTx"], cfg.lowTx);
  getIf(d["bright"], cfg.bright); getIf(d["nightEn"], cfg.nightEn); getMinutes(d["nightFrom"], cfg.nightFrom, d["v"].isNull());
  getMinutes(d["nightTo"], cfg.nightTo, d["v"].isNull()); getIf(d["nightBright"], cfg.nightBright); getIf(d["nightOff"], cfg.nightOff);
  getIf(d["nightSun"], cfg.nightSun); getIf(d["ldrEn"], cfg.ldrEn);
  getIf(d["ldrDark"], cfg.ldrDark); getIf(d["ldrLight"], cfg.ldrLight);
  getIf(d["gentle"], cfg.gentle); getIf(d["chime"], cfg.chime); getIf(d["weatherTomorrow"], cfg.weatherTomorrow);
  getIf(d["showEvents"], cfg.showEvents); getIf(d["events"], cfg.events);
  getIf(d["showClock"], cfg.showClock); getIf(d["clockSec"], cfg.clockSec); getIf(d["clockStyle"], cfg.clockStyle);
  getIf(d["blink"], cfg.blink); getIf(d["h24"], cfg.h24); getIf(d["clockFont"], cfg.clockFont);
  if (d["alarms"].is<JsonArrayConst>()) {
    uint8_t i = 0;
    for (JsonVariantConst o : d["alarms"].as<JsonArrayConst>()) {
      if (i >= 3) break;
      auto& a = cfg.alarms[i++];
      getIf(o["en"], a.en); getIf(o["h"], a.h); getIf(o["m"], a.m); getIf(o["days"], a.days);
      a.h %= 24; a.m %= 60; a.days &= 0x7F;
    }
  }
  getIf(d["sound"], cfg.sound); getIf(d["buzType"], cfg.buzType); getIf(d["snooze"], cfg.snooze);
  getIf(d["ringMax"], cfg.ringMax);
  getIf(d["touchEn"], cfg.touchEn); getIf(d["touchInv"], cfg.touchInv); getIf(d["touchBeep"], cfg.touchBeep); getIf(d["touchToggle"], cfg.touchToggle);
  getIf(d["authEn"], cfg.authEn); getIf(d["webUser"], cfg.webUser); getIf(d["webPass"], cfg.webPass);
  if (cfg.webUser.isEmpty()) cfg.webUser = "admin";
  cfg.sound = min<uint8_t>(cfg.sound, 2); cfg.buzType = min<uint8_t>(cfg.buzType, 1);
  cfg.snooze = constrain(cfg.snooze, 1, 60); cfg.ringMax = constrain(cfg.ringMax, 1, 60);
  getIf(d["showDate"], cfg.showDate); getIf(d["dateSec"], cfg.dateSec); getIf(d["dateStyle"], cfg.dateStyle);
  getIf(d["showWeather"], cfg.showWeather); getIf(d["weatherSec"], cfg.weatherSec);
  getIf(d["weatherScroll"], cfg.weatherScroll);
  getIf(d["lat"], cfg.lat); getIf(d["lon"], cfg.lon); getIf(d["city"], cfg.city);
  getIf(d["showText"], cfg.showText); getIf(d["text"], cfg.text); getIf(d["speed"], cfg.speed);
  // Grenzen
  cfg.bright = min<uint8_t>(cfg.bright, 15); cfg.nightBright = min<uint8_t>(cfg.nightBright, 15);
  cfg.modules = constrain(cfg.modules, 1, 16); cfg.hw = min<uint8_t>(cfg.hw, 3);
  if (cfg.ldrLight <= cfg.ldrDark) cfg.ldrLight = cfg.ldrDark + 1;
  // Der ESP32 speichert höchstens 4000 Byte je Eintrag -> Texte begrenzen
  limitBytes(cfg.text, 800); limitBytes(cfg.events, 1200); limitBytes(cfg.city, 60);
  limitBytes(cfg.webUser, 32); limitBytes(cfg.webPass, 32); limitBytes(cfg.host, 32); limitBytes(cfg.tz, 60);
  limitBytes(cfg.ssid, 32); limitBytes(cfg.pass, 64);
  cfg.clockStyle = min<uint8_t>(cfg.clockStyle, 2);
  cfg.clockFont = min<uint8_t>(cfg.clockFont, sizeof(CLOCK_FONTS) / sizeof(CLOCK_FONTS[0]));
  cfg.dateStyle = min<uint8_t>(cfg.dateStyle, 2);
  cfg.speed = constrain(cfg.speed, 10, 150);
  cfg.clockSec = constrain(cfg.clockSec, 3, 3600); cfg.dateSec = constrain(cfg.dateSec, 1, 60);
  cfg.weatherSec = constrain(cfg.weatherSec, 1, 60);
  if (cfg.host.isEmpty()) cfg.host = "dotuhr";
}

void loadConfig() {
  prefs.begin("dotuhr", true);
  String s = prefs.getString("cfg", "");
  String tx = prefs.getString("text", "\x01"), ev = prefs.getString("events", "");
  prefs.end();
  if (s.length()) {
    JsonDocument d;
    if (!deserializeJson(d, s)) cfgFromJson(d.as<JsonVariantConst>());
  }
  if (tx != "\x01") { cfg.text = tx; cfg.events = ev; }       // ab v2 getrennt gespeichert
}
void saveConfig() {
  JsonDocument d; cfgToJson(d, true);
  d.remove("text"); d.remove("events");                       // eigene Einträge: je höchstens 4000 Byte
  String s; serializeJson(d, s);
  prefs.begin("dotuhr", false);
  prefs.putString("text", cfg.text); prefs.putString("events", cfg.events);
  if (prefs.putString("cfg", s) == 0) Serial.println("[Config] FEHLER: Speichern fehlgeschlagen");
  prefs.end();
}

// ---------------------------------------------------------------------------
//  Anzeige: Text-Szenen über Parola
// ---------------------------------------------------------------------------
void scrollOut() {                         // alten Inhalt nach oben wegschieben
  for (uint8_t i = 0; i < 8; i++) { mx->transform(MD_MAX72XX::TSU); delay(18); }
}

// Text anzeigen: passt er auf die Anzeige -> statisch (mit Ein-/Ausblendung),
// sonst als Laufschrift
void startText(const String& utf8, uint16_t holdMs, bool forceScroll = false) {
  utf8ToLatin1(utf8, txtBuf, sizeof(txtBuf));
  P->displayClear();
  if (!forceScroll && textWidth(txtBuf) <= W) {
    P->displayText(txtBuf, PA_CENTER, cfg.speed, holdMs, PA_SCROLL_DOWN, PA_SCROLL_UP);
  } else {
    P->displayText(txtBuf, PA_LEFT, cfg.speed, 0, PA_SCROLL_LEFT, PA_SCROLL_LEFT);
  }
  parolaRunning = true;
}

// ---------------------------------------------------------------------------
//  Anzeige: Uhr & Wetter (direkt gezeichnet)
// ---------------------------------------------------------------------------
void drawClock(bool invert = false) {
  struct tm t;
  bool ok = getLocalTime(&t, 0) && t.tm_year > 120;
  uint32_t ms = millis();
  mx->control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
  mx->clear();

  int h = ok ? t.tm_hour : 0, m = ok ? t.tm_min : 0, s = ok ? t.tm_sec : 0;
  if (!cfg.h24) { h %= 12; if (h == 0) h = 12; }
  bool colon = !cfg.blink || (ms % 1000) < 500 || !ok;

  if (cfg.clockStyle == 2) {                       // HH:MM:SS klein
    int16_t x = (W - 27) / 2;
    uint8_t d[6] = {(uint8_t)(h / 10), (uint8_t)(h % 10), (uint8_t)(m / 10), (uint8_t)(m % 10),
                    (uint8_t)(s / 10), (uint8_t)(s % 10)};
    for (int i = 0; i < 6; i++) {
      if (ok && !(i == 0 && !cfg.h24 && d[0] == 0)) drawSmallDigit(x, 1, d[i]);
      else if (!ok) { px(x, 3); px(x + 1, 3); px(x + 2, 3); }
      x += 4;
      if (i == 1 || i == 3) { if (colon) { px(x, 2); px(x, 4); } x += 2; }
    }
  } else {                                         // HH:MM groß
    // Schrift: 0 = Klassik (Bibliothek), sonst CLOCK_FONTS[clockFont-1]
    const ClockFont* f = cfg.clockFont ? &CLOCK_FONTS[cfg.clockFont - 1] : nullptr;
    uint8_t cw = f ? f->w : 5, fh = f ? f->h : 7;
    int16_t x = (W - (4 * cw + 5)) / 2;
    int16_t pos[4] = { x, (int16_t)(x + cw + 1), (int16_t)(x + 2 * cw + 4), (int16_t)(x + 3 * cw + 5) };
    int16_t colonX = x + 2 * cw + 2;
    uint8_t dig[4] = { (uint8_t)(h / 10), (uint8_t)(h % 10), (uint8_t)(m / 10), (uint8_t)(m % 10) };
    for (int i = 0; i < 4; i++) {
      if (i == 0 && !cfg.h24 && dig[0] == 0 && ok) continue;          // 12h: keine führende Null
      if (!ok) { for (uint8_t k = 0; k < cw; k++) px(pos[i] + k, 3); continue; }
      if (f) { for (uint8_t c = 0; c < cw; c++) setCol(pos[i] + c, f->col[dig[i]][c]); }
      else drawCharCell(pos[i], '0' + dig[i]);
    }
    if (colon) {
      if (fh >= 8) { px(colonX, 2); px(colonX, 5); }
      else { px(colonX, 1); px(colonX, 2); px(colonX, 4); px(colonX, 5); }
    }
    if (cfg.clockStyle == 1 && ok && fh <= 7) {    // Sekundenbalken in der untersten Zeile
      int16_t len = (int32_t)(s * 1000 + (ms % 1000)) * W / 60000;
      for (int16_t i = 0; i <= len && i < W; i++) px(i, 7);
    }
  }
  // Wecker-Anzeige: Punkt oben rechts (blinkt beim Schlummern)
  bool anyAlarm = false; for (auto& a : cfg.alarms) anyAlarm |= a.en;
  if (snoozeUntil ? (ms % 1000) < 500 : anyAlarm) px(W - 1, 0);
  if (invert) mx->transform(MD_MAX72XX::TINV);
  mx->control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);
}

// Datum kompakt und stehend: Wochentag groß, "14.12" in kleinen Ziffern
void drawDate() {
  static const char* WD[] = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};
  struct tm t; if (!getLocalTime(&t, 0)) return;
  mx->control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
  mx->clear();
  int dm[2] = { t.tm_mday, t.tm_mon + 1 };
  int16_t w = textWidth(WD[t.tm_wday]), num = 2;                // Breite des Zahlenteils
  for (int v : dm) num += v >= 10 ? 7 : 3;
  num += 1;                                                    // Punkt mit Abstand davor/danach
  int16_t gap = min<int16_t>(4, W - w - num);
  int16_t x = max<int16_t>(0, (W - w - gap - num) / 2);
  drawString(x, WD[t.tm_wday]);
  x += w + gap;
  for (int i = 0; i < 2; i++) {
    if (dm[i] >= 10) { drawSmallDigit(x, 2, dm[i] / 10); x += 4; }
    drawSmallDigit(x, 2, dm[i] % 10); x += 4;
    if (i == 0) { px(x, 6); x += 2; }
  }
  mx->control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);
}

void drawTimer(bool invert = false) {
  uint32_t left = timerOn ? timerStopAt - millis() : 0;
  uint32_t s = (left + 999) / 1000;
  mx->control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
  mx->clear();
  int16_t x = (W - 25) / 2, pos[4] = { x, (int16_t)(x + 6), (int16_t)(x + 14), (int16_t)(x + 20) };
  uint8_t m = min<uint32_t>(s / 60, 99), sec = s % 60;
  uint8_t dig[4] = { (uint8_t)(m / 10), (uint8_t)(m % 10), (uint8_t)(sec / 10), (uint8_t)(sec % 10) };
  for (int i = 0; i < 4; i++) {
    if (cfg.clockFont) { for (uint8_t c = 0; c < 5; c++) setCol(pos[i] + c, CLOCK_FONTS[cfg.clockFont - 1].col[dig[i]][c]); }
    else drawCharCell(pos[i], '0' + dig[i]);
  }
  px(x + 12, 2); px(x + 12, 4);
  int16_t len = timerLen ? (int16_t)((uint64_t)left * W / timerLen) : 0;     // Restbalken
  for (int16_t i = 0; i < len; i++) px(i, 7);
  if (invert) mx->transform(MD_MAX72XX::TINV);
  mx->control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);
}

void drawWeather() {
  mx->control(MD_MAX72XX::UPDATE, MD_MAX72XX::OFF);
  mx->clear();
  char t[12];
  int temp = (int)lroundf(wx.temp);
  snprintf(t, sizeof(t), "%d\xB0" "C", temp);
  if (W < 16) {                                     // Mini-Anzeige: nur Temperatur
    snprintf(t, sizeof(t), "%d\xB0", temp);
    drawString((W - textWidth(t)) / 2, t);
  } else {
    drawIcon(0, iconFor(wx.code, wx.isDay));
    int16_t avail = W - 9;
    if (textWidth(t) > avail) snprintf(t, sizeof(t), "%d\xB0", temp);
    drawString(9 + (avail - textWidth(t)) / 2, t);
  }
  mx->control(MD_MAX72XX::UPDATE, MD_MAX72XX::ON);
}

// ---------------------------------------------------------------------------
//  Wetter abrufen (Open-Meteo)
// ---------------------------------------------------------------------------
// Läuft als eigener Task, damit Uhr, Touch und Wecker während des Abrufs weiterlaufen.
// Der Task schreibt nur in wxNew; die Hauptschleife übernimmt das Ergebnis (wxState).
Weather wxNew;
enum : uint8_t { WX_IDLE, WX_BUSY, WX_OK, WX_FAIL };
volatile uint8_t wxState = WX_IDLE;
float wxLat, wxLon;

int minuteOfDay(time_t e) { struct tm t; localtime_r(&e, &t); return t.tm_hour * 60 + t.tm_min; }

bool fetchWeather(Weather& w) {
  WiFiClientSecure client;
  client.setInsecure();                 // kein Zertifikats-Pinning (öffentliche Wetterdaten)
  HTTPClient http;
  http.setConnectTimeout(8000);
  http.setTimeout(8000);
  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + String(wxLat, 4) +
               "&longitude=" + String(wxLon, 4) +
               "&current=temperature_2m,apparent_temperature,relative_humidity_2m,weather_code,"
               "wind_speed_10m,is_day&daily=temperature_2m_max,temperature_2m_min,weather_code,"
               "precipitation_probability_max,sunrise,sunset"
               "&timezone=auto&timeformat=unixtime&forecast_days=2";
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  bool ok = false;
  if (code == 200) {
    JsonDocument d;
    if (!deserializeJson(d, http.getString())) {
      JsonObject c = d["current"], y = d["daily"];
      if (!c["temperature_2m"].isNull()) {            // unvollständige Antwort nicht als "0 Grad" anzeigen
        w.temp  = c["temperature_2m"];
        w.feels = c["apparent_temperature"] | w.temp;
        w.hum   = c["relative_humidity_2m"] | 0;
        w.code  = c["weather_code"] | 0;
        w.wind  = c["wind_speed_10m"] | 0.0f;
        w.isDay = (c["is_day"] | 1) == 1;
        w.tmax  = y["temperature_2m_max"][0] | w.temp;  w.tmin = y["temperature_2m_min"][0] | w.temp;
        w.rain  = y["precipitation_probability_max"][0] | -1;
        w.tmax2 = y["temperature_2m_max"][1] | 0.0f;    w.tmin2 = y["temperature_2m_min"][1] | 0.0f;
        w.code2 = y["weather_code"][1] | -1;            w.rain2 = y["precipitation_probability_max"][1] | -1;
        time_t up = y["sunrise"][0] | (long long)0, down = y["sunset"][0] | (long long)0;
        w.sunrise = up > 0 ? minuteOfDay(up) : -1;      w.sunset = down > 0 ? minuteOfDay(down) : -1;
        w.valid = true; w.fetchedAt = millis();
        ok = true;
      }
    }
  }
  http.end();
  Serial.printf("[Wetter] HTTP %d, ok=%d\n", code, ok);
  return ok;
}
void weatherTask(void*) {
  uint8_t r;
  { wxNew = Weather(); r = fetchWeather(wxNew) ? WX_OK : WX_FAIL; }
  wxState = r;
  vTaskDelete(nullptr);
}
void handleWeather() {
  if (wxState == WX_OK || wxState == WX_FAIL) {
    bool ok = wxState == WX_OK;
    // Ort während des Abrufs geändert? Dann Ergebnis verwerfen und neu holen.
    if (ok && (wxLat != cfg.lat || wxLon != cfg.lon)) weatherRequested = true;
    else if (ok) wx = wxNew;
    nextWeatherFetch = millis() + (ok ? 15UL * 60 * 1000 : 60UL * 1000);
    wxState = WX_IDLE;
  }
  bool needed = cfg.showWeather || cfg.nightSun;
  if (wxState != WX_IDLE || !needed || restartPending || WiFi.status() != WL_CONNECTED) return;
  if (!weatherRequested && (int32_t)(millis() - nextWeatherFetch) < 0) return;
  weatherRequested = false;
  wxLat = cfg.lat; wxLon = cfg.lon; wxState = WX_BUSY;
  if (xTaskCreate(weatherTask, "wetter", 10240, nullptr, 1, nullptr) != pdPASS) wxState = WX_FAIL;
}

String weatherLine() {
  auto r = [](float v) { return String((int)lroundf(v)); };
  String l = cfg.city + ": " + r(wx.temp) + "°C, " + wmoText(wx.code) + "  -  gefühlt " + r(wx.feels) +
             "°  -  max " + r(wx.tmax) + "° / min " + r(wx.tmin) + "°";
  if (wx.rain >= 0) l += "  -  Niederschlag " + String(wx.rain) + "%";
  l += "  -  Luftfeuchte " + String(wx.hum) + "%  -  Wind " + r(wx.wind) + " km/h";
  if (cfg.weatherTomorrow && wx.code2 >= 0) {
    l += "  -  Morgen: " + String(wmoText(wx.code2)) + ", " + r(wx.tmin2) + "° bis " + r(wx.tmax2) + "°";
    if (wx.rain2 >= 0) l += ", Niederschlag " + String(wx.rain2) + "%";
  }
  return l;
}

// Heutige Termine/Geburtstage aus cfg.events:  "24.12. Text"  oder  "03.05.1990 Anna" -> "Anna (36)"
String eventsToday() {
  struct tm t; if (cfg.events.isEmpty() || !getLocalTime(&t, 0) || t.tm_year <= 120) return "";
  String out; int pos = 0, len = cfg.events.length();
  while (pos < len) {
    int e = cfg.events.indexOf('\n', pos); if (e < 0) e = len;
    String l = cfg.events.substring(pos, e); l.trim(); pos = e + 1;
    int d = 0, m = 0, y = 0, n = 0;
    if (sscanf(l.c_str(), "%2d.%2d%n", &d, &m, &n) < 2 || n == 0) continue;
    if (l[n] == '.') n++;
    int k = 0; if (sscanf(l.c_str() + n, "%4d%n", &y, &k) == 1 && k == 4) n += k; else y = 0;
    if (d != t.tm_mday || m != t.tm_mon + 1) continue;
    String txt = l.substring(n); txt.trim(); if (txt.isEmpty()) continue;
    if (y > 1900 && y < t.tm_year + 1900) txt += " (" + String(t.tm_year + 1900 - y) + ")";
    if (out.length()) out += "  -  ";
    out += txt;
  }
  return out;
}

String dateLine() {
  static const char* WD[]  = {"So", "Mo", "Di", "Mi", "Do", "Fr", "Sa"};
  static const char* WDL[] = {"Sonntag", "Montag", "Dienstag", "Mittwoch", "Donnerstag", "Freitag", "Samstag"};
  static const char* MON[] = {"Januar", "Februar", "März", "April", "Mai", "Juni", "Juli",
                              "August", "September", "Oktober", "November", "Dezember"};
  struct tm t; if (!getLocalTime(&t, 0)) return "";
  char b[64];
  if (cfg.dateStyle == 0)      snprintf(b, sizeof(b), "%02d.%02d.", t.tm_mday, t.tm_mon + 1);
  else if (cfg.dateStyle == 1) snprintf(b, sizeof(b), "%s %d.%d.", WD[t.tm_wday], t.tm_mday, t.tm_mon + 1);
  else snprintf(b, sizeof(b), "%s, %d. %s %d", WDL[t.tm_wday], t.tm_mday, MON[t.tm_mon], t.tm_year + 1900);
  return String(b);
}

// ---------------------------------------------------------------------------
//  Szenen-Ablauf
// ---------------------------------------------------------------------------
bool sceneEnabled(int8_t s) {
  switch (s) {
    case S_CLOCK:   return cfg.showClock;
    case S_DATE:    return cfg.showDate && timeValid;
    case S_WEATHER: return cfg.showWeather && weatherFresh();
    case S_WTEXT:   return cfg.showWeather && cfg.weatherScroll && weatherFresh();
    case S_EVENT:   return cfg.showEvents && eventsToday().length() > 0;
    case S_TEXT:    return cfg.showText && cfg.text.length() > 0;
  }
  return false;
}

bool dateStanding() { return cfg.dateStyle == 1 && W >= 32; }
bool drawnScene(int8_t s) { return s == S_CLOCK || s == S_WEATHER || s == S_TIMER || (s == S_DATE && dateStanding()); }

void startScene(int8_t s) {
  active = s; sceneStart = millis(); parolaRunning = false;
  switch (s) {
    case S_CLOCK:   drawClock(); break;
    case S_WEATHER: drawWeather(); break;
    case S_TIMER:   drawTimer(); break;
    case S_DATE:    if (dateStanding()) drawDate(); else startText(dateLine(), cfg.dateSec * 1000); break;
    case S_EVENT:   startText(eventsToday(), 4000); break;
    case S_WTEXT:   startText(weatherLine(), 0, true); break;
    case S_TEXT:    startText(cfg.text, 3000); break;
    case S_INFO:    startText(infoMsg, 0, true); break;
    case S_MSG:     startText(pendingMsg, 3000); break;
  }
}

void nextScene() {
  if (drawnScene(active) && !parolaRunning) scrollOut();

  if (pendingRepeat > 0) { pendingRepeat--; startScene(S_MSG); return; }
  if (timerOn) { startScene(S_TIMER); return; }
  if (infoMsg.length() && active != S_INFO) { startScene(S_INFO); return; }

  for (int i = 0; i < S_COUNT; i++) {
    scene = (scene + 1) % S_COUNT;
    if (sceneEnabled(scene)) { startScene(scene); return; }
  }
  scene = S_CLOCK; startScene(S_CLOCK);    // nichts aktiv -> Uhr
}

#define RING_TEST  -1
#define RING_TIMER -2
bool wifiConnecting = false;

void updateDisplay() {
  static uint32_t lastDraw = 0;
  uint32_t now = millis();
  if (alarmRinging) {                       // Wecker: Uhr blinkt invertiert
    if (now - lastDraw >= 50) { lastDraw = now; bool inv = (now / 500) % 2; if (ringIdx == RING_TIMER) drawTimer(inv); else drawClock(inv); }
    return;
  }
  if (displayOff) return;
  if (wifiConnecting && !timeValid) {       // Start ohne gültige Zeit: kleine Warte-Animation
    if (now - lastDraw >= 300) {
      lastDraw = now; mx->clear(); drawString(0, "WLAN");
      for (uint8_t k = 0; k < 3; k++) if (k <= (now / 300) % 4) px(W - 6 + k * 2, 6);
    }
    return;
  }

  if (parolaRunning) {
    if (P->displayAnimate()) { parolaRunning = false; nextScene(); }
    return;
  }
  // direkt gezeichnete Szenen
  if (active == S_TIMER) {
    if (!timerOn) { nextScene(); return; }
    if (now - lastDraw >= 50) { lastDraw = now; drawTimer(); }
    return;
  }
  uint32_t dur = (active == S_WEATHER ? cfg.weatherSec : active == S_DATE ? cfg.dateSec : cfg.clockSec) * 1000UL;
  if (active == S_CLOCK && now - sceneStart >= dur && !pendingRepeat && !timerOn && infoMsg.isEmpty()) {
    bool other = false;                                       // nur die Uhr aktiv -> einfach weiterlaufen
    for (int8_t i = S_CLOCK + 1; i < S_COUNT; i++) if (sceneEnabled(i)) { other = true; break; }
    if (!other) sceneStart = now;
  }
  if (now - sceneStart >= dur || active < 0) { nextScene(); return; }
  if (active == S_CLOCK && now - lastDraw >= 50) { lastDraw = now; drawClock(); }
}

// Nachricht sofort anzeigen (unterbricht die aktuelle Szene)
void showMessage(const String& msg, int repeat) {
  pendingMsg = msg; pendingRepeat = constrain(repeat, 1, 20);
  if (displayOff || alarmRinging) return;                    // wird danach angezeigt
  P->displayReset(); parolaRunning = false;
  pendingRepeat--; startScene(S_MSG);
}

// ---------------------------------------------------------------------------
//  Helligkeit / Nachtmodus
// ---------------------------------------------------------------------------
bool isNight() {
  struct tm t;
  if (!cfg.nightEn || !getLocalTime(&t, 0) || t.tm_year <= 120) return false;
  int from = cfg.nightFrom, to = cfg.nightTo, m = t.tm_hour * 60 + t.tm_min;
  if (cfg.nightSun && wx.sunrise >= 0 && wx.sunset >= 0) { from = wx.sunset; to = wx.sunrise; }
  return from > to ? (m >= from || m < to) : (m >= from && m < to);
}

void readLdr() {              // jede Sekunde ein Messwert, geglättet
  if (!cfg.ldrEn) { ldrValue = -1; return; }
  float v = analogRead(PIN_LDR);
  ldrValue = ldrValue < 0 ? v : ldrValue + (v - ldrValue) * 0.25f;
}
uint8_t ldrLevel(uint8_t maxLevel) {
  static float last = 0;
  float f = (ldrValue - cfg.ldrDark) / (float)(cfg.ldrLight - cfg.ldrDark);
  f = constrain(f, 0.0f, 1.0f) * maxLevel;
  if (fabsf(f - last) > 0.7f || f <= 0.0f || f >= maxLevel) last = f;     // Hysterese gegen Flackern
  return (uint8_t)lroundf(constrain(last, 0.0f, (float)maxLevel));
}

void applyBrightness(bool force = false) {
  static int lastLevel = -1;
  nightActive = isNight();
  if (wakeOn && (int32_t)(millis() - wakeUntil) >= 0) wakeOn = false;
  bool off = !alarmRinging && !timerOn && !wakeOn && (manualOff || (nightActive && cfg.nightOff && !apActive));
  uint8_t level = cfg.bright;
  if (!alarmRinging) {
    if (nightActive) level = cfg.nightBright;
    else if (cfg.ldrEn && ldrValue >= 0) level = ldrLevel(cfg.bright);
  }
  if (force || level != lastLevel) { P->setIntensity(level); lastLevel = level; }
  if (off != displayOff) {
    displayOff = off;
    P->displayShutdown(off);
    if (!off) { P->displayReset(); parolaRunning = false; active = -1; }
  }
}

// ---------------------------------------------------------------------------
//  Uhrenbaustein DS3231 (optional) – speichert die Zeit in UTC
// ---------------------------------------------------------------------------
int64_t daysFromCivil(int y, int m, int d) {      // Tage seit 1.1.1970
  y -= m <= 2; int era = y / 400; unsigned yoe = y - era * 400;
  unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  return (int64_t)era * 146097 + (yoe * 365 + yoe / 4 - yoe / 100 + doy) - 719468;
}
uint8_t bcd(uint8_t v) { return v / 10 * 16 + v % 10; }
uint8_t unbcd(uint8_t v) { return (v >> 4) * 10 + (v & 15); }

bool rtcReadRegs(uint8_t reg, uint8_t* buf, uint8_t n) {
  Wire.beginTransmission(0x68); Wire.write(reg);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((uint8_t)0x68, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}
time_t rtcRead() {             // 0 = nicht lesbar oder Zeit ungültig (Batterie war leer)
  uint8_t st, r[7];
  if (!rtcReadRegs(0x0F, &st, 1) || (st & 0x80) || !rtcReadRegs(0, r, 7)) return 0;
  int mo = unbcd(r[5] & 0x1F), d = unbcd(r[4] & 0x3F), y = 2000 + unbcd(r[6]);
  if (mo < 1 || mo > 12 || d < 1 || y < 2024) return 0;
  return (time_t)(daysFromCivil(y, mo, d) * 86400LL + unbcd(r[2] & 0x3F) * 3600L + unbcd(r[1] & 0x7F) * 60 + unbcd(r[0] & 0x7F));
}
bool rtcStore(time_t e) {
  struct tm t; gmtime_r(&e, &t);
  Wire.beginTransmission(0x68); Wire.write((uint8_t)0);
  const uint8_t r[7] = { bcd(t.tm_sec), bcd(t.tm_min), bcd(t.tm_hour), (uint8_t)(t.tm_wday + 1),
                         bcd(t.tm_mday), bcd(t.tm_mon + 1), bcd((t.tm_year + 1900) % 100) };
  for (uint8_t b : r) Wire.write(b);
  if (Wire.endTransmission() != 0) return false;
  uint8_t st; if (!rtcReadRegs(0x0F, &st, 1)) return false;
  Wire.beginTransmission(0x68); Wire.write((uint8_t)0x0F); Wire.write((uint8_t)(st & 0x7F));  // "Zeit gültig"
  return Wire.endTransmission() == 0;
}
void rtcBegin() {
  Wire.begin(PIN_SDA, PIN_SCL); Wire.setTimeOut(20);
  Wire.beginTransmission(0x68); rtcFound = Wire.endTransmission() == 0;
  if (!rtcFound) { Wire.end(); return; }
  time_t e = rtcRead();
  if (e) { struct timeval tv = { e, 0 }; settimeofday(&tv, nullptr); timeSource = 3; timeValid = true; }
  Serial.printf("[RTC] DS3231 gefunden, Zeit %s\n", e ? "gültig" : "noch nicht gestellt");
}
void handleRtc() {             // 1x pro Sekunde
  if (!rtcFound) return;
  if (rtcWrite) { rtcWrite = false; Serial.printf("[RTC] gestellt: %d\n", rtcStore(time(nullptr))); }
  static uint8_t n = 0;
  if (n++ % 30 == 0) { uint8_t r[2]; if (rtcReadRegs(0x11, r, 2)) rtcTemp = (int8_t)r[0] + (r[1] >> 6) * 0.25f; }
}

// ---------------------------------------------------------------------------
//  Buzzer, Wecker, Touch
// ---------------------------------------------------------------------------
struct Note { uint16_t f, ms; };
const Note SND_BEEP[] = { {2700,100},{0,100},{2700,100},{0,100},{2700,100},{0,100},{2700,100},{0,700} };
const Note SND_MELODY[] = { {1047,160},{1319,160},{1568,160},{2093,320},{0,160},{1568,160},{2093,450},{0,800} };
const Note SND_RING[] = { {2000,40},{2600,40},{2000,40},{2600,40},{2000,40},{2600,40},{2000,40},{2600,40},
                          {2000,40},{2600,40},{2000,40},{2600,40},{0,700} };
const Note* const SOUNDS[] = { SND_BEEP, SND_MELODY, SND_RING };
const uint8_t SOUND_LEN[] = { sizeof(SND_BEEP) / sizeof(Note), sizeof(SND_MELODY) / sizeof(Note),
                              sizeof(SND_RING) / sizeof(Note) };
uint8_t  soundPos = 0;
uint32_t soundNext = 0;

void buzz(uint16_t f) {
  if (cfg.buzType == 1) digitalWrite(PIN_BUZZER, f ? HIGH : LOW);   // aktiver Buzzer
  else if (f) tone(PIN_BUZZER, f);                                  // passiver Buzzer / Piezo
  else { noTone(PIN_BUZZER); digitalWrite(PIN_BUZZER, LOW); }
}
// Einmalige Tonfolge im Hintergrund (Klick, Stundensignal, Nachrichtenton)
const Note SND_CLICK[]  = { {3200,25} };
const Note SND_CLICK2[] = { {3200,25},{0,80},{3200,25} };
const Note SND_CHIME[]  = { {1568,180},{0,40},{1175,300} };
const Note SND_MSG[]    = { {1319,90},{0,30},{1760,140} };
const Note* oncePtr = nullptr; uint8_t onceLen = 0;
void playOnce(const Note* n, uint8_t len) { if (alarmRinging) return; oncePtr = n; onceLen = len; soundPos = 0; soundNext = millis(); }
#define PLAY(x) playOnce(x, sizeof(x) / sizeof(Note))
void click() { if (cfg.touchBeep) PLAY(SND_CLICK); }

void handleSound() {
  if ((int32_t)(millis() - soundNext) < 0) return;
  if (alarmRinging) {
    const Note& n = SOUNDS[cfg.sound][soundPos];
    buzz(n.f);
    soundNext = millis() + n.ms;
    soundPos = (soundPos + 1) % SOUND_LEN[cfg.sound];
    uint32_t t = millis() - ringStart;                 // sanft: Pause schrumpft in der 1. Minute von 5 s auf 0
    if (soundPos == 0 && cfg.gentle && ringIdx != RING_TIMER && t < 60000) soundNext += 5000 - t / 12;
  } else if (oncePtr) {
    if (soundPos >= onceLen) { oncePtr = nullptr; buzz(0); return; }
    buzz(oncePtr[soundPos].f);
    soundNext = millis() + oncePtr[soundPos].ms;
    soundPos++;
  }
}

void startAlarm(int8_t idx) {
  alarmRinging = true; ringIdx = idx; ringStart = millis(); if (idx != RING_TIMER) snoozeUntil = 0;
  soundPos = 0; soundNext = millis(); oncePtr = nullptr;
  P->displayReset(); parolaRunning = false; active = idx == RING_TIMER ? S_TIMER : S_CLOCK; sceneStart = millis();
  applyBrightness(true);
  Serial.printf("[Wecker] klingelt (%d)\n", idx + 1);
}

void stopAlarm(bool snooze) {
  bool timer = alarmRinging && ringIdx == RING_TIMER;
  bool was = alarmRinging || snoozeUntil;
  alarmRinging = false; buzz(0);
  if (timer) { applyBrightness(true); active = -1; return; }       // Timer: kein Schlummern
  snoozeUntil = snooze ? millis() + cfg.snooze * 60000UL : 0;
  if (snooze && snoozeUntil == 0) snoozeUntil = 1;
  if (was) wakeDisplay(6000);                                       // Bestätigung auch nachts zeigen
  applyBrightness(true);
  active = -1;
  if (was) showMessage(snooze ? "Schlummern " + String(cfg.snooze) + " min" : "Wecker aus", 1);
}

void startTimer(uint32_t sec) {                                     // 0 = abbrechen
  timerOn = sec > 0; timerLen = sec * 1000UL; timerStopAt = millis() + timerLen;
  if (alarmRinging) return;
  P->displayReset(); parolaRunning = false;
  applyBrightness(true);
  if (timerOn) startScene(S_TIMER); else active = -1;
}

bool alarmMatches(const Config::Alarm& a, int minute, int wday) {
  return a.en && a.h * 60 + a.m == minute && (!a.days || (a.days & (1 << wday)));
}
// Minuten bis zum nächsten Wecker (-1 = keiner)
int nextAlarmIn() {
  struct tm t; if (!getLocalTime(&t, 0) || t.tm_year <= 120) return -1;
  int now = t.tm_hour * 60 + t.tm_min, best = -1;
  for (auto& a : cfg.alarms) {
    for (int day = 0; a.en && day <= 7; day++) {
      int in = day * 1440 + a.h * 60 + a.m - now;
      if (in <= 0 || (a.days && !(a.days & (1 << ((t.tm_wday + day) % 7))))) continue;
      if (best < 0 || in < best) best = in;
      break;
    }
  }
  return best;
}

void handleAlarms() {
  if (alarmRinging) {
    if (millis() - ringStart > cfg.ringMax * 60000UL) stopAlarm(false);
    return;
  }
  if (timerOn && (int32_t)(millis() - timerStopAt) >= 0) { timerOn = false; startAlarm(RING_TIMER); return; }
  if (snoozeUntil && (int32_t)(millis() - snoozeUntil) >= 0) { startAlarm(ringIdx); return; }
  struct tm t;
  if (!getLocalTime(&t, 0) || t.tm_year <= 120) return;
  int cur = t.tm_hour * 60 + t.tm_min;
  if (cur == lastAlarmMin) return;
  // War die Schleife kurz blockiert, werden bis zu 5 verpasste Minuten nachgeholt
  int missed = lastAlarmMin < 0 ? 0 : (cur - lastAlarmMin + 1440) % 1440 - 1;
  if (missed > 5) missed = 0;
  lastAlarmMin = cur;
  static time_t fired[3] = {0, 0, 0};
  time_t now = time(nullptr);
  for (int back = missed; back >= 0; back--) {
    int m = (cur - back + 1440) % 1440, wd = m > cur ? (t.tm_wday + 6) % 7 : t.tm_wday;
    for (int8_t i = 0; i < 3; i++) {
      auto& a = cfg.alarms[i];
      if (!alarmMatches(a, m, wd)) continue;
      if (fired[i] && llabs((long long)now - fired[i]) < 90) continue;   // Zeitkorrektur: nicht doppelt klingeln
      fired[i] = now;
      if (!a.days) { a.en = false; saveConfig(); }     // einmaliger Wecker
      startAlarm(i);
      return;
    }
  }
  if (cfg.chime && t.tm_min == 0 && !isNight() && !manualOff) PLAY(SND_CHIME);
}

// Touch: kurz tippen / lange halten (1,5 s)
void onTap() {
  if (alarmRinging) { stopAlarm(true); return; }          // Schlummern
  click();
  if (displayOff) {                                        // Anzeige kurz aufwecken
    if (!nightActive) manualOff = false;
    wakeDisplay(15000); applyBrightness(true); return;
  }
  if (timerOn) return;                                     // Timer läuft: Anzeige bleibt
  P->displayReset(); parolaRunning = false;                // nächste Anzeige
  nextScene();
}
void onLongPress() {
  if (alarmRinging || snoozeUntil) { stopAlarm(false); return; }   // Wecker ganz aus
  if (cfg.touchBeep) PLAY(SND_CLICK2);
  if (timerOn) { startTimer(0); return; }                   // Timer abbrechen
  manualOff = !displayOff;                                  // Anzeige an/aus
  wakeOn = false;
  if (!manualOff && nightActive && cfg.nightOff) wakeDisplay(3600000UL);   // nachts: 1 Stunde an
  applyBrightness(true);
}
void handleTouch() {
  if (!cfg.touchEn) return;
  static bool state = false, longDone = false, init = false, pendingTap = false;
  static uint32_t pressStart = 0, lastChange = 0, tapTime = 0;
  bool raw = digitalRead(PIN_TOUCH) ^ cfg.touchInv;
  uint32_t now = millis();
  if (!init) { state = raw; init = true; }

  if (cfg.touchToggle) {
    // Selbsthalte-Modus: jede Pegeländerung = eine Berührung.
    // Einmal tippen = kurz, zweimal schnell tippen = "lang" (Anzeige an/aus bzw. Wecker aus)
    if (raw != state && now - lastChange > 40) {
      lastChange = now; state = raw;
      if (pendingTap && now - tapTime < 600) { pendingTap = false; onLongPress(); }
      else { pendingTap = true; tapTime = now; }
    }
    if (pendingTap && now - tapTime >= 600) { pendingTap = false; onTap(); }
    return;
  }

  // Punkt-Modus (Standard): Ausgang HIGH solange berührt
  if (raw != state && now - lastChange > 30) {
    lastChange = now; state = raw;
    if (state) { pressStart = now; longDone = false; }
    else if (!longDone && now - pressStart < 1000) onTap();
    // 10 bis 20 s halten und loslassen: Web-Passwort zurücksetzen (Benutzer admin, Passwort leer).
    // Erst beim Loslassen, damit ein klemmender Sensor das Passwort nicht löscht.
    else if (now - pressStart >= 10000 && now - pressStart < 20000) {
      cfg.webUser = "admin"; cfg.webPass = ""; saveConfig();
      manualOff = false; wakeDisplay(30000); applyBrightness(true);
      PLAY(SND_MSG);
      showMessage("Zugang zurückgesetzt: admin / ohne Passwort", 2);
      Serial.println("[Zugang] Passwort per Touch zurückgesetzt");
    }
  }
  if (state && !longDone && now - pressStart >= 1500) { longDone = true; onLongPress(); }
}

// ---------------------------------------------------------------------------
//  WLAN
// ---------------------------------------------------------------------------
void setTx() { if (cfg.lowTx) WiFi.setTxPower(WIFI_POWER_8_5dBm); }

void startAP() {
  if (apActive) return;
  WiFi.mode(cfg.ssid.length() ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAP(AP_NAME);                         // offenes WLAN, kein Passwort
  setTx();
  delay(100);
  dns.start(53, "*", WiFi.softAPIP());
  apActive = true; apStopAt = 0;
  infoMsg = "WLAN \"" AP_NAME "\" verbinden  ->  http://" + WiFi.softAPIP().toString();
  Serial.println("[WLAN] Access-Point aktiv: " AP_NAME " (offen)");
}
void stopAP() {
  dns.stop(); WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); setTx();
  apActive = false; infoMsg = "";
  Serial.println("[WLAN] Access-Point beendet");
}

void onNtpSync(struct timeval*) { timeSource = 1; rtcWrite = true; }

void onConnected() {
  Serial.println("[WLAN] verbunden, IP " + WiFi.localIP().toString());
  sntp_set_time_sync_notification_cb(onNtpSync);
  configTzTime(cfg.tz.c_str(), "pool.ntp.org", "time.cloudflare.com", "ptbtime1.ptb.de");
  if (!mdnsUp && MDNS.begin(cfg.host.c_str())) { MDNS.addService("http", "tcp", 80); mdnsUp = true; }
  weatherRequested = true;
  static bool shown = false;                        // Adresse nur beim ersten Mal zeigen
  if (apActive) { apStopAt = millis() + 120000UL; shown = false; }   // AP nach 2 min abschalten
  if (shown) return;
  shown = true;
  showMessage("IP " + WiFi.localIP().toString() + "  -  http://" + cfg.host + ".local", 1);
}

uint32_t wifiStart = 0, wifiTry = 0;
void beginSta() {
  WiFi.begin(cfg.ssid.c_str(), cfg.pass.c_str());
  setTx();
  wifiTry = millis();
}
void connectWiFi() {                     // kehrt sofort zurück, die Uhr läuft schon beim Verbinden
  if (cfg.ssid.isEmpty()) { startAP(); return; }
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(cfg.host.c_str());
  WiFi.setAutoReconnect(false);          // Wiederverbinden übernimmt handleWiFi()
  beginSta();
  wifiConnecting = true; wifiStart = millis();
}

void handleWiFi() {
  static bool wasConnected = false, ever = false;
  bool c = WiFi.status() == WL_CONNECTED;
  if (c && !wasConnected) { ever = true; wifiConnecting = false; onConnected(); }
  if (!c && wasConnected) { Serial.println("[WLAN] Verbindung verloren"); wifiTry = millis() - 15000; }
  wasConnected = c;
  if (!c && cfg.ssid.length()) {
    if (!ever && !apActive && millis() - wifiStart > 25000) { wifiConnecting = false; startAP(); }
    // Neuer Versuch alle 20 s; im Setup-WLAN seltener und nie, solange dort jemand verbunden ist
    bool guest = apActive && WiFi.softAPgetStationNum() > 0;
    if (!guest && WiFi.scanComplete() != WIFI_SCAN_RUNNING && millis() - wifiTry > (apActive ? 60000UL : 20000UL)) {
      WiFi.disconnect(); beginSta();
    }
  }
  if (apActive) {
    dns.processNextRequest();
    if (apStopAt && (int32_t)(millis() - apStopAt) >= 0 && c && WiFi.softAPgetStationNum() == 0) stopAP();
  }
}

// ---------------------------------------------------------------------------
//  Webserver / API
// ---------------------------------------------------------------------------
void sendJson(JsonDocument& d, int code = 200) {
  String s; serializeJson(d, s);
  server.send(code, "application/json", s);
}

void apiStatus() {
  JsonDocument d;
  struct tm t; char b[32] = "--";
  if (getLocalTime(&t, 0) && t.tm_year > 120) strftime(b, sizeof(b), "%d.%m.%Y %H:%M:%S", &t);
  d["time"] = b; d["timeValid"] = timeValid; d["timeSource"] = timeSource;
  d["version"] = FW_VERSION;
  d["ip"] = WiFi.localIP().toString();
  d["ssid"] = WiFi.SSID(); d["rssi"] = WiFi.RSSI();
  d["connected"] = WiFi.status() == WL_CONNECTED;
  d["ap"] = apActive; d["uptime"] = millis() / 1000; d["heap"] = ESP.getFreeHeap();
  d["night"] = nightActive; d["off"] = displayOff;
  d["ringing"] = alarmRinging; d["nextAlarm"] = nextAlarmIn();
  d["timer"] = timerOn ? (timerStopAt - millis() + 999) / 1000 : 0;
  d["rtc"] = rtcFound; if (rtcFound && !isnan(rtcTemp)) d["rtcTemp"] = rtcTemp;
  if (cfg.ldrEn) d["ldr"] = (int)ldrValue;
  d["event"] = eventsToday(); d["snoozing"] = snoozeUntil != 0;
  d["touch"] = cfg.touchEn ? (bool)(digitalRead(PIN_TOUCH) ^ cfg.touchInv) : false;
  d["scene"] = active >= 0 ? sceneNames[active] : "";
  if (weatherFresh()) {
    JsonObject w = d["weather"].to<JsonObject>();
    w["temp"] = wx.temp; w["feels"] = wx.feels; w["hum"] = wx.hum; w["wind"] = wx.wind;
    w["tmax"] = wx.tmax; w["tmin"] = wx.tmin; w["code"] = wx.code; w["text"] = wmoText(wx.code);
    if (wx.rain >= 0) w["rain"] = wx.rain;
    if (wx.code2 >= 0) { w["tmax2"] = wx.tmax2; w["tmin2"] = wx.tmin2; w["text2"] = wmoText(wx.code2); }
    if (wx.sunrise >= 0 && wx.sunset >= 0) { w["sunrise"] = wx.sunrise; w["sunset"] = wx.sunset; }
    w["age"] = (millis() - wx.fetchedAt) / 1000;
  }
  sendJson(d);
}

void apiFrame() {          // aktuelle Anzeige als Hex-String (Spalte links -> rechts)
  String s; s.reserve(W * 2);
  static const char hx[] = "0123456789abcdef";
  for (int16_t x = 0; x < W; x++) {
    uint8_t v = displayOff ? 0 : mx->getColumn(W - 1 - x);
    s += hx[v >> 4]; s += hx[v & 15];
  }
  server.send(200, "text/plain", s);
}

void apiGetConfig() { JsonDocument d; cfgToJson(d, false); d["hasPass"] = cfg.pass.length() > 0; sendJson(d); }

void apiSetConfig() {
  JsonDocument d;
  if (deserializeJson(d, server.arg("plain"))) { server.send(400, "text/plain", "JSON-Fehler"); return; }
  String oSsid = cfg.ssid, oPass = cfg.pass, oHost = cfg.host;
  uint8_t oHw = cfg.hw, oMod = cfg.modules; bool oTx = cfg.lowTx;
  float oLat = cfg.lat, oLon = cfg.lon; String oTz = cfg.tz;
  cfgFromJson(d.as<JsonVariantConst>());
  saveConfig();
  bool restart = oSsid != cfg.ssid || oPass != cfg.pass || oHost != cfg.host || oHw != cfg.hw ||
                 oMod != cfg.modules || oTx != cfg.lowTx;
  if (oTz != cfg.tz) { setenv("TZ", cfg.tz.c_str(), 1); tzset(); }
  if (oLat != cfg.lat || oLon != cfg.lon) { wx.valid = false; weatherRequested = true; }
  if (cfg.nightSun && !wx.valid) weatherRequested = true;
  if (!alarmRinging) buzz(0);
  applyBrightness(true);
  P->setSpeed(cfg.speed);
  JsonDocument r; r["ok"] = true; r["restart"] = restart;
  sendJson(r);
  if (restart) { restartPending = true; restartAt = millis() + 1500; }
  else { P->displayReset(); parolaRunning = false; active = -1; }   // Ablauf neu starten
}

// Helligkeit live: /api/brightness?v=0..15[&night=1][&save=1]
void apiBrightness() {
  uint8_t v = constrain(server.arg("v").toInt(), 0, 15);
  bool night = server.arg("night") == "1";
  if (server.hasArg("save")) {
    if (night) cfg.nightBright = v; else cfg.bright = v;
    saveConfig();
    applyBrightness(true);                       // passende Stufe (Tag/Nacht) wieder herstellen
  } else {
    if (displayOff) { displayOff = false; P->displayShutdown(false); active = -1; }
    P->setIntensity(v);                          // Vorschau während des Schiebens
  }
  server.send(200, "application/json", "{\"ok\":true}");
}

void apiAlarm() {   // /api/alarm?action=test|stop|snooze
  String a = server.arg("action");
  if (a == "test") startAlarm(-1);
  else if (a == "snooze") stopAlarm(true);
  else stopAlarm(false);
  server.send(200, "application/json", "{\"ok\":true}");
}

// Uhrzeit von Hand stellen (z.B. ohne Internet):
//   /api/time?epoch=1763036400          (Sekunden seit 1970, UTC – z.B. vom Browser)
//   /api/time?local=2026-11-13T13:20:00  (Ortszeit gemäß eingestellter Zeitzone)
void apiTime() {
  time_t e = 0;
  if (server.hasArg("epoch")) e = (time_t)strtoll(server.arg("epoch").c_str(), nullptr, 10);
  else if (server.hasArg("local")) {
    int Y, M, D, h, m, sec = 0;
    if (sscanf(server.arg("local").c_str(), "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) >= 5) {
      struct tm t = {};
      t.tm_year = Y - 1900; t.tm_mon = M - 1; t.tm_mday = D;
      t.tm_hour = h; t.tm_min = m; t.tm_sec = sec; t.tm_isdst = -1;
      setenv("TZ", cfg.tz.c_str(), 1); tzset();
      e = mktime(&t);
    }
  }
  if (e < 1600000000) { server.send(400, "text/plain", "Ungültige Zeitangabe"); return; }
  struct timeval tv = { e, 0 };
  settimeofday(&tv, nullptr);
  timeSource = 2; timeValid = true; rtcWrite = true; lastAlarmMin = -1;
  P->displayReset(); parolaRunning = false; active = -1;
  applyBrightness(true);
  Serial.printf("[Zeit] manuell gestellt: %ld\n", (long)e);
  server.send(200, "application/json", "{\"ok\":true}");
}

void apiMessage() {
  String t = server.arg("text");
  if (t.isEmpty()) { server.send(400, "text/plain", "Parameter 'text' fehlt"); return; }
  int rep = server.hasArg("repeat") ? server.arg("repeat").toInt() : 1;
  if (server.arg("wake") == "1") { wakeDisplay(20000UL + 5000UL * constrain(rep, 1, 20)); applyBrightness(true); }
  if (server.arg("sound") == "1") PLAY(SND_MSG);
  showMessage(t, rep);
  server.send(200, "application/json", "{\"ok\":true}");
}

// Kurzzeit-Timer: /api/timer?min=5  oder  ?sec=90  –  0 bricht ab
void apiTimer() {
  long sec = server.arg("min").toInt() * 60 + server.arg("sec").toInt();
  startTimer(constrain(sec, 0L, 99L * 60 + 59));
  server.send(200, "application/json", "{\"ok\":true}");
}

void apiScan() {                 // läuft im Hintergrund: Antwort {"running":true}, bis das Ergebnis da ist
  int n = WiFi.scanComplete();
  JsonDocument d;
  if (n < 0) {
    if (n != WIFI_SCAN_RUNNING) {
      if (WiFi.status() != WL_CONNECTED && cfg.ssid.length()) { WiFi.disconnect(); wifiTry = millis(); }
      WiFi.scanNetworks(true);
    }
    d["running"] = true; sendJson(d); return;
  }
  JsonArray a = d.to<JsonArray>();
  for (int i = 0; i < n; i++) {
    String s = WiFi.SSID(i); if (s.isEmpty()) continue;
    bool dup = false; for (JsonVariant v : a) if (v["ssid"] == s) { dup = true; break; }
    if (dup) continue;
    JsonObject o = a.add<JsonObject>(); o["ssid"] = s; o["rssi"] = WiFi.RSSI(i);
    o["open"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete();
  sendJson(d);
}

// ---------------------------------------------------------------------------
//  Zugangsschutz
// ---------------------------------------------------------------------------
// Ohne Login nur bei der Ersteinrichtung (noch kein WLAN gespeichert). Ist ein Passwort gesetzt, gilt es
// auch im Einrichtungs-WLAN – sonst käme bei einem Router-Ausfall jeder in Reichweite an die Uhr.
bool authRequired() {
  if (!cfg.authEn || cfg.ssid.isEmpty()) return false;
  return cfg.webPass.length() || !(apActive && WiFi.status() != WL_CONNECTED);
}
// Fremde Webseiten sollen die Uhr nicht über den Browser des Nutzers umstellen können
bool sameOrigin() {
  String o = server.header("Origin");
  if (o.isEmpty()) return true;
  int i = o.indexOf("://");
  return i > 0 && o.substring(i + 3).equalsIgnoreCase(server.hostHeader());
}
bool authOk() { return !authRequired() || server.authenticate(cfg.webUser.c_str(), cfg.webPass.c_str()); }
bool checkAuth() {
  if (!sameOrigin()) { server.send(403, "text/plain", "Zugriff von fremder Seite abgelehnt"); return false; }
  if (authOk()) return true;
  server.requestAuthentication(BASIC_AUTH, "DotUhr", "Anmeldung erforderlich");
  return false;
}
bool uploadAuthed = false;
void onAuth(const char* uri, HTTPMethod m, WebServer::THandlerFunction h) {
  server.on(uri, m, [h]() { if (checkAuth()) h(); });
}
void onAuth(const char* uri, HTTPMethod m, WebServer::THandlerFunction h, WebServer::THandlerFunction up) {
  server.on(uri, m, [h]() { if (checkAuth()) h(); },
            [up]() {
              if (server.upload().status == UPLOAD_FILE_START) uploadAuthed = authOk() && sameOrigin();
              if (uploadAuthed) up();
            });
}

// Zugang ändern: POST /api/auth  {"en":true,"user":"admin","pass":"geheim"}
void apiAuth() {
  JsonDocument d;
  if (deserializeJson(d, server.arg("plain"))) { server.send(400, "text/plain", "JSON-Fehler"); return; }
  if (!d["en"].isNull()) cfg.authEn = d["en"].as<bool>();
  if (!d["user"].isNull()) { cfg.webUser = d["user"].as<String>(); cfg.webUser.trim(); }
  if (cfg.webUser.isEmpty()) cfg.webUser = "admin";
  if (!d["pass"].isNull()) cfg.webPass = d["pass"].as<String>();
  limitBytes(cfg.webUser, 32); limitBytes(cfg.webPass, 32);
  saveConfig();
  server.send(200, "application/json", "{\"ok\":true}");
}

String otaError; bool otaDone = false, otaFirst = true;

void setupWeb() {
  static const char* hdr[] = { "Origin" };
  server.collectHeaders(hdr, 1);
  onAuth("/api/timer", HTTP_ANY, apiTimer);
  onAuth("/", HTTP_GET, []() { server.send_P(200, "text/html", INDEX_HTML); });
  onAuth("/api/status", HTTP_GET, apiStatus);
  onAuth("/api/frame", HTTP_GET, apiFrame);
  onAuth("/api/config", HTTP_GET, apiGetConfig);
  onAuth("/api/config", HTTP_POST, apiSetConfig);
  onAuth("/api/message", HTTP_ANY, apiMessage);
  onAuth("/api/brightness", HTTP_ANY, apiBrightness);
  onAuth("/api/alarm", HTTP_ANY, apiAlarm);
  onAuth("/api/time", HTTP_ANY, apiTime);
  onAuth("/api/scan", HTTP_GET, apiScan);
  onAuth("/api/auth", HTTP_POST, apiAuth);
  onAuth("/api/weather/refresh", HTTP_POST, []() { weatherRequested = true; server.send(200, "application/json", "{\"ok\":true}"); });
  onAuth("/api/restart", HTTP_POST, []() {
    server.send(200, "application/json", "{\"ok\":true}"); restartPending = true; restartAt = millis() + 800; });
  onAuth("/api/reset", HTTP_POST, []() {
    prefs.begin("dotuhr", false); prefs.clear(); prefs.end();
    server.send(200, "application/json", "{\"ok\":true}"); restartPending = true; restartAt = millis() + 800; });

  // Firmware-Update (.bin aus "Sketch > Kompilierte Binärdatei exportieren")
  onAuth("/update", HTTP_POST,
    []() {
      if (otaError.isEmpty() && !otaDone) otaError = "Keine Datei empfangen";
      bool ok = otaError.isEmpty();
      server.sendHeader("Connection", "close");
      server.send(ok ? 200 : 400, "text/plain", ok ? String("OK - Neustart...") : otaError);
      if (ok) { restartPending = true; restartAt = millis() + 800; }
      active = -1;
    },
    []() {
      HTTPUpload& up = server.upload();
      if (up.status == UPLOAD_FILE_START) {
        otaError = ""; otaDone = false; otaFirst = true;
        P->displayReset(); parolaRunning = false;
        if (displayOff) { displayOff = false; P->displayShutdown(false); }
        mx->clear(); drawString(0, "UPD..."); active = S_MSG;
      } else if (up.status == UPLOAD_FILE_WRITE && otaError.isEmpty()) {
        esp_task_wdt_reset();
        if (otaFirst) {
          otaFirst = false;
          // Nur eine App-Datei für den ESP32-C3 zulassen: Startbyte, Chip-Kennung (5) und App-Kennung prüfen.
          // Das Komplett-Image enthält vorne den Bootloader und würde die Uhr so unbrauchbar machen.
          uint32_t magic = 0; if (up.currentSize >= 36) memcpy(&magic, up.buf + 32, 4);
          if (up.buf[0] != 0xE9 || up.buf[12] != 5 || magic != 0xABCD5432) {
            otaError = "Falsche Datei - bitte DotUhr_update_OTA.bin verwenden"; return;
          }
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) { otaError = "Update konnte nicht gestartet werden"; return; }
        }
        if (Update.write(up.buf, up.currentSize) != up.currentSize) { otaError = "Schreibfehler"; Update.abort(); return; }
        int16_t p = (int64_t)Update.progress() * W / max<size_t>(Update.size(), 1);
        for (int16_t i = 0; i < p; i++) px(i, 7);
      } else if (up.status == UPLOAD_FILE_END && otaError.isEmpty() && !otaFirst) {
        if (Update.end(true)) otaDone = true; else otaError = "Update fehlgeschlagen (Datei beschädigt?)";
      } else if (up.status == UPLOAD_FILE_ABORTED) {
        Update.abort(); otaError = "Upload abgebrochen"; active = -1;
      }
    });

  // Captive Portal: unbekannte Adressen auf die Startseite umleiten
  server.onNotFound([]() {
    if (apActive) {
      server.sendHeader("Location", "http://" + WiFi.softAPIP().toString() + "/", true);
      server.send(302, "text/plain", "");
    } else server.send(404, "text/plain", "Nicht gefunden");
  });
  server.begin();
}

// ---------------------------------------------------------------------------
//  setup / loop
// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.println("\nDotUhr " FW_VERSION);
  loadConfig();
  setenv("TZ", cfg.tz.c_str(), 1); tzset();
  pinMode(PIN_BUZZER, OUTPUT); digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_TOUCH, INPUT);

  static const MD_MAX72XX::moduleType_t HW[] = {
    MD_MAX72XX::FC16_HW, MD_MAX72XX::GENERIC_HW, MD_MAX72XX::PAROLA_HW, MD_MAX72XX::ICSTATION_HW};
  SPI.begin(PIN_CLK, -1, PIN_DIN, PIN_CS);      // eigene Pins; MD_MAX72XX nutzt dann diesen Bus
  P = new MD_Parola(HW[cfg.hw], PIN_CS, cfg.modules);
  P->begin();
  mx = P->getGraphicObject();
  W  = cfg.modules * 8;
  P->setIntensity(cfg.bright);
  P->setSpeed(cfg.speed);
  P->setCharSpacing(1);
  P->displayClear();

  rtcBegin();                      // mit DS3231 steht die Uhrzeit sofort, auch ohne WLAN

  // WLAN-Stack MUSS vor dem Webserver laufen (sonst Absturz "Invalid mbox")
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  delay(50);
  connectWiFi();
  setupWeb();
  Serial.println(apActive ? "[Setup] Einrichtungs-WLAN 'DotUhr-Setup' aktiv"
                          : "[Setup] Webserver laeuft");
  applyBrightness(true);

  // Watchdog: hängt die Hauptschleife länger als 30 s, startet die Uhr neu
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  esp_task_wdt_config_t wdt = {}; wdt.timeout_ms = 30000; wdt.trigger_panic = true;
  if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
#else
  esp_task_wdt_init(30, true);
#endif
  esp_task_wdt_add(nullptr);
}

void loop() {
  esp_task_wdt_reset();
  server.handleClient();
  handleWiFi();

  static uint32_t lastSec = 0;
  if (millis() - lastSec >= 1000) {
    lastSec = millis();
    struct tm t;
    timeValid = getLocalTime(&t, 0) && t.tm_year > 120;
    readLdr();
    handleRtc();
    applyBrightness();
  }

  handleWeather();
  handleTouch();
  handleAlarms();
  handleSound();
  updateDisplay();

  if (restartPending && (int32_t)(millis() - restartAt) >= 0) {
    mx->clear(); buzz(0); ESP.restart();
  }
  delay(1);                        // anderen Tasks (WLAN, Wetter) Zeit geben
}
