#pragma once
#include <stdint.h>
#include <string.h>
// Consistent guest-visible OS profile, not the real host OS version.
static inline int probe_version_size_valid(uint32_t n,int wide){
    return wide?(n==276u||n==284u):(n==148u||n==156u);
}
static inline void probe_version_put32(unsigned char *p,uint32_t v){
    for(unsigned i=0;i<4;i++)p[i]=(unsigned char)(v>>(8u*i));
}
static inline int probe_version_fill(unsigned char *p,uint32_t n,int wide){
    if(!p||!probe_version_size_valid(n,wide))return 0;
    memset(p,0,n);
    probe_version_put32(p,n);probe_version_put32(p+4,5);probe_version_put32(p+8,1);
    probe_version_put32(p+12,2600);probe_version_put32(p+16,2);
    const char csd[]="Service Pack 2";
    for(unsigned i=0;i<sizeof csd;i++)p[20+i*(wide?2u:1u)]=(unsigned char)csd[i];
    unsigned base=wide?276u:148u;
    if(n==base+8u){p[base]=2;p[base+6]=1;}
    return 1;
}
