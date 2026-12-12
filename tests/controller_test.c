/* Runs the controller and its screen on a computer with a stand-in SDK.
 * cc -DFM1_HOST_TEST -Iapp -Isdk/include -Wall -Wextra -Werror \
 *    app/screen.c app/smk37_controls.c app/chord.c app/mpc.c tests/controller_test.c
 * With an argument, writes screen frames (RGB565) to that directory. */
#include "fm1.h"
#include "mpc.h"
#include "smk37_controls.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

void groove_screen_init(void);
void groove_screen_control(void);

static uint32_t now;
static uint16_t screen[240 * 240];
static uint8_t sent[512][3];
static unsigned sent_count, busy, leds[41];

uint32_t fm1_millis(void) { return now; }
void fm1_control_request(void) {}
void fm1_controls_init(void) {}
void fm1_controls_read(struct fm1_controls *out) { smk37_controls_snapshot(out); }
void fm1_led_set(unsigned key, int on) { assert(key < 41); leds[key] = (unsigned)on; }
void fm1_screen_init(void) {}
int fm1_screen_pending(void) { return 0; }
int fm1_screen_submit(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t *p, size_t n)
{
    assert(x == 0 && w == 240 && y + h <= 240 && n >= (size_t)w * h);
    memcpy(screen + y * 240, p, w * h * 2);
    return 0;
}
unsigned fm1_midi_ready_ports(void) { return 1U << FM1_MIDI_USB; }
int fm1_midi_send_port(unsigned port, const uint8_t *m, size_t n)
{
    assert(port == FM1_MIDI_USB && n >= 2 && sent_count < 512);
    if (busy) return -2;
    memset(sent[sent_count], 0, 3);
    memcpy(sent[sent_count++], m, n);
    return 0;
}

static void run(unsigned ms)
{
    for (unsigned t = 0; t < ms; t += 10) { now += 10; groove_screen_control(); }
}
static void expect(unsigned status, unsigned a, unsigned b)
{
    assert(sent_count);
    if (sent[0][0] != status || sent[0][1] != a || sent[0][2] != b) {
        printf("expected %02X %u %u, got %02X %u %u\n", status, a, b, sent[0][0], sent[0][1], sent[0][2]);
        assert(0);
    }
    memmove(sent, sent + 1, --sent_count * sizeof *sent);
}
static void nothing(void) { assert(!sent_count); }
static void key(unsigned id, int velocity) { smk37_control_event(SMK37_KEY, id, velocity); }
static void tap(unsigned button)
{
    smk37_control_event(SMK37_BUTTON, button, 1);
    smk37_control_event(SMK37_BUTTON, button, 0);
    sent_count = 0;
}
static void frame(const char *dir, const char *name)
{
    if (!dir) return;
    char path[512];
    snprintf(path, sizeof path, "%s/%s.raw", dir, name);
    FILE *f = fopen(path, "wb");
    assert(f && fwrite(screen, 2, 240 * 240, f) == 240 * 240);
    fclose(f);
}
static void sysex(unsigned type, const char *data, unsigned n)
{
    uint8_t m[64] = {0xf0, 0x7d, 'M', 'P', 1, (uint8_t)type};
    memcpy(m + 6, data, n);
    m[6 + n] = 0xf7;
    assert(mpc_receive(m, n + 7));
}

int main(int argc, char **argv)
{
    const char *dir = argc > 1 ? argv[1] : NULL;
    groove_screen_init();
    run(100);
    nothing();

    /* Keys: note 48 is the lowest; a release matches its press after OCT. */
    key(0, 100); expect(0x90, 48, 100);
    tap(SMK37_OCT_UP);
    key(0, 0); expect(0x80, 48, 0);
    key(0, 90); expect(0x90, 60, 90); key(0, 0); expect(0x80, 60, 0);
    tap(SMK37_OCT_DOWN);
    for (unsigned i = 0; i < 6; ++i) tap(SMK37_OCT_DOWN);
    assert(smk37_octave() == -3);
    smk37_control_event(SMK37_BUTTON, SMK37_OCT_DOWN, 1);
    smk37_control_event(SMK37_BUTTON, SMK37_OCT_UP, 1);
    assert(smk37_octave() == 0);
    smk37_control_event(SMK37_BUTTON, SMK37_OCT_DOWN, 0);
    smk37_control_event(SMK37_BUTTON, SMK37_OCT_UP, 0);
    sent_count = 0;

    /* Pads: channel 10, four banks, pressure per note. */
    smk37_control_event(SMK37_PAD, 2, 80); expect(0x99, 38, 80);
    smk37_control_event(SMK37_PRESSURE, 2, 55); expect(0xa9, 38, 55);
    run(50);
    assert(leds[16]);
    tap(SMK37_PAD_BANK); /* control page */
    smk37_control_event(SMK37_PAD, 2, 0); expect(0x89, 38, 0);
    for (unsigned id = 0; id < SMK37_TRANSPORTS; ++id) {
        smk37_control_event(SMK37_PAD, id, 100); expect(0xbf, 40 + id, 127);
        smk37_control_event(SMK37_PRESSURE, id, 90); nothing();
        smk37_control_event(SMK37_PAD, id, 0); expect(0xbf, 40 + id, 0);
    }
    smk37_control_event(SMK37_PAD, 9, 100); smk37_control_event(SMK37_PAD, 9, 0); nothing();
    assert(smk37_pad_color(0, 0) == 0x103800 && smk37_pad_color(9, 0) == 0);
    run(50); frame(dir, "control");
    smk37_control_event(SMK37_PAD, 1, 100); expect(0xbf, 41, 127);
    tap(SMK37_PAD_BANK); /* bank B, with a control pad still held */
    smk37_control_event(SMK37_PAD, 1, 0); expect(0xbf, 41, 0);
    smk37_control_event(SMK37_PAD, 2, 70); expect(0x99, 54, 70);
    smk37_control_event(SMK37_PAD, 2, 0); expect(0x89, 54, 0);
    for (unsigned i = 0; i < 3; ++i) tap(SMK37_PAD_BANK);
    assert(smk37_pad_bank() == 0 && !smk37_pad_transport());

    /* Encoders are relative; faders and wheels stay quiet at power on. */
    smk37_control_event(SMK37_ENCODER, 0, 2); expect(0xb0, 70, 2);
    smk37_control_event(SMK37_ENCODER, 7, -1); expect(0xb0, 77, 127);
    smk37_control_event(SMK37_FADER, 0, 50); nothing();
    smk37_control_event(SMK37_FADER, 0, 51); expect(0xb0, 20, 51);
    tap(SMK37_FADER_BANK);
    smk37_control_event(SMK37_FADER, 0, 52); expect(0xb0, 24, 52);
    tap(SMK37_FADER_BANK);
    smk37_control_event(SMK37_FADER, 4, 64); smk37_control_event(SMK37_FADER, 5, 0); nothing();
    smk37_control_event(SMK37_FADER, 4, 127); expect(0xe0, 127, 127);
    smk37_control_event(SMK37_FADER, 4, 64); expect(0xe0, 0, 64);
    smk37_control_event(SMK37_FADER, 5, 30); expect(0xb0, 1, 30);
    smk37_control_event(SMK37_PEDAL, 0, 127); expect(0xb0, 64, 127);
    smk37_control_event(SMK37_PEDAL, 0, 100); nothing();
    smk37_control_event(SMK37_PEDAL, 0, 0); expect(0xb0, 64, 0);
    smk37_control_event(SMK37_BUTTON, SMK37_PLAY, 1); expect(0xbf, 36, 127);
    smk37_control_event(SMK37_BUTTON, SMK37_PLAY, 0); expect(0xbf, 36, 0);

    /* A busy port delays messages without losing or reordering them. */
    busy = 1;
    key(12, 1); key(12, 0);
    nothing();
    busy = 0;
    run(20);
    expect(0x90, 60, 1); expect(0x80, 60, 0); nothing();
    key(1, 60);
    smk37_controls_panic();
    expect(0x90, 49, 60); expect(0x80, 49, 0); nothing();
    frame(dir, "idle");

    /* Am7 held, then let go: the name survives the release, then clears. */
    key(9, 90); key(12, 90); key(16, 90); key(19, 90);
    run(100);
    frame(dir, "chord");
    sent_count = 0;

    /* The MPC view, with and without a chord. */
    sysex(1, "\x01\x00\x7f\x50\x10\x00" "Drum 001", 14);
    sysex(2, "\x00" "Cutoff" "\x00" "64 %", 12);
    sysex(3, "-6.0 dB\x00" "Classic 808 Kit", 23);
    sysex(4, "\x0b\x30\x09", 3);
    /* Pad colours from the MPC replace the bank colours, in every bank. */
    assert(smk37_pad_color(0, 0) == 0x040804);
    char pads[50] = {127, MPC_MODE_CLIPS, 0x7f, 0x40, 0x02};
    sysex(5, pads, sizeof pads);
    run(100);
    assert(smk37_pad_color(0, 0) == 0x3f2001 && smk37_pad_color(1, 0) == 0);
    assert(smk37_pad_color(0, 1) == 0x303030 && mpc_state()->pad_mode == MPC_MODE_CLIPS);
    /* SHIFT with OCT is left to the MPC (previous / next track). */
    smk37_control_event(SMK37_BUTTON, SMK37_SHIFT, 1);
    tap(SMK37_OCT_UP);
    assert(smk37_octave() == 0);
    smk37_control_event(SMK37_BUTTON, SMK37_SHIFT, 0);
    sent_count = 0;
    frame(dir, "mpc-chord");
    assert(leds[12] == 0 || leds[12] == 1);
    key(9, 0); run(20); key(12, 0); run(20); key(16, 0); run(20); key(19, 0);
    run(2000);
    sysex(0, "", 0);
    run(100);
    frame(dir, "mpc");
    sysex(127, "", 0);
    run(100);
    assert(smk37_pad_color(0, 0) == 0x040804);
    frame(dir, "after");
    puts("controller: all checks passed");
    return 0;
}
