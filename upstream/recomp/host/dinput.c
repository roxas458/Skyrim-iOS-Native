// DirectInput8 (keyboard, mouse, and Oblivion DirectInput gamepad via FNVPad / GameController)
// + XInput 1.3 (Fallout 3, Fallout: New Vegas, Skyrim).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "com.h"
#include "input.h"
#include "FNVPad.h"
extern void input_dinput_keyboard_state(uint8_t out[256]);
extern void input_dinput_mouse_state(int32_t *dx, int32_t *dy, int32_t *dz, uint8_t b[8]);
extern int input_is_scancode_disabled(int sc);
extern int host_run_guest(CPU *c, uint32_t entry) __attribute__((weak));
#ifndef DINPUT_TEST_FORCE_GAMEPAD
__attribute__((weak)) int host_run_guest(CPU *c, uint32_t entry) { (void)c; (void)entry; return 1; }
#endif
#if defined(FNV_GAME_INPUT_CONTEXT) && !defined(FNV_PROBE)
static void fnv_sample_game_context(void);
#else
static void fnv_sample_game_context(void){}
#endif

static uint32_t vt_di8, vt_dev;

static void QueryInterface_(CPU *c) { P32(ARG(c, 2), 0); RET(c, 0x80004002u, 3); }   // E_NOINTERFACE

// ---- DirectInput 8 Gamepad helpers (Oblivion PC uses DirectInput rather than XInput) -----------
// Stable virtual gamepad GUID ("MACB...") returned by EnumDevices and recognized by CreateDevice.
#define DI_GAMEPAD_GUID_DATA1 0x4d414342u
static const uint8_t k_gamepad_guid[16] = {
    0x42, 0x43, 0x41, 0x4d, 0x54, 0x45, 0x31, 0x48,
    0x47, 0x41, 0x4d, 0x45, 0x50, 0x41, 0x44, 0x30,
};
static const uint8_t k_di_obj_guid_tail[12] = {
    0xf3, 0xc9, 0xcf, 0x11, 0xbf, 0xc7, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00,
};
static const uint32_t k_axis_guid_d1[6] = {
    0xA36D02E0u, // GUID_XAxis
    0xA36D02E1u, // GUID_YAxis
    0xA36D02E2u, // GUID_ZAxis
    0xA36D02F4u, // GUID_RxAxis
    0xA36D02F5u, // GUID_RyAxis
    0xA36D02E3u, // GUID_RzAxis
};
static const char *const k_axis_names[6] = {
    "X Axis", "Y Axis", "Z Axis", "X Rotation", "Y Rotation", "Z Rotation",
};

// Device extra storage inside COM_DATA(obj) (80 bytes total):
//   +0  : uint32_t kind (0=keyboard, 1=mouse, 2=gamepad)
//   +4  : int32_t  axis_min[6] (default 0)
//   +28 : int32_t  axis_max[6] (default 65535)
//   +52 : uint32_t deadzone[6] (default 0, in DirectInput 0..10000 scale)
#define DI_DEV_DATA_BYTES 80u
static int dev_kind(CPU *c) { return (int)G32(COM_DATA(COM_THIS(c))); }
static uint32_t dev_axis_min_va(uint32_t obj, unsigned idx) { return COM_DATA(obj) + 4u + idx * 4u; }
static uint32_t dev_axis_max_va(uint32_t obj, unsigned idx) { return COM_DATA(obj) + 28u + idx * 4u; }
static uint32_t dev_deadzone_va(uint32_t obj, unsigned idx) { return COM_DATA(obj) + 52u + idx * 4u; }

static void di_fill_device_instance(uint32_t dst, uint32_t max_sz, int kind) {
    uint32_t sz = (max_sz == 0 || max_sz > 580u) ? 580u : max_sz;
    memset(MEM + dst, 0, sz);
    if (sz >= 4u) P32(dst, sz);
    if (kind == 2) {
        if (sz >= 20u) memcpy(MEM + dst + 4u, k_gamepad_guid, 16);
        if (sz >= 36u) memcpy(MEM + dst + 20u, k_gamepad_guid, 16);
        if (sz >= 40u) P32(dst + 36u, 0x00000215u); // DI8DEVTYPE_GAMEPAD | DI8DEVTYPEGAMEPAD_STANDARD
        if (sz >= 300u) snprintf((char *)(MEM + dst + 40u), 260, "MacBeth Gamepad");
        if (sz >= 560u) snprintf((char *)(MEM + dst + 300u), 260, "MacBeth Gamepad");
        if (sz >= 580u) {
            P32(dst + 576u, 0x00050001u); // wUsagePage=0x01 (Generic Desktop), wUsage=0x05 (Gamepad)
        }
    } else if (kind == 1) {
        if (sz >= 40u) P32(dst + 36u, 0x00000212u); // DI8DEVTYPE_MOUSE
        if (sz >= 300u) snprintf((char *)(MEM + dst + 40u), 260, "Mouse");
        if (sz >= 560u) snprintf((char *)(MEM + dst + 300u), 260, "Mouse");
    } else {
        if (sz >= 40u) P32(dst + 36u, 0x00000413u); // DI8DEVTYPE_KEYBOARD
        if (sz >= 300u) snprintf((char *)(MEM + dst + 40u), 260, "Keyboard");
        if (sz >= 560u) snprintf((char *)(MEM + dst + 300u), 260, "Keyboard");
    }
}

static void di_fill_object_instance(uint32_t dst, uint32_t guid_d1, uint32_t ofs,
                                    uint32_t type, uint32_t flags, const char *name) {
    memset(MEM + dst, 0, 316u);
    P32(dst + 0u, 316u);           // dwSize (sizeof DIDEVICEOBJECTINSTANCEA)
    P32(dst + 4u, guid_d1);
    memcpy(MEM + dst + 8u, k_di_obj_guid_tail, 12);
    P32(dst + 20u, ofs);           // dwOfs
    P32(dst + 24u, type);          // dwType
    P32(dst + 28u, flags);         // dwFlags
    snprintf((char *)(MEM + dst + 32u), 260, "%s", name);
}

// Invoke a 2-argument Win32 __stdcall DirectInput enumeration callback on the guest thread.
// `buf_floor` is the lowest guest stack address used by the caller's temporary struct.
static uint32_t call_di_enum_cb(CPU *c, uint32_t fn, uint32_t buf_floor, uint32_t a0, uint32_t a1) {
    if (!fn || buf_floor < 256u) return 0;
    CPU saved = *c;
    uint32_t sp = (buf_floor - 128u) & ~15u;
    uint32_t teb = REG(c, 272), seh = (teb && teb <= 0xfffffffcu) ? G32(teb) : 0;
    P32(sp, HOST_EXIT_THUNK);
    P32(sp + 4u, a0);
    P32(sp + 8u, a1);
    SETREG(c, R_ESP, sp);
    int trap = host_run_guest(c, fn);
    uint32_t res = REG(c, R_EAX);
    *c = saved;
    if (teb && teb <= 0xfffffffcu) P32(teb, seh);
    return trap ? 0u : res;
}

static int32_t di_map_axis(int32_t v, int32_t lo, int32_t hi, uint32_t deadzone) {
    int64_t mid = ((int64_t)lo + (int64_t)hi) / 2;
    if (hi <= lo) return lo;
    if (v < -32767) v = -32767;
    if (v > 32767) v = 32767;
    if (deadzone > 0u) {
        if (deadzone >= 10000u) return (int32_t)mid;
        int32_t thresh = (int32_t)(((int64_t)deadzone * 32767) / 10000);
        if (v >= -thresh && v <= thresh) return (int32_t)mid;
    }
    if (v == 0) return (int32_t)mid;
    int64_t span = (int64_t)hi - (int64_t)lo;
    int64_t mapped = (int64_t)lo + ((int64_t)(v + 32767) * span + 32767) / 65534;
    if (mapped < lo) mapped = lo;
    if (mapped > hi) mapped = hi;
    return (int32_t)mapped;
}

static uint32_t di_dpad_pov(uint16_t buttons) {
    int up = (buttons & 0x0001u) != 0;
    int down = (buttons & 0x0002u) != 0;
    int left = (buttons & 0x0004u) != 0;
    int right = (buttons & 0x0008u) != 0;
    if (up && right) return 4500u;
    if (down && right) return 13500u;
    if (down && left) return 22500u;
    if (up && left) return 31500u;
    if (up) return 0u;
    if (right) return 9000u;
    if (down) return 18000u;
    if (left) return 27000u;
    return 0xFFFFFFFFu;
}

static int di_axis_index_from_prop(uint32_t dw_obj, uint32_t dw_how) {
    if (dw_how == 1u /* DIPH_BYOFFSET */) {
        if (dw_obj <= 20u && (dw_obj & 3u) == 0u) return (int)(dw_obj / 4u);
        return -1;
    }
    if (dw_how == 2u /* DIPH_BYID */) {
        if ((dw_obj & 0x03u) != 0u) {
            uint32_t inst = (dw_obj >> 8) & 0xFFFFu;
            if (inst < 6u) return (int)inst;
        }
        return -1;
    }
    return -1;
}

// ---- IDirectInputDevice8A ---------------------------------------------------------------------
// device kind lives in the COM data word: 0 keyboard, 1 mouse, 2 gamepad/joystick
static void Dev_GetCapabilities(CPU *c) {
    uint32_t p = ARG(c, 1), sz = G32(p);
    int kind = dev_kind(c);
    if (sz > 4) memset(MEM + p + 4, 0, sz - 4);
    if (sz >= 24) {
        P32(p + 4, 1); // DIDC_ATTACHED
        if (kind == 1) {
            P32(p + 8, 0x00000212u); // DI8DEVTYPE_MOUSE | DI8DEVTYPEMOUSE_TRADITIONAL
            P32(p + 12, 3);          // dwAxes (X, Y, Z)
            P32(p + 16, 8);          // dwButtons (DIMOUSESTATE2)
            P32(p + 20, 0);          // dwPOVs
        } else if (kind == 2) {
            P32(p + 8, 0x00000215u); // DI8DEVTYPE_GAMEPAD | DI8DEVTYPEGAMEPAD_STANDARD
            P32(p + 12, 6);          // dwAxes (X, Y, Z, Rx, Ry, Rz)
            P32(p + 16, 16);         // dwButtons (ABXY, LB/RB, LT/RT, Back/Start, L3/R3, D-pad)
            P32(p + 20, 1);          // dwPOVs (D-pad hat switch)
        } else {
            P32(p + 8, 0x00000413u); // DI8DEVTYPE_KEYBOARD | DI8DEVTYPEKEYBOARD_PCENH
            P32(p + 12, 0);          // dwAxes
            P32(p + 16, 128);        // dwButtons
            P32(p + 20, 0);          // dwPOVs
        }
    }
    RET(c, 0, 2);
}
static uint64_t n_state[3], n_data[3], n_delivered[3];
static int trace_in(void) { static int t = -1; if (t < 0) t = getenv("FNV_TRACE_INPUT") != NULL; return t; }
static void report(void) {
    static uint64_t last; uint64_t now = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
    if (trace_in() && now - last > 2000000000ull) { last = now;
        fprintf(stderr, "[dinput] kbd state %llu data %llu delivered %llu | mouse state %llu data %llu delivered %llu | pad state %llu data %llu\n",
            (unsigned long long)n_state[0], (unsigned long long)n_data[0], (unsigned long long)n_delivered[0],
            (unsigned long long)n_state[1], (unsigned long long)n_data[1], (unsigned long long)n_delivered[1],
            (unsigned long long)n_state[2], (unsigned long long)n_data[2]); }
}
static void Dev_GetDeviceState(CPU *c) {
    fnv_sample_game_context();
    uint32_t obj = COM_THIS(c);
    uint32_t n = ARG(c, 1), out = ARG(c, 2);
    int kind = dev_kind(c);
    int stat_idx = (kind >= 0 && kind < 3) ? kind : 0;
    n_state[stat_idx]++; report();
    memset(MEM + out, 0, n);
    if (kind == 0) {
        uint8_t k[256]; input_dinput_keyboard_state(k); memcpy(MEM + out, k, n < 256 ? n : 256);
    } else if (kind == 1) {
        int32_t dx, dy, dz; uint8_t b[8]; input_dinput_mouse_state(&dx, &dy, &dz, b);
        if (n >= 12) { P32(out, (uint32_t)dx); P32(out + 4, (uint32_t)dy); P32(out + 8, (uint32_t)dz); }
        memcpy(MEM + out + 12, b, n >= 20 ? 8 : n > 12 ? n - 12 : 0);    // DIMOUSESTATE (4 buttons) / DIMOUSESTATE2 (8)
    } else if (kind == 2) {
        // DIJOYSTATE (80 bytes) and DIJOYSTATE2 (272 bytes) share identical offsets 0..79.
        FNVPadState ps = {0};
        int connected = fnv_analog_enabled();
        if (connected) fnv_pad_snapshot(&ps);

        int32_t raw[6] = {
            connected ? (int32_t)ps.lx  : 0, // +0  lX  (Left Stick X)
            connected ? -(int32_t)ps.ly : 0, // +4  lY  (Left Stick Y, DirectInput up = negative)
            connected ? (int32_t)ps.rx  : 0, // +8  lZ  (Right Stick X -> Oblivion default iJoystickLookLeftRight=3)
            connected ? (int32_t)ps.rx  : 0, // +12 lRx (Right Stick X -> Xbox 360 INI iJoystickLookLeftRight=4)
            connected ? -(int32_t)ps.ry : 0, // +16 lRy (Right Stick Y -> Xbox 360 INI iJoystickLookUpDown=5)
            connected ? -(int32_t)ps.ry : 0, // +20 lRz (Right Stick Y -> Oblivion default iJoystickLookUpDown=6)
        };
        for (unsigned i = 0; i < 6u && (i + 1u) * 4u <= n; i++) {
            int32_t lo = (int32_t)G32(dev_axis_min_va(obj, i));
            int32_t hi = (int32_t)G32(dev_axis_max_va(obj, i));
            uint32_t dz = G32(dev_deadzone_va(obj, i));
            P32(out + i * 4u, (uint32_t)di_map_axis(raw[i], lo, hi, dz));
        }
        // rgdwPOV[4] at offset +32..+47
        if (n >= 36u) P32(out + 32u, connected ? di_dpad_pov(ps.buttons) : 0xFFFFFFFFu);
        if (n >= 40u) P32(out + 36u, 0xFFFFFFFFu);
        if (n >= 44u) P32(out + 40u, 0xFFFFFFFFu);
        if (n >= 48u) P32(out + 44u, 0xFFFFFFFFu);
        // rgbButtons[32/128] at offset +48
        if (connected && n > 48u) {
            uint8_t btns[16] = {
                (ps.buttons & 0x1000u) ? 0x80u : 0u, // 0:  A
                (ps.buttons & 0x2000u) ? 0x80u : 0u, // 1:  B
                (ps.buttons & 0x4000u) ? 0x80u : 0u, // 2:  X
                (ps.buttons & 0x8000u) ? 0x80u : 0u, // 3:  Y
                (ps.buttons & 0x0100u) ? 0x80u : 0u, // 4:  LB
                (ps.buttons & 0x0200u) ? 0x80u : 0u, // 5:  RB
                (ps.left_trigger > 64u) ? 0x80u : 0u,  // 6:  LT
                (ps.right_trigger > 64u) ? 0x80u : 0u, // 7:  RT
                (ps.buttons & 0x0020u) ? 0x80u : 0u, // 8:  Back / Options
                (ps.buttons & 0x0010u) ? 0x80u : 0u, // 9:  Start / Menu
                (ps.buttons & 0x0040u) ? 0x80u : 0u, // 10: L3
                (ps.buttons & 0x0080u) ? 0x80u : 0u, // 11: R3
                (ps.buttons & 0x0001u) ? 0x80u : 0u, // 12: D-pad Up
                (ps.buttons & 0x0002u) ? 0x80u : 0u, // 13: D-pad Down
                (ps.buttons & 0x0004u) ? 0x80u : 0u, // 14: D-pad Left
                (ps.buttons & 0x0008u) ? 0x80u : 0u, // 15: D-pad Right
            };
            uint32_t nb = n - 48u;
            if (nb > 16u) nb = 16u;
            memcpy(MEM + out + 48u, btns, nb);
        }
    }
    RET(c, 0, 3);
}
// GetDeviceData(cbObjectData, rgdod, pdwInOut, dwFlags): DIDEVICEOBJECTDATA = ofs, data, time, seq, appdata
static void Dev_GetDeviceData(CPU *c) {
    fnv_sample_game_context();
    uint32_t sz = ARG(c, 1), arr = ARG(c, 2), inout = ARG(c, 3), flags = ARG(c, 4), cap = G32(inout), n = 0;
    int dev = dev_kind(c), peek = (flags & 1) != 0;
    static uint32_t seq;
    int stat_idx = (dev >= 0 && dev < 3) ? dev : 0;
    n_data[stat_idx]++; report();
    // Gamepad is polled via GetDeviceState; never touch keyboard/mouse buffered queues.
    if (dev == 2) { P32(inout, 0); RET(c, 0, 5); return; }
    if (!arr) { P32(inout, (uint32_t)input_pending(dev)); if (!peek) { uint32_t o, d; while (input_pop_event(dev, &o, &d, -1)) {} } RET(c, 0, 5); return; }
    for (; n < cap; n++) {
        uint32_t o, d;
        if (!input_pop_event(dev, &o, &d, peek ? (int)n : -1)) break;
        if (!peek && d != 0) {
            int sc = -1;
            if (dev == 0 && o < 256) sc = (int)o;
            else if (dev == 1 && o >= 12 && o < 20) sc = 256 + (int)(o - 12);
            if (sc >= 0 && input_is_scancode_disabled(sc)) {
                n--;
                continue;
            }
        }
        uint32_t e = arr + n * sz;
        memset(MEM + e, 0, sz);
        P32(e, o); P32(e + 4, d); P32(e + 8, (uint32_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000)); P32(e + 12, ++seq);
    }
    P32(inout, n);
    n_delivered[stat_idx] += n;
    if (n && trace_in()) fprintf(stderr, "[dinput] dev %d delivered %u event(s), first ofs %#x data %#x\n", dev, n, G32(arr), G32(arr + 4));
    RET(c, 0, 5);
}
COM_STUB_OK(Dev_SetDataFormat, 1)
COM_STUB_OK(Dev_SetCooperativeLevel, 2)
static void Dev_SetProperty(CPU *c) {
    uint32_t obj = COM_THIS(c);
    uint32_t prop = ARG(c, 1), pdiph = ARG(c, 2);
    if (dev_kind(c) == 2 && pdiph) {
        uint32_t dw_size = G32(pdiph), dw_obj = G32(pdiph + 8u), dw_how = G32(pdiph + 12u);
        if (prop == 4u /* DIPROP_RANGE */ && dw_size >= 24u) {
            uint32_t lmin = G32(pdiph + 16u), lmax = G32(pdiph + 20u);
            if (dw_how == 0u /* DIPH_DEVICE */) {
                for (unsigned i = 0; i < 6u; i++) {
                    P32(dev_axis_min_va(obj, i), lmin);
                    P32(dev_axis_max_va(obj, i), lmax);
                }
            } else {
                int idx = di_axis_index_from_prop(dw_obj, dw_how);
                if (idx >= 0) {
                    P32(dev_axis_min_va(obj, (unsigned)idx), lmin);
                    P32(dev_axis_max_va(obj, (unsigned)idx), lmax);
                }
            }
        } else if (prop == 5u /* DIPROP_DEADZONE */ && dw_size >= 20u) {
            uint32_t dz = G32(pdiph + 16u);
            if (dz > 10000u) dz = 10000u;
            if (dw_how == 0u) {
                for (unsigned i = 0; i < 6u; i++) P32(dev_deadzone_va(obj, i), dz);
            } else {
                int idx = di_axis_index_from_prop(dw_obj, dw_how);
                if (idx >= 0) P32(dev_deadzone_va(obj, (unsigned)idx), dz);
            }
        }
    }
    RET(c, 0, 3);
}
static void Dev_GetProperty(CPU *c) {
    uint32_t obj = COM_THIS(c);
    uint32_t prop = ARG(c, 1), pdiph = ARG(c, 2);
    if (dev_kind(c) == 2 && pdiph) {
        uint32_t dw_size = G32(pdiph), dw_obj = G32(pdiph + 8u), dw_how = G32(pdiph + 12u);
        if (prop == 4u /* DIPROP_RANGE */ && dw_size >= 24u) {
            int idx = (dw_how == 0u) ? 0 : di_axis_index_from_prop(dw_obj, dw_how);
            if (idx < 0) idx = 0;
            P32(pdiph + 16u, G32(dev_axis_min_va(obj, (unsigned)idx)));
            P32(pdiph + 20u, G32(dev_axis_max_va(obj, (unsigned)idx)));
        } else if (prop == 5u /* DIPROP_DEADZONE */ && dw_size >= 20u) {
            int idx = (dw_how == 0u) ? 0 : di_axis_index_from_prop(dw_obj, dw_how);
            if (idx < 0) idx = 0;
            P32(pdiph + 16u, G32(dev_deadzone_va(obj, (unsigned)idx)));
        } else if (prop == 2u /* DIPROP_AXISMODE */ && dw_size >= 20u) {
            P32(pdiph + 16u, 0u); // DIPROPAXISMODE_ABS
        }
    }
    RET(c, 0, 3);
}
COM_STUB_OK(Dev_Acquire, 0)
COM_STUB_OK(Dev_Unacquire, 0)
COM_STUB_OK(Dev_SetEventNotification, 1)
COM_STUB_OK(Dev_Poll, 0)
static void Dev_EnumObjects(CPU *c) {
    uint32_t cb = ARG(c, 1), pv = ARG(c, 2), flags = ARG(c, 3);
    if (dev_kind(c) == 2 && cb && REG(c, R_ESP) >= 768u) {
        uint32_t obj_va = (REG(c, R_ESP) - 512u) & ~15u;
        int stop = 0;
        if (!stop && (flags == 0u || (flags & 0x03u) != 0u)) {
            for (unsigned i = 0; i < 6u && !stop; i++) {
                di_fill_object_instance(obj_va, k_axis_guid_d1[i], i * 4u,
                                        0x02u | (i << 8), 0x100u, k_axis_names[i]);
                if (call_di_enum_cb(c, cb, obj_va, obj_va, pv) == 0u) stop = 1;
            }
        }
        if (!stop && (flags == 0u || (flags & 0x10u) != 0u)) {
            di_fill_object_instance(obj_va, 0xA36D02F2u, 32u, 0x10u, 0u, "Hat Switch");
            if (call_di_enum_cb(c, cb, obj_va, obj_va, pv) == 0u) stop = 1;
        }
        if (!stop && (flags == 0u || (flags & 0x0Cu) != 0u)) {
            for (unsigned i = 0; i < 16u && !stop; i++) {
                char bname[32];
                snprintf(bname, sizeof bname, "Button %u", i);
                di_fill_object_instance(obj_va, 0xA36D02F0u, 48u + i,
                                        0x04u | (i << 8), 0u, bname);
                if (call_di_enum_cb(c, cb, obj_va, obj_va, pv) == 0u) stop = 1;
            }
        }
    }
    RET(c, 0, 4);
}
static void Dev_GetObjectInfo(CPU *c) {
    uint32_t out = ARG(c, 1), obj = ARG(c, 2), how = ARG(c, 3);
    uint32_t sz = out ? G32(out) : 0;
    int kind = dev_kind(c);
    if (out && sz > 4) memset(MEM + out + 4, 0, sz - 4);
    if (out && sz >= 32 + 260) {
        const char *name = "";
        char buf[32];
        uint32_t ofs = obj;
        uint32_t type = 0;
        if (kind == 1) {
            ofs = (how == 1 /* DIPH_BYOFFSET */) ? obj : (obj & 0xFF);
            if (ofs == 0) name = "X-axis";
            else if (ofs == 4) name = "Y-axis";
            else if (ofs == 8) name = "Wheel";
            else if (ofs >= 12 && ofs < 20) { snprintf(buf, sizeof buf, "Button %u", ofs - 12); name = buf; }
        } else if (kind == 2) {
            if (how == 2 /* DIPH_BYID */) {
                uint32_t inst = (obj >> 8) & 0xFFFFu;
                if ((obj & 0x03u) != 0u && inst < 6u) {
                    ofs = inst * 4u; type = 0x02u | (inst << 8); name = k_axis_names[inst];
                } else if ((obj & 0x10u) != 0u) {
                    ofs = 32u; type = 0x10u; name = "Hat Switch";
                } else if ((obj & 0x0Cu) != 0u && inst < 16u) {
                    ofs = 48u + inst; type = 0x04u | (inst << 8);
                    snprintf(buf, sizeof buf, "Button %u", inst); name = buf;
                }
            } else {
                if (ofs <= 20u && (ofs & 3u) == 0u) {
                    unsigned idx = ofs / 4u;
                    type = 0x02u | (idx << 8); name = k_axis_names[idx];
                } else if (ofs == 32u) {
                    type = 0x10u; name = "Hat Switch";
                } else if (ofs >= 48u && ofs < 64u) {
                    unsigned idx = ofs - 48u;
                    type = 0x04u | (idx << 8);
                    snprintf(buf, sizeof buf, "Button %u", idx); name = buf;
                }
            }
        }
        P32(out + 20, ofs);
        if (type) P32(out + 24, type);
        snprintf((char *)(MEM + out + 32), 260, "%s", name);
    }
    RET(c, 0, 4);
}
static void Dev_GetDeviceInfo(CPU *c) {
    uint32_t out = ARG(c, 1);
    if (out) {
        uint32_t sz = G32(out);
        if (sz >= 4u) di_fill_device_instance(out, sz, dev_kind(c));
    }
    RET(c, 0, 2);
}
COM_STUB_OK(Dev_RunControlPanel, 2)
COM_STUB_OK(Dev_Initialize, 3)

static const ComMethod dev_methods[] = {
    {"QueryInterface", QueryInterface_, 2}, {"AddRef", com_AddRef, 0}, {"Release", com_Release, 0},
    {"GetCapabilities", Dev_GetCapabilities, 1}, {"EnumObjects", Dev_EnumObjects, 3}, {"GetProperty", Dev_GetProperty, 2},
    {"SetProperty", Dev_SetProperty, 2}, {"Acquire", Dev_Acquire, 0}, {"Unacquire", Dev_Unacquire, 0},
    {"GetDeviceState", Dev_GetDeviceState, 2}, {"GetDeviceData", Dev_GetDeviceData, 4},
    {"SetDataFormat", Dev_SetDataFormat, 1}, {"SetEventNotification", Dev_SetEventNotification, 1},
    {"SetCooperativeLevel", Dev_SetCooperativeLevel, 2}, {"GetObjectInfo", Dev_GetObjectInfo, 3},
    {"GetDeviceInfo", Dev_GetDeviceInfo, 1}, {"RunControlPanel", Dev_RunControlPanel, 2},
    {"Initialize", Dev_Initialize, 3}, {"CreateEffect", NULL, 4}, {"EnumEffects", NULL, 3},
    {"GetEffectInfo", NULL, 2}, {"GetForceFeedbackState", NULL, 1}, {"SendForceFeedbackCommand", NULL, 1},
    {"EnumCreatedEffectObjects", NULL, 3}, {"Escape", NULL, 1}, {"Poll", Dev_Poll, 0},
    {"SendDeviceData", NULL, 4}, {"EnumEffectsInFile", NULL, 4}, {"WriteEffectToFile", NULL, 4},
    {"BuildActionMap", NULL, 3}, {"SetActionMap", NULL, 3}, {"GetImageInfo", NULL, 1},
};

// ---- IDirectInput8A ---------------------------------------------------------------------------
static void DI_CreateDevice(CPU *c) {
    if (!vt_dev) vt_dev = com_vtable("IDirectInputDevice8A", dev_methods, (int)(sizeof dev_methods / sizeof *dev_methods));
    uint32_t guid = ARG(c, 1);
    uint32_t g0 = G32(guid);
    uint32_t kind = (g0 == 0x6f1d2b60u) ? 1u : (g0 == DI_GAMEPAD_GUID_DATA1 ? 2u : 0u);
    fprintf(stderr, "[dinput] CreateDevice guid %08x-... (kind=%u)\n", g0, kind);
    uint32_t d = com_new(vt_dev, DI_DEV_DATA_BYTES);
    P32(COM_DATA(d), kind);
    if (kind == 2u) {
        for (unsigned i = 0; i < 6u; i++) {
            P32(dev_axis_min_va(d, i), 0u);
            P32(dev_axis_max_va(d, i), 65535u);
            P32(dev_deadzone_va(d, i), 0u);
        }
    }
    P32(ARG(c, 2), d);
    RET(c, 0, 4);
}
static void DI_EnumDevices(CPU *c) {
#if defined(FNV_GAME_OBLIVION) || defined(DINPUT_TEST_FORCE_GAMEPAD)
    // Oblivion (2006) only supports gamepads via DirectInput 8 (not XInput). Enumerate our
    // GameController-backed virtual gamepad even if the user wakes a Bluetooth controller after
    // startup; while disconnected GetDeviceState reports centered axes and no buttons.
    // Guarded to Oblivion so Fallout 3 / FNV / Skyrim keep pure XInput with zero double-input.
    uint32_t dev_type = ARG(c, 1), cb = ARG(c, 2), pv = ARG(c, 3);
    int wants_pad = (dev_type == 0u /* DI8DEVCLASS_ALL */ ||
                     dev_type == 4u /* DI8DEVCLASS_GAMECTRL */ ||
                     (dev_type & 0xFFu) == 0x14u /* DI8DEVTYPE_JOYSTICK */ ||
                     (dev_type & 0xFFu) == 0x15u /* DI8DEVTYPE_GAMEPAD */);
    if (wants_pad && cb && REG(c, R_ESP) >= 1024u) {
        uint32_t inst_va = (REG(c, R_ESP) - 768u) & ~15u;
        di_fill_device_instance(inst_va, 580u, 2);
        call_di_enum_cb(c, cb, inst_va, inst_va, pv);
    }
#endif
    RET(c, 0, 5);
}
COM_STUB_OK(DI_GetDeviceStatus, 1)
COM_STUB_OK(DI_RunControlPanel, 2)
COM_STUB_OK(DI_Initialize, 2)

static const ComMethod di8_methods[] = {
    {"QueryInterface", QueryInterface_, 2}, {"AddRef", com_AddRef, 0}, {"Release", com_Release, 0},
    {"CreateDevice", DI_CreateDevice, 3}, {"EnumDevices", DI_EnumDevices, 4}, {"GetDeviceStatus", DI_GetDeviceStatus, 1},
    {"RunControlPanel", DI_RunControlPanel, 2}, {"Initialize", DI_Initialize, 2}, {"FindDevice", NULL, 3},
    {"EnumDevicesBySemantics", NULL, 5}, {"ConfigureDevices", NULL, 4},
};

static void DirectInput8Create_(CPU *c) {
    if (!vt_di8) vt_di8 = com_vtable("IDirectInput8A", di8_methods, (int)(sizeof di8_methods / sizeof *di8_methods));
    P32(ARG(c, 3), com_new(vt_di8, 0));
    RET(c, 0, 5);
}

const ShimTable dinput_shims = { (const Shim[]){ {"DirectInput8Create", DirectInput8Create_} }, 1 };

// ---- XInput 1.3 (via macOS GameController framework) ------------------------------------------
static void XInputGetState_(CPU *c) {
    if (ARG(c, 0) || !fnv_analog_enabled()) { RET(c, 1167, 2); return; }
    uint32_t out = ARG(c, 1);
    if (!out) { RET(c, 87, 2); return; }
    FNVPadState state;
    fnv_pad_snapshot(&state);
    _Static_assert(sizeof(FNVPadState) == 16, "XINPUT_STATE ABI");
    memcpy(MEM + out, &state, 16);
    RET(c, 0, 2);
}
static void XInputSetState_(CPU *c) {
    if (ARG(c, 0) || !fnv_analog_enabled()) { RET(c, 1167, 2); return; }
    uint32_t in = ARG(c, 1);
    if (!in) { RET(c, 87, 2); return; }
    uint16_t left = (uint16_t)(MEM[in] | ((uint16_t)MEM[in + 1] << 8));
    uint16_t right = (uint16_t)(MEM[in + 2] | ((uint16_t)MEM[in + 3] << 8));
    if (trace_in()) {
        static uint16_t last_l, last_r;
        static int have_last;
        if (!have_last || left != last_l || right != last_r) {
            fprintf(stderr, "[xinput] SetState left=%u right=%u\n", (unsigned)left, (unsigned)right);
            last_l = left;
            last_r = right;
            have_last = 1;
        }
    }
    fnv_pad_set_rumble(left, right);
    RET(c, 0, 2);
}
static void XInputGetCapabilities_(CPU *c) {
    if (ARG(c, 0) || !fnv_analog_enabled()) { RET(c, 1167, 3); return; }
    uint32_t out = ARG(c, 2);
    if (!out) { RET(c, 87, 3); return; }
    memset(MEM + out, 0, 20);
    MEM[out] = 1; MEM[out + 1] = 1;
    MEM[out + 4] = 0xff; MEM[out + 5] = 0xf3; // buttons: D-pad, menu, clicks, shoulders and ABXY
    MEM[out + 6] = MEM[out + 7] = 255;       // analog triggers
    P32(out + 8, 0x7fff7fff); P32(out + 12, 0x7fff7fff);
    P32(out + 16, 0xffffffffu);              // Vibration: left & right motors supported
    RET(c, 0, 3);
}
const ShimTable xinput_shims = { (const Shim[]){
    {"xinput1_3#2", XInputGetState_}, {"xinput1_3#3", XInputSetState_},
    {"xinput1_3#4", XInputGetCapabilities_}, {"XInputGetState", XInputGetState_},
    {"XInputSetState", XInputSetState_}, {"XInputGetCapabilities", XInputGetCapabilities_}
}, 6 };
