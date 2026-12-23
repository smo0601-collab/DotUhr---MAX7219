#pragma once
#include <string.h>
#include <stdio.h>
#define PROGMEM
#define PGM_P const char*
#define PSTR(s) (s)
#define pgm_read_byte(p) (*(const uint8_t*)(p))
#define pgm_read_word(p) (*(const uint16_t*)(p))
#define strlen_P strlen
#define strcpy_P strcpy
#define strncpy_P strncpy
#define memcpy_P memcpy
#define memmove_P memmove
#define strcmp_P strcmp
#define strstr_P strstr
#define vsnprintf_P vsnprintf
#define snprintf_P snprintf
#define strcat_P strcat
