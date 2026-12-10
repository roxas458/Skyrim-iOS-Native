#pragma once
#include <stdint.h>
// Reversible process-local guest pointer transform. This is compatibility,
// not a promise of cryptographic protection or Windows bit-level identity.
static inline uint32_t probe_rotl32(uint32_t v,unsigned n){
    n&=31u;return n?(v<<n)|(v>>(32u-n)):v;
}
static inline uint32_t probe_rotr32(uint32_t v,unsigned n){
    n&=31u;return n?(v>>n)|(v<<(32u-n)):v;
}
static inline uint32_t probe_encode_pointer(uint32_t v,uint32_t cookie){
    return probe_rotr32(v^cookie,cookie&31u);
}
static inline uint32_t probe_decode_pointer(uint32_t v,uint32_t cookie){
    return probe_rotl32(v,cookie&31u)^cookie;
}
