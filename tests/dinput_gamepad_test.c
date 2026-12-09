// Unit tests for Oblivion DirectInput 8 gamepad support (upstream/recomp/host/dinput.c).
// Exercises EnumDevices -> CreateDevice -> GetCapabilities -> EnumObjects -> SetProperty/GetProperty
// -> GetDeviceState (DIJOYSTATE & DIJOYSTATE2) -> GetDeviceData without touching keyboard queues.
#define DINPUT_TEST_FORCE_GAMEPAD 1
#include "../upstream/recomp/host/dinput.c"
#include <assert.h>

uint8_t *MEM;
static uint32_t g_heap = 0x100000u;
uint32_t gmalloc(uint32_t n) {
    uint32_t p = g_heap;
    g_heap = (g_heap + n + 15u) & ~15u;
    assert(g_heap < 4u * 1024u * 1024u);
    memset(MEM + p, 0, n);
    return p;
}
void gfree(uint32_t p) { (void)p; }
void rt_trap(CPU *c, int kind, uint32_t addr) {
    (void)c;
    fprintf(stderr, "unexpected trap %d at %#x\n", kind, addr);
    abort();
}

HostImport host_imports[MAX_IMPORTS];
int host_import_count;
void gheap_report(const char *tag) { (void)tag; }

static uint32_t com_call(CPU *c, uint32_t obj, unsigned slot, const uint32_t *args, unsigned n) {
    uint32_t vt = G32(obj);
    uint32_t thunk = G32(vt + slot * 4u);
    assert(thunk >= IMPORT_THUNK_BASE);
    int idx = (int)((thunk - IMPORT_THUNK_BASE) / 4u);
    assert(idx >= 0 && idx < host_import_count && host_imports[idx].fn != NULL);
    uint32_t sp = REG(c, R_ESP) - 64u;
    P32(sp, 0x12345678u);
    P32(sp + 4u, obj);
    for (unsigned i = 0; i < n; i++) P32(sp + 8u + i * 4u, args[i]);
    uint32_t saved_esp = REG(c, R_ESP);
    SETREG(c, R_ESP, sp);
    host_imports[idx].fn(c);
    uint32_t res = REG(c, R_EAX);
    assert(REG(c, R_ESP) == sp + 8u + n * 4u);
    SETREG(c, R_ESP, saved_esp);
    return res;
}

enum { CB_ENUM_DEVICES = 0x610000u, CB_ENUM_AXES = 0x610100u };
static uint32_t g_di8, g_pad_dev;
static int g_enum_dev_calls, g_enum_axis_calls;
static uint32_t g_seen_axis_ofs[16];

int host_run_guest(CPU *c, uint32_t entry) {
    if (entry == CB_ENUM_DEVICES) {
        uint32_t inst = ARG(c, 0), pv = ARG(c, 1);
        assert(pv == 0xCAFEBABEu);
        assert(G32(inst) == 580u);
        assert(G32(inst + 4u) == DI_GAMEPAD_GUID_DATA1);
        assert(G32(inst + 36u) == 0x00000215u);
        assert(strcmp((const char *)(MEM + inst + 40u), "MacBeth Gamepad") == 0);
        g_enum_dev_calls++;
        // Call IDirectInput8::CreateDevice from inside the callback, just like Oblivion does.
        uint32_t out_ptr = gmalloc(4);
        uint32_t args[3] = { inst + 4u, out_ptr, 0u };
        assert(com_call(c, g_di8, 3u, args, 3u) == 0u);
        g_pad_dev = G32(out_ptr);
        assert(g_pad_dev != 0u);
        RET(c, 0u /* DIENUM_STOP */, 2);
        return 0;
    }
    if (entry == CB_ENUM_AXES) {
        uint32_t obj = ARG(c, 0), pv = ARG(c, 1);
        assert(pv == 0xDEADBEEFu);
        assert(G32(obj) == 316u);
        uint32_t dw_ofs = G32(obj + 20u);
        uint32_t dw_type = G32(obj + 24u);
        assert((dw_type & 0x03u) != 0u);
        g_seen_axis_ofs[g_enum_axis_calls++] = dw_ofs;
        // Set DIPROP_RANGE = [-1000, +1000] via DIPH_BYID, matching Oblivion's EnumAxesCallback.
        uint32_t diprg = gmalloc(24);
        P32(diprg + 0u, 24u);
        P32(diprg + 4u, 16u);
        P32(diprg + 8u, dw_type);
        P32(diprg + 12u, 2u /* DIPH_BYID */);
        P32(diprg + 16u, (uint32_t)-1000);
        P32(diprg + 20u, 1000u);
        uint32_t args[2] = { 4u /* DIPROP_RANGE */, diprg };
        assert(com_call(c, g_pad_dev, 6u /* SetProperty */, args, 2u) == 0u);
        RET(c, 1u /* DIENUM_CONTINUE */, 2);
        return 0;
    }
    fprintf(stderr, "unexpected guest callback %#x\n", entry);
    return 1;
}

static int failed;
static void check(const char *name, int ok) {
    printf("%s: %s\n", ok ? "PASS" : "FAIL", name);
    if (!ok) failed++;
}

int main(void) {
    MEM = calloc(1, 4u * 1024u * 1024u);
    assert(MEM != NULL);

    CPU cpu;
    memset(&cpu, 0, sizeof cpu);
    SETREG(&cpu, R_ESP, 0x80000u);
    SETREG(&cpu, 272, 0x70000u);
    P32(0x70000u, 0x70010u);

    // 1. DirectInput8Create
    uint32_t di8_out = gmalloc(4);
    uint32_t sp = REG(&cpu, R_ESP) - 32u;
    P32(sp, 0x12345678u);
    P32(sp + 4u, 0u); P32(sp + 8u, 0x0800u); P32(sp + 12u, 0u); P32(sp + 16u, di8_out); P32(sp + 20u, 0u);
    SETREG(&cpu, R_ESP, sp);
    DirectInput8Create_(&cpu);
    g_di8 = G32(di8_out);
    SETREG(&cpu, R_ESP, 0x80000u);
    check("DirectInput8Create creates IDirectInput8A", g_di8 != 0u);

    // 2. EnumDevices(DI8DEVCLASS_KEYBOARD) must NOT enumerate the gamepad
    {
        uint32_t args[4] = { 3u /* DI8DEVCLASS_KEYBOARD */, CB_ENUM_DEVICES, 0xCAFEBABEu, 1u };
        assert(com_call(&cpu, g_di8, 4u /* EnumDevices */, args, 4u) == 0u);
        check("EnumDevices(KEYBOARD) skips gamepad", g_enum_dev_calls == 0);
    }

    // 3. EnumDevices(DI8DEVCLASS_GAMECTRL) enumerates gamepad and creates device
    {
        uint32_t args[4] = { 4u /* DI8DEVCLASS_GAMECTRL */, CB_ENUM_DEVICES, 0xCAFEBABEu, 1u };
        assert(com_call(&cpu, g_di8, 4u /* EnumDevices */, args, 4u) == 0u);
        check("EnumDevices(GAMECTRL) enumerates gamepad & creates device", g_enum_dev_calls == 1 && g_pad_dev != 0u);
    }

    // 4. GetCapabilities & default [0..65535] centered state when disconnected
    {
        uint32_t caps = gmalloc(44);
        P32(caps, 44u);
        uint32_t args[1] = { caps };
        assert(com_call(&cpu, g_pad_dev, 3u /* GetCapabilities */, args, 1u) == 0u);
        check("GetCapabilities reports 6 axes, 16 buttons, 1 POV",
              G32(caps + 4u) == 1u && G32(caps + 8u) == 0x215u &&
              G32(caps + 12u) == 6u && G32(caps + 16u) == 16u && G32(caps + 20u) == 1u);

        uint32_t js = gmalloc(272);
        uint32_t sargs[2] = { 272u, js };
        assert(com_call(&cpu, g_pad_dev, 9u /* GetDeviceState */, sargs, 2u) == 0u);
        check("Disconnected gamepad defaults to centered 32767 and POV=-1",
              G32(js + 0u) == 32767u && G32(js + 4u) == 32767u && G32(js + 8u) == 32767u &&
              G32(js + 32u) == 0xFFFFFFFFu && MEM[js + 48u] == 0u);
    }

    // 5. EnumObjects(DIDFT_AXIS) sets [-1000, +1000] via DIPH_BYID; verify GetProperty
    {
        uint32_t args[3] = { CB_ENUM_AXES, 0xDEADBEEFu, 0x03u /* DIDFT_AXIS */ };
        assert(com_call(&cpu, g_pad_dev, 4u /* EnumObjects */, args, 3u) == 0u);
        check("EnumObjects(DIDFT_AXIS) enumerates all 6 axes",
              g_enum_axis_calls == 6 && g_seen_axis_ofs[0] == 0u && g_seen_axis_ofs[5] == 20u);

        uint32_t diprg = gmalloc(24);
        P32(diprg + 0u, 24u); P32(diprg + 4u, 16u); P32(diprg + 8u, 20u); P32(diprg + 12u, 1u /* DIPH_BYOFFSET */);
        uint32_t gargs[2] = { 4u /* DIPROP_RANGE */, diprg };
        assert(com_call(&cpu, g_pad_dev, 5u /* GetProperty */, gargs, 2u) == 0u);
        check("GetProperty(DIPROP_RANGE) returns -1000..+1000",
              (int32_t)G32(diprg + 16u) == -1000 && (int32_t)G32(diprg + 20u) == 1000);
    }

    // 6. Connected gamepad state: sticks (with Y inversion + mirrored right stick), triggers, buttons, POV
    {
        FNVPadState ps = {0};
        ps.lx = 32767;
        ps.ly = 32767;   // up -> DirectInput lY must be -1000
        ps.rx = -32767;  // left -> lZ & lRx must be -1000
        ps.ry = -32767;  // down -> DirectInput lRy & lRz must be +1000
        ps.left_trigger = 200;
        ps.right_trigger = 180;
        ps.buttons = 0x1000u | 0x0200u | 0x0001u | 0x0008u; // A + RB + DPad Up-Right
        fnv_pad_physical_state(&ps, 1);

        uint32_t js = gmalloc(272);
        uint32_t sargs[2] = { 272u, js };
        assert(com_call(&cpu, g_pad_dev, 9u /* GetDeviceState */, sargs, 2u) == 0u);
        check("Axes map cleanly with DirectInput Y inversion and mirrored right stick",
              (int32_t)G32(js + 0u) == 1000 &&
              (int32_t)G32(js + 4u) == -1000 &&
              (int32_t)G32(js + 8u) == -1000 &&
              (int32_t)G32(js + 12u) == -1000 &&
              (int32_t)G32(js + 16u) == 1000 &&
              (int32_t)G32(js + 20u) == 1000);
        check("POV hat and buttons (including LT/RT as buttons 6/7) map cleanly",
              G32(js + 32u) == 4500u &&
              MEM[js + 48u + 0u] == 0x80u && // A
              MEM[js + 48u + 1u] == 0x00u && // B
              MEM[js + 48u + 5u] == 0x80u && // RB
              MEM[js + 48u + 6u] == 0x80u && // LT
              MEM[js + 48u + 7u] == 0x80u && // RT
              MEM[js + 48u + 12u] == 0x80u && // DPad Up
              MEM[js + 48u + 15u] == 0x80u);  // DPad Right

        // Test deadzone (20% = 2000): small stick deflection snaps to 0
        uint32_t dipdz = gmalloc(20);
        P32(dipdz + 0u, 20u); P32(dipdz + 4u, 16u); P32(dipdz + 8u, 0u); P32(dipdz + 12u, 0u /* DIPH_DEVICE */);
        P32(dipdz + 16u, 2000u);
        uint32_t dzargs[2] = { 5u /* DIPROP_DEADZONE */, dipdz };
        assert(com_call(&cpu, g_pad_dev, 6u /* SetProperty */, dzargs, 2u) == 0u);
        ps.lx = 4000; ps.ly = -4000;
        fnv_pad_physical_state(&ps, 1);
        assert(com_call(&cpu, g_pad_dev, 9u /* GetDeviceState */, sargs, 2u) == 0u);
        check("DIPROP_DEADZONE snaps small stick deflection to center",
              (int32_t)G32(js + 0u) == 0 && (int32_t)G32(js + 4u) == 0);
    }

    // 7. GetDeviceData on gamepad must NOT consume keyboard queue events
    {
        input_key(0x1Eu /* DIK_A */, 1);
        uint32_t inout = gmalloc(4);
        uint32_t arr = gmalloc(20 * 4);
        P32(inout, 4u);
        uint32_t dargs[4] = { 20u, arr, inout, 0u };
        assert(com_call(&cpu, g_pad_dev, 10u /* GetDeviceData */, dargs, 4u) == 0u);
        check("GetDeviceData on gamepad returns 0 and leaves keyboard queue intact",
              G32(inout) == 0u && input_pending(0) == 1);
    }

    // 8. GetObjectInfo & GetDeviceInfo
    {
        uint32_t oi = gmalloc(316);
        P32(oi, 316u);
        uint32_t oargs[3] = { oi, 20u, 1u /* DIPH_BYOFFSET */ };
        assert(com_call(&cpu, g_pad_dev, 14u /* GetObjectInfo */, oargs, 3u) == 0u);
        uint32_t di = gmalloc(580);
        P32(di, 580u);
        uint32_t iargs[1] = { di };
        assert(com_call(&cpu, g_pad_dev, 15u /* GetDeviceInfo */, iargs, 1u) == 0u);
        check("GetObjectInfo and GetDeviceInfo populate gamepad metadata",
              strcmp((const char *)(MEM + oi + 32u), "Z Rotation") == 0 &&
              strcmp((const char *)(MEM + di + 40u), "MacBeth Gamepad") == 0);
    }

    free(MEM);
    if (failed) {
        fprintf(stderr, "%d test(s) failed\n", failed);
        return 1;
    }
    printf("PASS: DirectInput 8 gamepad support\n");
    return 0;
}
