#pragma once
#include <stdint.h>
#include <stddef.h>
// Guest ANSI CP1252 (not ISO-8859-1). No host locale dependency.
static const uint16_t probe_cp1252_high[32]={
  0x20ac,0x0081,0x201a,0x0192,0x201e,0x2026,0x2020,0x2021,
  0x02c6,0x2030,0x0160,0x2039,0x0152,0x008d,0x017d,0x008f,
  0x0090,0x2018,0x2019,0x201c,0x201d,0x2022,0x2013,0x2014,
  0x02dc,0x2122,0x0161,0x203a,0x0153,0x009d,0x017e,0x0178
};
static inline uint16_t probe_cp1252_decode(uint8_t c){
    return c>=0x80&&c<=0x9f?probe_cp1252_high[c-0x80]:c;
}
static inline uint8_t probe_cp1252_encode(uint16_t c,uint8_t replacement,int *used){
    if(c<0x80||(c>=0xa0&&c<=0xff))return (uint8_t)c;
    for(unsigned i=0;i<32;i++)if(probe_cp1252_high[i]==c)return (uint8_t)(0x80+i);
    *used=1;return replacement;
}
static inline int probe_text_overlap(uint32_t a,uint64_t an,uint32_t b,uint64_t bn){
    return an&&bn&&(uint64_t)a+an>b&&(uint64_t)b+bn>a;
}
#define PROBE_TEXT_MAX 65536u
