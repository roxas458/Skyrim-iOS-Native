// FME (declarative hook) runtime support, included by translated TUs that carry hooks.
//
// tools/translate/emit.py injects `if (__builtin_expect(host_fme_hooks_enabled, 0)) { ... }`
// blocks transcribed from hooks.txt. Those bodies are written in the hooks.txt dialect
// (R_EAX, c->eax, rd32(...), `return;`) and are expanded against the CPU register file here.
#pragma once
#include "rt.h"

// Non-zero when the host FME shim wants its hooks to run; the emitted branch is a cold path.
extern int host_fme_hooks_enabled;

// Guest GPR file slot: 0 = eax, 4 = ecx, ... 28 = edi.
#define RT_HREG(c, off) (*(uint32_t *)((c)->r + (off)))

// hooks.txt guest-memory accessors over the runtime's TSO-ordered LDM/STM primitives.
static inline uint8_t rd8(uint32_t a) { return (uint8_t)LDM(a, 1); }
static inline uint16_t rd16(uint32_t a) { return (uint16_t)LDM(a, 2); }
static inline uint32_t rd32(uint32_t a) { return (uint32_t)LDM(a, 4); }
// Hook bodies use rds32(ptr) as a null-tolerant pointer read: a null object reports 0.
static inline uint32_t rds32(uint32_t a) { return a ? rd32(a) : 0; }
static inline void wr8(uint32_t a, uint8_t v) { STM(a, (V)v, 1); }
static inline void wr16(uint32_t a, uint16_t v) { STM(a, (V)v, 2); }
static inline void wr32(uint32_t a, uint32_t v) { STM(a, (V)v, 4); }
