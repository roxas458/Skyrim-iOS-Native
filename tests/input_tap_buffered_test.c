// input_script_tap_buffered: a script tap the game sees both ways — two polling reads stay down, and
// (for scan codes) the DirectInput keyboard queue gets the 0x80 / 0x00 pair, so GetDeviceData(DIDFT_BUFF)
// observes the keystroke. Everything else about input.c must stay exactly as it was.
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "input.h"

// The DirectInput-facing (not in input.h) and script-override entry points.
void input_dinput_keyboard_state(uint8_t out[256]);
void input_dinput_mouse_state(int32_t *dx, int32_t *dy, int32_t *dz, uint8_t b[8]);
void input_set_scancode_disabled(int sc, int disabled);
void input_script_tap_scancode(int sc);
void input_script_hold_scancode(int sc);
void input_script_release_scancode(int sc);
void gheap_report(void) {}   // input_script_tick's optional weak heap report

static const char *name;
static void check(const char *what, int good) {
    printf("%s: %s\n", good ? "PASS" : "FAIL", what);
    if (!good) name = what;
}

int main(void) {
    uint8_t k[256], b[8];
    int32_t dx, dy, dz;
    uint32_t ofs, data;

    // A plain tap stays one read (the pre-existing behaviour, used by the NVSE-lite shim).
    input_script_tap_scancode(28);
    input_dinput_keyboard_state(k);
    check("input_script_tap_scancode is down for one read", k[28] == 0x80);
    input_dinput_keyboard_state(k);
    check("input_script_tap_scancode is up on the next read", k[28] == 0);

    // A buffered tap: two polling reads down...
    check("nothing queued before the tap", input_pending(0) == 0);
    input_script_tap_buffered(28);
    check("input_script_tap_buffered queues press+release", input_pending(0) == 2);
    input_dinput_keyboard_state(k);
    check("buffered tap: first polling read is down", k[28] == 0x80);
    input_dinput_keyboard_state(k);
    check("buffered tap: second polling read is still down", k[28] == 0x80);
    input_dinput_keyboard_state(k);
    check("buffered tap: third polling read is up", k[28] == 0);
    // ...and the same keystroke in the buffered DirectInput queue.
    check("queued press is ofs=DIK data=0x80", input_pop_event(0, &ofs, &data, -1) && ofs == 28 && data == 0x80);
    check("queued release is ofs=DIK data=0x00", input_pop_event(0, &ofs, &data, -1) && ofs == 28 && data == 0x00);
    check("the queue is empty again", !input_pop_event(0, &ofs, &data, -1));

    // Mouse buttons: the two-read counter applies, but nothing is pushed to the keyboard queue.
    input_script_tap_buffered(256);
    check("a mouse-button tap does not touch the keyboard queue", input_pending(0) == 0);
    input_dinput_mouse_state(&dx, &dy, &dz, b);
    check("buffered mouse tap: first read is down", b[0] == 0x80);
    input_dinput_mouse_state(&dx, &dy, &dz, b);
    check("buffered mouse tap: second read is down", b[0] == 0x80);
    input_dinput_mouse_state(&dx, &dy, &dz, b);
    check("buffered mouse tap: third read is up", b[0] == 0);

    // Out-of-range keys are ignored rather than pushing a stray event.
    input_script_tap_buffered(-1);
    input_script_tap_buffered(264);
    check("out-of-range taps are ignored", input_pending(0) == 0);

    // Holds are unaffected: they stay down until released.
    input_script_hold_scancode(30);
    input_dinput_keyboard_state(k);
    input_dinput_keyboard_state(k);
    check("input_script_hold_scancode stays down across reads", k[30] == 0x80);
    input_script_release_scancode(30);
    input_dinput_keyboard_state(k);
    check("input_script_release_scancode is up", k[30] == 0);

    // A disabled scancode still masks the user's own key, and a hold still reads through it.
    input_set_scancode_disabled(31, 1);
    input_key(31, 1);
    input_dinput_keyboard_state(k);
    check("a disabled scancode masks the user's key", k[31] == 0);
    input_key(31, 0);
    input_script_hold_scancode(31);
    input_dinput_keyboard_state(k);
    check("a script hold reads through a disabled scancode", k[31] == 0x80);
    input_script_release_scancode(31);
    input_set_scancode_disabled(31, 0);

    printf("%s\n", name ? "FAILED" : "PASS: input_script_tap_buffered verified (polling, queue, mouse, hold/disable)");
    return name ? 1 : 0;
}
