#!/bin/bash
# Führt die echte Firmware auf dem PC aus (Hardware ist nachgebildet).
#   ./run.sh        alle Tests
#   ./run.sh sim    Uhr simulieren: Web-Oberfläche unter http://127.0.0.1:8080
set -e; cd "$(dirname "$0")"; mkdir -p build/lib
for r in MajicDesigns/MD_Parola MajicDesigns/MD_MAX72XX bblanchon/ArduinoJson; do
  d=build/lib/$(basename $r); [ -d $d ] || git clone -q --depth 1 https://github.com/$r.git $d; done
for f in WString.h WString.cpp stdlib_noniso.h; do
  [ -f build/$f ] || curl -fsSL -o build/$f https://raw.githubusercontent.com/espressif/arduino-esp32/2.0.17/cores/esp32/$f; done
F="-Iinc -Ibuild -Ibuild/lib/MD_MAX72XX/src -Ibuild/lib/MD_Parola/src -Ibuild/lib/ArduinoJson/src -DARDUINO=10819 -DARDUINO_ARCH_ESP32 -DESP32
 -DARDUINOJSON_ENABLE_ARDUINO_PRINT=0 -DARDUINOJSON_ENABLE_ARDUINO_STREAM=0 -DARDUINOJSON_ENABLE_ARDUINO_STRING=1 -w -O1 -g -fsanitize=address,undefined"
[ "$1" = sim ] && T=simulator || T=test_firmware
gcc $F -c inc/stdlib_noniso.c -o build/noniso.o
g++ -std=gnu++17 $F $T.cpp stubs.cpp build/WString.cpp build/lib/MD_MAX72XX/src/*.cpp build/lib/MD_Parola/src/*.cpp build/noniso.o \
  -Wl,--wrap=time,--wrap=settimeofday -o build/$T
./build/$T
