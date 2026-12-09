// SPDX-License-Identifier: GPL-3.0-or-later
// MacBeth host port: the upstream FME sources' view of the guest CPU.
//
// This header is included ONLY by the 18 upstream/fme/*.c translation units (through rt32.h). It is
// never mixed with the recompiler's rt.h / host.h, whose CPU is the same 8960-byte register file but
// reached through different accessors. The layout here is the Ghidra x86 register file that rt.h
// defines: the eight GPRs at 0..31, FS base at 272, the x87 TOP field byte at 8900, and ST0..ST7
// carried as 8-byte doubles at 4352 + 16*i.
#pragma once
#include <stdint.h>

typedef union CPU {
    uint8_t r[8960];
    struct {
        uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi;
        uint8_t _pad1[272 - 32];
        uint32_t fsbase;
        uint8_t _pad2[8900 - 276];
        uint8_t top;
        uint8_t _pad3[8960 - 8901];
    };
} CPU;

typedef void (*gfn)(CPU *);

// Pops the x87 stack the way the MacBeth host stores it: ST0 is read from 4352, ST1..ST7 shift down,
// and the TOP byte at 8900 advances. Host side: upstream/recomp/host/fme_macbeth_shim.c.
double fme_x87_pop(CPU *cpu);