/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * SMK-37 as a MIDI controller: panel events in, MIDI out. The built-in
 * instrument is left silent. MIDI map: docs/controller-midi.md. */
#include "smk37_controls.h"
#include "mpc.h"
#include <string.h>

/* PAD/STEP walks the pages: A, control, B, C, D. The second press after power
 * on reaches the control page, as the second bank does on the stock keyboard. */
enum { KEYS = 37, PADS = 16, BANKS = 4, PAGES = BANKS + 1, TRANSPORT_PAGE = 1, OCTAVES = 3, QUEUE = 128 };
/* First pad id of the row with the transport symbols printed under it. */
enum { TRANSPORT_FIRST = 0 };
/* Zero based MIDI channels. */
enum { CH_KEYS = 0, CH_PADS = 9, CH_BUTTONS = 15 };
enum { CC_MOD = 1, CC_FADER = 20, CC_BUTTON = 20, CC_SUSTAIN = 64, CC_ENCODER = 70, CC_TRANSPORT = 40, PAD_NOTE = 36 };

static uint8_t key_note[KEYS], pad_note[PADS];
static uint8_t octave_step, pad_page, transport_down, fader_bank, pedal_down, fader_seen, wheel_seen;
static uint8_t wheel_value[2];
static uint32_t buttons_down;
static unsigned presses, last_kind, last_id, last_revision;
static int last_value;

static struct { uint8_t bytes[3], length, ports; } queue[QUEUE];
static unsigned head, tail;

void smk37_midi_flush(void)
{
    while (tail != head) {
        unsigned ready = fm1_midi_ready_ports();
        queue[tail].ports &= (uint8_t)ready;
        for (unsigned port = 0; port < 3; ++port)
            if ((queue[tail].ports & (1U << port)) &&
                fm1_midi_send_port(port, queue[tail].bytes, queue[tail].length) != -2)
                queue[tail].ports &= (uint8_t)~(1U << port);
        if (queue[tail].ports) return; /* A busy port keeps the message order. */
        tail = (tail + 1U) % QUEUE;
    }
}

static void send(unsigned status, unsigned a, unsigned b)
{
    unsigned next = (head + 1U) % QUEUE;
    if (next != tail) {
        queue[head].bytes[0] = (uint8_t)status;
        queue[head].bytes[1] = (uint8_t)(a & 127U);
        queue[head].bytes[2] = (uint8_t)(b & 127U);
        queue[head].length = (status & 0xf0U) == 0xd0U ? 2 : 3;
        queue[head].ports = (uint8_t)fm1_midi_ready_ports();
        head = next;
    }
    smk37_midi_flush();
}

static void note_last(unsigned kind, unsigned id, int value)
{
    last_kind = kind;
    last_id = id;
    last_value = value;
    ++last_revision;
}

/* The note sent at press time is released, whatever the octave or bank is now. */
static void release(uint8_t *held, unsigned channel)
{
    if (*held < 128) send(0x80U | channel, *held, 0);
    *held = 255;
}

static void press(uint8_t *held, unsigned channel, unsigned note, int velocity)
{
    release(held, channel);
    if (velocity <= 0 || note > 127) return;
    send(0x90U | channel, note, velocity > 127 ? 127U : (unsigned)velocity);
    *held = (uint8_t)note;
}

static void button(unsigned id, int down)
{
    uint32_t bit = 1UL << id;
    if (!!(buttons_down & bit) == !!down) return;
    if (down) buttons_down |= bit;
    else buttons_down &= ~bit;
    send(0xb0U | CH_BUTTONS, CC_BUTTON + id, down ? 127 : 0);
    if (!down) return;
    if ((id == SMK37_OCT_DOWN || id == SMK37_OCT_UP) && !(buttons_down & (1UL << SMK37_SHIFT))) {
        if ((buttons_down & (1UL << SMK37_OCT_DOWN)) && (buttons_down & (1UL << SMK37_OCT_UP)))
            octave_step = OCTAVES;
        else if (id == SMK37_OCT_DOWN && octave_step > 0) --octave_step;
        else if (id == SMK37_OCT_UP && octave_step < 2 * OCTAVES) ++octave_step;
    } else if (id == SMK37_PAD_BANK) {
        pad_page = (uint8_t)((pad_page + (buttons_down & (1UL << SMK37_SHIFT) ? PAGES - 1 : 1)) % PAGES);
    } else if (id == SMK37_FADER_BANK) {
        fader_bank ^= 1;
    }
    note_last(SMK37_LAST_BUTTON, id, 127);
}

/* Returns 1 when the pad belongs to the control page. A release follows the
 * press it belongs to, even after the page has changed. */
static int transport(unsigned id, int value)
{
    unsigned at = id - TRANSPORT_FIRST, bit = at < SMK37_TRANSPORTS ? 1U << at : 0;
    if (transport_down & bit) {
        if (value <= 0) {
            transport_down &= (uint8_t)~bit;
            send(0xb0U | CH_BUTTONS, CC_TRANSPORT + at, 0);
        }
        return 1;
    }
    if (pad_page != TRANSPORT_PAGE) return 0;
    if (bit && value > 0) {
        transport_down |= (uint8_t)bit;
        send(0xb0U | CH_BUTTONS, CC_TRANSPORT + at, 127);
        note_last(SMK37_LAST_TRANSPORT, at, 127);
    }
    return 1;
}

static void wheel(unsigned which, int value)
{
    value = value < 0 ? 0 : value > 127 ? 127 : value;
    unsigned first = !(wheel_seen & (1U << which));
    wheel_seen |= (uint8_t)(1U << which);
    if (wheel_value[which] == value) return;
    wheel_value[which] = (uint8_t)value;
    if (first) return; /* Resting position at power on. */
    if (which) {
        send(0xb0U | CH_KEYS, CC_MOD, (unsigned)value);
    } else {
        unsigned bend = value == 127 ? 16383U : (unsigned)value << 7;
        send(0xe0U | CH_KEYS, bend & 127U, bend >> 7);
    }
    note_last(SMK37_LAST_WHEEL, which, value);
}

static void fader(unsigned id, int value)
{
    static uint8_t position[4];
    value = value < 0 ? 0 : value > 127 ? 127 : value;
    unsigned first = !(fader_seen & (1U << id));
    fader_seen |= (uint8_t)(1U << id);
    if (!first && position[id] == value) return;
    position[id] = (uint8_t)value;
    if (first) return; /* Do not change levels just by powering on. */
    send(0xb0U | CH_KEYS, CC_FADER + 4U * fader_bank + id, (unsigned)value);
    note_last(SMK37_LAST_FADER, 4U * fader_bank + id, value);
}

void smk37_control_event(unsigned kind, unsigned id, int value)
{
    if (kind == SMK37_KEY && id < KEYS) {
        if (value > 0) ++presses;
        press(&key_note[id], CH_KEYS, 48U + id + 12U * octave_step - 12U * OCTAVES, value);
    } else if (kind == SMK37_PAD && id < PADS) {
        /* A note that is already sounding is released first. */
        if (pad_note[id] < 128 && value <= 0) release(&pad_note[id], CH_PADS);
        else if (!transport(id, value)) {
            unsigned bank = smk37_pad_bank();
            press(&pad_note[id], CH_PADS, PAD_NOTE + PADS * bank + id, value);
            if (value > 0) note_last(SMK37_LAST_PAD, PADS * bank + id, value);
        }
    } else if (kind == SMK37_PRESSURE && id < PADS) {
        if (pad_note[id] < 128)
            send(0xa0U | CH_PADS, pad_note[id], value < 0 ? 0U : value > 127 ? 127U : (unsigned)value);
    } else if (kind == SMK37_ENCODER && id < 8 && value) {
        /* Relative, two's complement: 1..63 clockwise, 127..65 back. */
        int step = value > 63 ? 63 : value < -63 ? -63 : value;
        send(0xb0U | CH_KEYS, CC_ENCODER + id, (unsigned)step & 127U);
        note_last(SMK37_LAST_KNOB, id, step);
    } else if (kind == SMK37_FADER && id < 4) {
        fader(id, value);
    } else if (kind == SMK37_FADER && id < 6) {
        wheel(id - 4, value);
    } else if (kind == SMK37_PEDAL) {
        unsigned down = value >= 64;
        if (down != pedal_down) {
            pedal_down = (uint8_t)down;
            send(0xb0U | CH_KEYS, CC_SUSTAIN, down ? 127 : 0);
            note_last(SMK37_LAST_PEDAL, 0, (int)down);
        }
    } else if (kind == SMK37_BUTTON && id < SMK37_BUTTONS) {
        button(id, value);
    }
}

/* Lost scanner events could leave notes hanging: release everything. */
void smk37_controls_panic(void)
{
    for (unsigned i = 0; i < KEYS; ++i) release(&key_note[i], CH_KEYS);
    for (unsigned i = 0; i < PADS; ++i) release(&pad_note[i], CH_PADS);
    for (unsigned at = 0; at < SMK37_TRANSPORTS; ++at)
        if (transport_down & (1U << at)) send(0xb0U | CH_BUTTONS, CC_TRANSPORT + at, 0);
    transport_down = 0;
    if (pedal_down) send(0xb0U | CH_KEYS, CC_SUSTAIN, 0);
    pedal_down = 0;
    buttons_down = 0;
}

void smk37_controls_reset(void)
{
    memset(key_note, 255, sizeof key_note);
    memset(pad_note, 255, sizeof pad_note);
    octave_step = OCTAVES;
    pad_page = transport_down = fader_bank = pedal_down = fader_seen = wheel_seen = 0;
    wheel_value[0] = 64;
    wheel_value[1] = 0;
    buttons_down = 0;
    presses = last_kind = last_id = last_revision = 0;
    last_value = 0;
    head = tail = 0;
}

/* The built-in instrument's panel is no longer driven. */
void smk37_controls_snapshot(struct fm1_controls *out)
{
    memset(out, 0, sizeof *out);
    out->knob = 1023;
}

unsigned smk37_held_notes(uint8_t notes[37])
{
    unsigned count = 0;
    for (unsigned i = 0; i < KEYS; ++i)
        if (key_note[i] < 128) notes[count++] = key_note[i];
    return count;
}
unsigned smk37_note_presses(void) { return presses; }
int smk37_octave(void) { return (int)octave_step - OCTAVES; }
unsigned smk37_pad_bank(void) { return pad_page > TRANSPORT_PAGE ? pad_page - 1U : 0; }
unsigned smk37_pad_transport(void) { return pad_page == TRANSPORT_PAGE; }
unsigned smk37_pads_down(void)
{
    unsigned bits = (unsigned)transport_down << TRANSPORT_FIRST;
    for (unsigned i = 0; i < PADS; ++i)
        if (pad_note[i] < 128) bits |= 1U << i;
    return bits;
}
unsigned smk37_last(unsigned *id, int *value, unsigned *revision)
{
    *id = last_id;
    *value = last_value;
    *revision = last_revision;
    return last_kind;
}

unsigned smk37_fader_bank(void) { return fader_bank; }
unsigned smk37_pad_steps(void) { return pad_page != 0; }
unsigned smk37_pad_focus(void) { return 0; }
unsigned smk37_screen_pad_key(unsigned pad) { return pad; }
/* The MPC's colours while its profile runs, bank colours otherwise. */
uint32_t smk37_pad_color(unsigned pad, unsigned lit)
{
    static const uint32_t idle[BANKS] = {0x040804, 0x040410, 0x100804, 0x100410};
    static const uint32_t hit[BANKS] = {0x183010, 0x101838, 0x382008, 0x381038};
    unsigned bank = smk37_pad_bank();
    if (pad_page == TRANSPORT_PAGE) {
        static const uint32_t colors[SMK37_TRANSPORTS] = {
            0x103800, 0x301800, 0x380000, 0x101018, 0x101018, 0x302800, 0x302800, 0x002830};
        unsigned at = pad - TRANSPORT_FIRST;
        if (at >= SMK37_TRANSPORTS) return 0;
        return lit ? 0x383838U : colors[at];
    }
    if (mpc_active()) {
        const uint8_t *c = mpc_state()->pad_rgb[bank][pad & 15U];
        return lit ? 0x303030U : ((uint32_t)(c[0] >> 1) << 16) | ((uint32_t)(c[1] >> 1) << 8) | (c[2] >> 1);
    }
    return lit ? hit[bank] : idle[bank];
}

/* Hooks the SDK and the routing code expect from the panel. */
void groove_midi_panel_reset(void) {}
void groove_midi_panel_track_reset(unsigned track) { (void)track; }
