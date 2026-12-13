/* Runs the controller and its screen on a computer with a stand-in SDK.
 * cc -DFM1_HOST_TEST -Iapp -Isdk/include -Wall -Wextra -Werror \
 *    app/screen.c app/smk37_controls.c app/arp.c app/chord.c app/mpc.c tests/controller_test.c
 * With an argument, writes screen frames (RGB565) to that directory. */
#include "fm1.h"
#include "arp.h"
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
static unsigned sent_count, busy, leds[41], lamps, bluetooth = 99;

uint32_t fm1_millis(void) { return now; }
void fm1_control_request(void) {}
void fm1_controls_init(void) {}
void fm1_controls_read(struct fm1_controls *out) { smk37_controls_snapshot(out); }
void fm1_led_set(unsigned key, int on) { assert(key < 41); leds[key] = (unsigned)on; }
void fm1_screen_init(void) {}
void smk37_led(unsigned id, unsigned on) { assert(id < 18); lamps = on ? lamps | (1U << id) : lamps & ~(1U << id); }
int fm1_bluetooth_configure(unsigned features) { bluetooth = features; return 0; }
static unsigned slow, sending; /* a band in flight, in milliseconds */
int fm1_screen_pending(void)
{
    if (!sending) return 0;
    --sending; ++now;
    return 1;
}
int fm1_screen_submit(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t *p, size_t n)
{
    assert(x == 0 && w == 240 && y + h <= 240 && n >= (size_t)w * h);
    memcpy(screen + y * 240, p, w * h * 2);
    sending = slow;
    return 0;
}
static unsigned ports = 1U << FM1_MIDI_USB, ble_count;
unsigned fm1_midi_ready_ports(void) { return ports; }
int fm1_midi_send_port(unsigned port, const uint8_t *m, size_t n)
{
    if (port == FM1_MIDI_BLE) { ++ble_count; return 0; }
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
static void hold(unsigned button) { smk37_control_event(SMK37_BUTTON, button, 1); sent_count = 0; }
static void let(unsigned button) { smk37_control_event(SMK37_BUTTON, button, 0); sent_count = 0; }
static void tap(unsigned button) { hold(button); let(button); }
/* The scan id of the pad in MPC order. */
#define PAD(n) ((unsigned)(n) ^ 8U)
static void pad_bank(void)
{
    hold(SMK37_KNOB_BANK); hold(SMK37_FADER_BANK);
    let(SMK37_KNOB_BANK); let(SMK37_FADER_BANK);
}
static void strike(unsigned id) { key(id, 90); key(id, 0); }
static void modified(unsigned button, unsigned id) { hold(button); strike(id); let(button); nothing(); }
static const char *status(void) { unsigned r; return smk37_status(&r); }
/* Count note-ons sent while time passes; notes receives the first eight. */
static unsigned play(unsigned ms, uint8_t notes[8])
{
    unsigned count = 0;
    for (unsigned t = 0; t < ms; t += 5) {
        now += 5;
        groove_screen_control();
        for (unsigned i = 0; i < sent_count; ++i)
            if ((sent[i][0] & 0xf0) == 0x90) {
                if (count < 8) notes[count] = sent[i][1];
                ++count;
            }
        sent_count = 0;
    }
    return count;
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
    uint8_t notes[8];
    groove_screen_init();
    run(100);
    nothing();
    frame(dir, "boot");
    assert(lamps == 1U << SMK37_BT);

    /* Keys: note 48 is the lowest; a release matches its press after OCT. */
    key(0, 100); expect(0x90, 48, 100);
    tap(SMK37_OCT_UP);
    key(0, 0); expect(0x80, 48, 0);
    key(0, 90); expect(0x90, 60, 90); key(0, 0); expect(0x80, 60, 0);
    tap(SMK37_OCT_DOWN);
    for (unsigned i = 0; i < 6; ++i) tap(SMK37_OCT_DOWN);
    assert(smk37_octave() == -3);
    hold(SMK37_OCT_DOWN); hold(SMK37_OCT_UP);
    assert(smk37_octave() == 0);
    let(SMK37_OCT_DOWN); let(SMK37_OCT_UP);

    /* Pads: channel 10, pressure; PAD BANK is both bank buttons together. */
    smk37_control_event(SMK37_PAD, PAD(2), 80); expect(0x99, 38, 80);
    smk37_control_event(SMK37_PRESSURE, PAD(2), 55); expect(0xa9, 38, 55);
    run(50);
    assert(leds[14 + PAD(2)]); /* lit by scan id */
    tap(SMK37_PLAY); /* PATCH: the control page; nothing goes to the host */
    nothing();
    assert(smk37_pad_transport() && !(smk37_button_leds() & 3));
    smk37_control_event(SMK37_PAD, PAD(2), 0); expect(0x89, 38, 0);
    for (unsigned id = 0; id < SMK37_TRANSPORTS; ++id) {
        smk37_control_event(SMK37_PAD, PAD(id), 100);
        expect(0xbf, 40 + id, 127);
        smk37_control_event(SMK37_PRESSURE, PAD(id), 90); nothing();
        smk37_control_event(SMK37_PAD, PAD(id), 0); expect(0xbf, 40 + id, 0);
    }
    assert(smk37_pad_color(PAD(SMK37_T_PLAY), 0) == 0x103800 && smk37_pad_color(PAD(SMK37_T_REC), 0) == 0x380000);
    run(50); frame(dir, "control");
    /* GLOBE + pad 1 and 2: FULL LEVEL and 16 LEVELS. */
    hold(SMK37_GLOBE);
    smk37_control_event(SMK37_PAD, PAD(0), 90); smk37_control_event(SMK37_PAD, PAD(0), 0);
    smk37_control_event(SMK37_PAD, PAD(1), 90); smk37_control_event(SMK37_PAD, PAD(1), 0);
    let(SMK37_GLOBE); sent_count = 0;
    pad_bank(); /* bank B */
    assert(smk37_pad_bank() == 1);
    smk37_control_event(SMK37_PAD, PAD(3), 40); expect(0x99, 38, 31); /* 16 levels of the last pad */
    smk37_control_event(SMK37_PAD, PAD(3), 0); expect(0x89, 38, 0);
    for (unsigned i = 0; i < 4; ++i) pad_bank(); /* all four banks, no control page */
    assert(smk37_pad_bank() == 1 && !smk37_pad_transport());
    tap(SMK37_PLAY);
    assert(smk37_pad_transport() && (smk37_button_leds() & (1U << SMK37_PLAY)));
    tap(SMK37_SEQ); /* leaves the control page for the SEQ pad modes */
    assert(!smk37_pad_transport() && smk37_pad_bank() == 1);
    tap(SMK37_PLAY); /* back to it */
    assert(smk37_pad_transport()); sent_count = 0;
    hold(SMK37_GLOBE);
    smk37_control_event(SMK37_PAD, PAD(1), 90); smk37_control_event(SMK37_PAD, PAD(1), 0);
    let(SMK37_GLOBE); sent_count = 0;
    tap(SMK37_PLAY); sent_count = 0; /* and off again, to bank B */
    smk37_control_event(SMK37_PAD, PAD(0), 20); expect(0x99, 52, 127); /* full level */
    smk37_control_event(SMK37_PAD, PAD(0), 0); expect(0x89, 52, 0);
    for (unsigned i = 0; i < 3; ++i) pad_bank();
    assert(smk37_pad_bank() == 0 && !smk37_pad_transport());

    /* Encoders: two banks by KNOB BANK; faders by FADER BANK. */
    smk37_control_event(SMK37_ENCODER, 0, 2); expect(0xb0, 70, 2);
    tap(SMK37_KNOB_BANK);
    smk37_control_event(SMK37_ENCODER, 7, -1); expect(0xb0, 85, 127);
    tap(SMK37_KNOB_BANK);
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
    /* FX undo, SEQ PLAY play/stop, SEQ REC record; GLOBE gives the second. */
    static const struct { unsigned button, plain, globe; } roles[] = {
        {SMK37_REC, 47, 55}, {SMK37_SEQ_PLAY, 48, 40}, {SMK37_SEQ_REC, 50, 42}};
    for (unsigned i = 0; i < 3; ++i) {
        smk37_control_event(SMK37_BUTTON, roles[i].button, 1); expect(0xbf, roles[i].plain, 127);
        smk37_control_event(SMK37_BUTTON, roles[i].button, 0); expect(0xbf, roles[i].plain, 0);
        hold(SMK37_GLOBE);
        smk37_control_event(SMK37_BUTTON, roles[i].button, 1); expect(0xbf, roles[i].globe, 127);
        let(SMK37_GLOBE);
        smk37_control_event(SMK37_BUTTON, roles[i].button, 0); expect(0xbf, roles[i].globe, 0);
    }
    /* SEQ from the control page only returns; the next press changes mode. */
    tap(SMK37_PLAY); nothing();
    smk37_control_event(SMK37_BUTTON, SMK37_SEQ, 1); nothing(); assert(!smk37_pad_transport());
    smk37_control_event(SMK37_BUTTON, SMK37_SEQ, 0); sent_count = 0;
    smk37_control_event(SMK37_BUTTON, SMK37_SEQ, 1); expect(0xbf, 35, 127);
    smk37_control_event(SMK37_BUTTON, SMK37_SEQ, 0); expect(0xbf, 35, 0);
    /* With the MPC there, picking a pad bank asks it for the ordinary pads. */
    sysex(0, "", 0); run(50); sent_count = 0;
    for (unsigned turn = 0; turn < 4; ++turn) { /* all four, so the bank ends where it was */
        smk37_control_event(SMK37_BUTTON, SMK37_KNOB_BANK, 1);
        sent_count = 0;
        smk37_control_event(SMK37_BUTTON, SMK37_FADER_BANK, 1);
        assert(sent_count == 2 && sent[1][1] == 68 && sent[1][2] == 127);
        smk37_control_event(SMK37_BUTTON, SMK37_FADER_BANK, 0);
        smk37_control_event(SMK37_BUTTON, SMK37_KNOB_BANK, 0);
        sent_count = 0;
    }
    sysex(MPC_BYE, "", 0); run(50); sent_count = 0;
    hold(SMK37_GLOBE); key(16, 90); expect(0xbf, 60, 127); key(16, 0);
    key(23, 90); expect(0xbf, 67, 127); key(23, 0); nothing(); let(SMK37_GLOBE);
    tap(SMK37_BT); assert(bluetooth == 0 && !strcmp(status(), "BLUETOOTH OFF"));
    tap(SMK37_BT); assert(bluetooth == 3);

    { /* A slow screen never mixes two chords: the first is finished first. */
        static uint16_t first[240 * 240];
        run(3000);
        key(0, 80); key(4, 80); key(7, 80); run(400);
        memcpy(first, screen, sizeof first);
        key(0, 0); key(4, 0); key(7, 0); run(3000);
        slow = 6;
        key(0, 80); key(4, 80); key(7, 80); run(10);
        key(0, 0); key(4, 0); key(7, 0);
        key(2, 80); key(5, 80); key(9, 80);
        unsigned whole = 0;
        for (unsigned i = 0; i < 40; ++i) {
            run(10);
            whole |= !memcmp(screen + 29 * 240, first + 29 * 240, 167 * 240 * 2);
        }
        assert(whole);
        slow = 0; sending = 0;
        key(2, 0); key(5, 0); key(9, 0); run(3000);
        sent_count = 0;
    }

    /* A busy port delays messages without losing or reordering them. */
    busy = 1;
    key(12, 1); key(12, 0);
    nothing();
    busy = 0;
    run(20);
    expect(0x90, 60, 1); expect(0x80, 60, 0); nothing();

    /* USB that nobody reads does not hold back Bluetooth, even for long. */
    ports |= 1U << FM1_MIDI_BLE;
    busy = 1;
    ble_count = 0;
    for (unsigned i = 0; i < 300; ++i) { key(12, 1); key(12, 0); }
    assert(ble_count == 600);
    nothing();
    busy = 0;
    run(20);
    sent_count = 0;

    /* While the MPC talks over the cable, nothing goes out by Bluetooth. */
    mpc_cable_heard(); run(50);
    ble_count = 0; key(12, 1); key(12, 0); assert(!ble_count && sent_count == 2);
    run(MPC_CABLE_MS + 100); sent_count = 0;
    ble_count = 0; key(12, 1); key(12, 0); assert(ble_count == 2);
    ports = 1U << FM1_MIDI_USB;
    sent_count = 0;

    /* SCALE: keys snap to C major; a pad picks the scale, GLOBE the root. */
    tap(SMK37_SCALE);
    key(13, 60); expect(0x90, 60, 60); key(13, 0); expect(0x80, 60, 0); /* C# to C */
    modified(SMK37_GLOBE, 26); /* root D */
    key(12, 60); expect(0x90, 59, 60); key(12, 0); expect(0x80, 59, 0); /* C to B */
    modified(SMK37_GLOBE, 24);
    hold(SMK37_SCALE); smk37_control_event(SMK37_PAD, PAD(1), 90); smk37_control_event(SMK37_PAD, PAD(1), 0); let(SMK37_SCALE);
    assert(!strcmp(status(), "SCALE MINOR"));

    /* CHORD: triad of the scale, then a memorised shape. */
    tap(SMK37_CHORD);
    key(12, 70); expect(0x90, 60, 70); expect(0x90, 63, 70); expect(0x90, 67, 70);
    run(100); frame(dir, "chord");
    key(12, 0); expect(0x80, 60, 0); expect(0x80, 63, 0); expect(0x80, 67, 0);
    tap(SMK37_SCALE);
    hold(SMK37_CHORD);
    key(12, 80); key(16, 80); key(19, 80); key(23, 80);
    key(12, 0); key(16, 0); key(19, 0); key(23, 0);
    let(SMK37_CHORD);
    assert(!strcmp(status(), "CHORD SAVED"));
    key(14, 70);
    expect(0x90, 62, 70); expect(0x90, 66, 70); expect(0x90, 69, 70); expect(0x90, 73, 70);
    /* Two chords sharing notes: the shared note ends with the last key. */
    key(21, 70); sent_count = 0;
    key(14, 0); expect(0x80, 62, 0); expect(0x80, 66, 0); nothing();
    key(21, 0); sent_count = 0;
    tap(SMK37_CHORD);
    key(0, 1); expect(0x90, 48, 1); key(0, 0); expect(0x80, 48, 0); nothing();

    /* ARP: up through two octaves at 120 BPM sixteenths (125 ms a step). */
    tap(SMK37_ARP);
    modified(SMK37_ARP, 7); /* two octaves */
    assert(!strcmp(status(), "ARP OCTAVES 2"));
    key(16, 90); key(12, 90);
    unsigned count = play(990, notes);
    assert(count == 8 && notes[0] == 60 && notes[1] == 64 && notes[2] == 72 && notes[3] == 76 && notes[4] == 60);
    frame(dir, "arp");
    key(16, 0); key(12, 0); sent_count = 0;
    assert(play(500, notes) == 0);
    modified(SMK37_ARP, 1);  /* down */
    modified(SMK37_ARP, 8);  /* latch */
    modified(SMK37_ARP, 26); /* 1/8 */
    key(12, 90); key(16, 90); key(12, 0); key(16, 0);
    count = play(990, notes);
    assert(count == 4 && notes[0] == 76 && notes[1] == 72 && notes[2] == 64 && notes[3] == 60);
    key(19, 90); key(19, 0); /* a new press replaces the latched notes */
    count = play(500, notes);
    assert(count == 2 && notes[0] == 79 && notes[1] == 67);
    modified(SMK37_ARP, 8);
    assert(play(500, notes) == 0);
    /* SYNC follows incoming MIDI clock: 1/8 is 12 ticks. */
    modified(SMK37_ARP, 16);
    key(12, 90); sent_count = 0;
    count = 0;
    for (unsigned t = 0; t < 48; ++t) { arp_midi_clock(); count += play(20, notes); }
    assert(count == 4);
    key(12, 0); sent_count = 0;
    tap(SMK37_ARP);
    modified(SMK37_GLOBE, 36); /* reset */

    /* NOTE REPEAT retriggers a held pad at the arp rate. */
    tap(SMK37_NOTE_REPEAT);
    smk37_control_event(SMK37_PAD, PAD(0), 99); sent_count = 0;
    count = play(990, notes);
    assert(count == 8 && notes[0] == 36);
    smk37_control_event(SMK37_PAD, PAD(0), 0); expect(0x89, 36, 0);
    assert(play(300, notes) == 0);
    tap(SMK37_NOTE_REPEAT);

    /* GLOBE + key sets the channel of the keys. */
    modified(SMK37_GLOBE, 2);
    key(0, 50); expect(0x92, 48, 50); key(0, 0); expect(0x82, 48, 0);
    modified(SMK37_GLOBE, 0);
    key(1, 60);
    smk37_controls_panic();
    expect(0x90, 49, 60); expect(0x80, 49, 0); nothing();
    run(2100);
    frame(dir, "idle");

    /* The MPC view; pad colours replace the bank colours. */
    key(9, 90); key(12, 90); key(16, 90); key(19, 90);
    sysex(1, "\x01\x00\x7f\x50\x10\x00" "Drum 001", 14);
    sysex(2, "\x00" "Cutoff" "\x00" "64 %", 12);
    sysex(3, "-6.0 dB\x00" "Classic 808 Kit", 23);
    sysex(4, "\x0b\x30\x09", 3);
    assert(smk37_pad_color(PAD(0), 0) == 0x040804);
    char pads[50] = {127, MPC_MODE_CLIPS, 0x7f, 0x40, 0x02};
    sysex(5, pads, sizeof pads);
    run(100);
    assert(smk37_pad_color(PAD(0), 0) == 0x3f2001 && smk37_pad_color(PAD(1), 0) == 0);
    assert(smk37_pad_color(PAD(0), 1) == 0x303030 && mpc_state()->pad_mode == MPC_MODE_CLIPS);
    assert(!(lamps & (1U << SMK37_PLAY)) && (lamps & (1U << SMK37_SEQ_REC)));
    frame(dir, "mpc-chord");
    key(9, 0); key(12, 0); key(16, 0); key(19, 0);
    run(2100);
    sysex(0, "", 0);
    run(100);
    frame(dir, "mpc");
    { /* A pad mode other than the MPC pads is a banner on the keyboard. */
        static uint8_t message[50];
        static const uint16_t colors[] = {0x07ff, 0xffe0, 0xf800, 0x2b5f, 0x07e0, 0xef5d};
        static const char *const names[] = {"mode-clips", "mode-mute", "mode-arm", "mode-solo", "mode-stop", "mode-scenes"};
        for (unsigned mode = MPC_MODE_CLIPS; mode < MPC_MODES; ++mode) {
            message[0] = 127;
            message[1] = (uint8_t)mode;
            sysex(MPC_PADS, (const char *)message, sizeof message);
            run(2500);
            assert(screen[156 * 240 + 2] == colors[mode - 1]);
            frame(dir, names[mode - 1]);
        }
        message[1] = MPC_MODE_PADS;
        sysex(MPC_PADS, (const char *)message, sizeof message);
        run(100);
        assert(screen[156 * 240 + 2] != 0x07e0);
    }
    { /* PARA: the knob help screen; nothing goes to the host. */
        static const char *const names[8] = {"Filter Cutoff", "Resonance", "Attack", "Decay", "Sustain", "Release", "Pan", ""};
        for (unsigned i = 0; i < 8; ++i) {
            char message[24] = {(char)i, (char)(i * 18), names[i][0] != 0};
            memcpy(message + 3, names[i], strlen(names[i]));
            sysex(MPC_KNOB, message, 3 + (unsigned)strlen(names[i]));
            run(20);
        }
        tap(SMK37_STOP); nothing();
        assert(smk37_help() && (smk37_button_leds() & (1U << SMK37_STOP)));
        sysex(MPC_PING, "", 0);
        run(200);
        assert(!strcmp(mpc_state()->knob[0].name, "Filter Cutoff") && mpc_state()->knob[6].position == 108);
        frame(dir, "help");
        tap(SMK37_STOP); nothing();
        assert(!smk37_help());
        sysex(MPC_PING, "", 0);
        run(200);
    }
    /* A notice takes the parameter panel for five seconds; the rest stays. */
    {
        static uint16_t before[240 * 240];
        memcpy(before, screen, sizeof before);
        sysex(MPC_NOTICE, "\x02" "TRACK 1\0MUTE ON", 16);
        run(100);
        assert(memcmp(screen + 62 * 240, before + 62 * 240, 90 * 240 * 2));
        assert(!memcmp(screen, before, 62 * 240 * 2) && !memcmp(screen + 152 * 240, before + 152 * 240, 88 * 240 * 2));
        frame(dir, "notice");
        run(2500);
        sysex(MPC_PING, "", 0);
        run(2600);
        assert(!memcmp(screen + 62 * 240, before + 62 * 240, 90 * 240 * 2) && mpc_active());
        /* A knob turn gives the panel back at once. */
        sysex(MPC_NOTICE, "\x00" "LOOP\0ON", 8);
        run(100);
        smk37_control_event(SMK37_ENCODER, 0, 1);
        run(100);
        assert(!memcmp(screen + 62 * 240, before + 62 * 240, 90 * 240 * 2));
        sent_count = 0;
    }
    sysex(127, "", 0);
    run(100);
    assert(smk37_pad_color(PAD(0), 0) == 0x040804);
    /* SYNC (on after power on): Time Correct sets the step, the RATE keys do not. */
    assert(arp.sync);
    arp.rate = 0;
    sysex(4, "\x00\x00\x0a\x08", 4); run(20); /* 1/8T */
    assert(arp_rate_locked() && arp_step_rate() == 3 && arp.rate == 0);
    modified(SMK37_ARP, 30); /* RATE 1/32 key */
    assert(arp_step_rate() == 3 && arp.rate == 0);
    sysex(4, "\x00\x00\x0a\x0c", 4); run(20); /* 1/8 */
    assert(arp_step_rate() == 2);
    sysex(4, "\x00\x00\x0a\x30", 4); run(20); /* 1/2 has no rate: keep 1/8 */
    assert(arp_step_rate() == 2);
    /* SYNC off: the keyboard's own rate, whatever the MPC says. */
    modified(SMK37_ARP, 16);
    assert(!arp.sync && !arp_rate_locked() && arp_step_rate() == 0);
    modified(SMK37_ARP, 30);
    assert(arp.rate == 6 && arp_step_rate() == 6);
    modified(SMK37_ARP, 16);
    assert(arp_step_rate() == 2);
    sysex(4, "\x00\x00\x0a\x00", 4); run(20); /* Time Correct off */
    assert(!arp_rate_locked() && arp_step_rate() == 6);
    sysex(127, "", 0); run(20);
    sent_count = 0;
    puts("controller: all checks passed");
    return 0;
}
