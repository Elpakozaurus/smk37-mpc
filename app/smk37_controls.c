/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * SMK-37 as a MIDI controller: panel events in, MIDI out. The built-in
 * instrument is left silent. Controls: docs/controller-midi.md. */
#include "smk37_controls.h"
#include "arp.h"
#include "chord.h"
#include "mpc.h"
#include <string.h>

enum { KEYS = 37, PADS = 16, BANKS = 4, OCTAVES = 3, QUEUE = 256, PORTS = 3, VOICES = 6 };
/* PAD BANK walks the pages: A, control, B, C, D. */
/* Zero based MIDI channels. */
enum { CH_PADS = 9, CH_BUTTONS = 15 };
enum { CC_MOD = 1, CC_FADER = 20, CC_BUTTON = 20, CC_CONTROL = 40, CC_TRACK = 60, CC_TO_PADS = 68, CC_SUSTAIN = 64,
       CC_ENCODER = 70, PAD_NOTE = 36, KEY_LOW = 48 };
#define BIT_OF(x) (1UL << (x))

/* What each held key started, so the release matches whatever changed since. */
static struct { uint8_t count, channel, arpeggiated, notes[VOICES]; } key[KEYS];
static uint8_t pad_note[PADS], sounding[16][128];
static uint8_t help_page, octave_step, pad_page, control_page, knob_bank, fader_bank, key_channel;
static uint8_t arp_on, repeat_on, chord_on, scale_on, full_level, levels_on, bt_on;
static uint8_t scale_root, scale_type, levels_note, pedal_down, fader_seen, wheel_seen;
static uint8_t wheel_value[2], shape[VOICES], shape_size, chord_keys[VOICES], chord_count;
static uint8_t repeat_velocity[PADS];
static uint16_t control_down;
static uint32_t buttons_down, buttons_used, tap_at, now_ms;
static unsigned presses, status_revision, turns;
static char status[24];

static struct { uint8_t bytes[3], length, ports; } queue[QUEUE];
static unsigned head, tail[PORTS];

static const uint16_t scales[] = {0xab5 /* major */, 0x5ad /* minor */, 0x9ad /* harmonic */,
    0x6ad /* dorian */, 0x6b5 /* mixolydian */, 0x295 /* pentatonic */, 0x4a9 /* minor penta */,
    0x4e9 /* blues */};
static const char *const scale_names[] = {"MAJOR", "MINOR", "HARMONIC", "DORIAN", "MIXOLYDIAN",
    "PENTA MAJ", "PENTA MIN", "BLUES"};
enum { SCALES = sizeof scales / sizeof *scales };

/* ---------------------------------------------------------------- output */

/* Every port reads the queue at its own pace: USB with nobody listening must not
 * hold back Bluetooth. */
static void flush(void)
{
    unsigned ready = fm1_midi_ready_ports();
    for (unsigned port = 0; port < PORTS; ++port)
        for (; tail[port] != head; tail[port] = (tail[port] + 1U) % QUEUE)
            if ((queue[tail[port]].ports & ready & (1U << port)) &&
                fm1_midi_send_port(port, queue[tail[port]].bytes, queue[tail[port]].length) == -2)
                break; /* A busy port keeps its own message order. */
}

static void send(unsigned message, unsigned a, unsigned b)
{
    unsigned next = (head + 1U) % QUEUE;
    for (unsigned port = 0; port < PORTS; ++port) /* a port left far behind loses its oldest */
        if (next == tail[port]) tail[port] = (tail[port] + 1U) % QUEUE;
    queue[head].bytes[0] = (uint8_t)message;
    queue[head].bytes[1] = (uint8_t)(a & 127U);
    queue[head].bytes[2] = (uint8_t)(b & 127U);
    queue[head].length = (message & 0xf0U) == 0xd0U ? 2 : 3;
    queue[head].ports = (uint8_t)fm1_midi_ready_ports();
    /* The MPC would get everything twice over cable and Bluetooth together. */
    if (mpc_cable()) queue[head].ports &= (uint8_t)~(1U << FM1_MIDI_BLE);
    head = next;
    flush();
}

/* Chords may share notes: a note ends with its last holder. */
static void note_on(unsigned channel, unsigned note, unsigned velocity)
{
    if (sounding[channel][note]++) send(0x80U | channel, note, 0);
    send(0x90U | channel, note, velocity);
}
static void note_off(unsigned channel, unsigned note)
{
    if (sounding[channel][note] && !--sounding[channel][note]) send(0x80U | channel, note, 0);
}
static void arp_note(unsigned channel, unsigned note, unsigned velocity)
{
    if (velocity) note_on(channel, note, velocity);
    else note_off(channel, note);
}

/* ---------------------------------------------------------------- status */

static void say_more(const char *words)
{
    unsigned n = (unsigned)strlen(status);
    while (*words && n + 1U < sizeof status) status[n++] = *words++;
    status[n] = 0;
}

static void say(const char *words)
{
    status[0] = 0;
    say_more(words);
    ++status_revision;
}

static void add_number(int value)
{
    char digits[12];
    unsigned n = sizeof digits - 1, magnitude = value < 0 ? 0U - (unsigned)value : (unsigned)value;
    digits[n] = 0;
    do {
        digits[--n] = (char)('0' + magnitude % 10U);
        magnitude /= 10U;
    } while (magnitude);
    if (value < 0) digits[--n] = '-';
    say_more(digits + n);
}

static void say_number(const char *words, int value, const char *after)
{
    say(words);
    add_number(value);
    say_more(after);
}

static void say_pair(const char *words, const char *after)
{
    say(words);
    say_more(after);
}

/* ---------------------------------------------------------------- keys */

static unsigned in_scale(unsigned note)
{
    return (scales[scale_type] >> ((note + 12U - scale_root) % 12U)) & 1U;
}

/* The nearest scale note at or below, else above. */
static unsigned snap(unsigned note)
{
    for (unsigned down = 0; down <= 2 && down <= note; ++down)
        if (in_scale(note - down)) return note - down;
    while (note < 127 && !in_scale(note)) ++note;
    return note;
}

static unsigned build(unsigned note, uint8_t notes[VOICES])
{
    if (scale_on) note = snap(note);
    if (!chord_on) {
        notes[0] = (uint8_t)note;
        return 1;
    }
    unsigned count = 0;
    if (shape_size) { /* the memorised shape, moved to this key */
        for (unsigned i = 0; i < shape_size; ++i) {
            unsigned n = note + shape[i];
            if (scale_on) n = snap(n);
            if (n <= 127 && (!count || notes[count - 1] != n)) notes[count++] = (uint8_t)n;
        }
    } else if (scale_on) { /* triad of the scale: every other scale note */
        unsigned step = 0;
        for (unsigned n = note; n <= 127 && count < 3; ++n)
            if (in_scale(n) && !(step++ & 1U)) notes[count++] = (uint8_t)n;
    } else {
        static const uint8_t major[3] = {0, 4, 7};
        for (unsigned i = 0; i < 3; ++i)
            if (note + major[i] <= 127) notes[count++] = (uint8_t)(note + major[i]);
    }
    return count;
}

static void key_up(unsigned id)
{
    for (unsigned i = 0; i < key[id].count; ++i)
        if (key[id].arpeggiated) arp_remove(key[id].channel, key[id].notes[i]);
        else note_off(key[id].channel, key[id].notes[i]);
    key[id].count = 0;
}

/* ARP held: the words of the upper printed row under the keys. */
static void arp_key(unsigned id)
{
    if (id <= 5) {
        static const uint8_t modes[6] = {ARP_UP, ARP_DOWN, ARP_INCL, ARP_EXCL, ARP_RAND, ARP_ORDER};
        arp.mode = modes[id];
        say_pair("ARP ", arp_mode_name(arp.mode));
    } else if (id == 6) {
        arp.repeats = (uint8_t)(arp.repeats % 4U + 1U);
        say_number("ARP REPEAT ", arp.repeats, "");
    } else if (id == 7) {
        arp.octaves = (uint8_t)(arp.octaves % 4U + 1U);
        say_number("ARP OCTAVES ", arp.octaves, "");
    } else if (id == 8) {
        arp_set_latch(!arp.latch);
        say(arp.latch ? "LATCH ON" : "LATCH OFF");
    } else if (id == 9 || id == 10) {
        if (id == 9 && arp.gate < 100) arp.gate += 10;
        if (id == 10 && arp.gate > 10) arp.gate -= 10;
        say_number("GATE ", arp.gate, "%");
    } else if (id == 11) {
        uint32_t gap = now_ms - tap_at;
        if (tap_at && gap >= 250 && gap <= 2000) arp.bpm = (uint16_t)((60000U + gap / 2) / gap);
        tap_at = now_ms | 1U;
        say_number("TAP ", arp.bpm, "");
    } else if (id == 12 || id == 13) {
        if (id == 12 && arp.swing < 75) arp.swing += 5;
        if (id == 13 && arp.swing > 50) arp.swing -= 5;
        say_number("SWING ", arp.swing, "%");
    } else if (id == 14 || id == 15) {
        if (id == 14 && arp.bpm < 240) ++arp.bpm;
        if (id == 15 && arp.bpm > 30) --arp.bpm;
        say_number("TEMPO ", arp.bpm, "");
    } else if (id == 16) {
        arp.sync = !arp.sync;
        say(arp.sync ? "SYNC ON" : "SYNC OFF");
    } else if (id >= 24 && id < 24 + ARP_RATES) {
        if (arp_rate_locked()) { /* SYNC: Time Correct on the MPC sets the step */
            say_pair("RATE FROM MPC ", arp_rate_name(arp_step_rate()));
            return;
        }
        arp.rate = (uint8_t)(id - 24);
        say_pair("RATE ", arp_rate_name(arp.rate));
    }
}

static void defaults(void)
{
    arp_on = repeat_on = chord_on = scale_on = full_level = levels_on = 0;
    key_channel = scale_root = scale_type = shape_size = 0;
    octave_step = OCTAVES;
    arp_reset(arp_note);
}

/* GLOBE held: the lower printed row (channels, PRE 1-8 as tracks, scale root,
 * reset). */
static void globe_key(unsigned id)
{
    if (id < 16) {
        smk37_controls_panic();
        key_channel = (uint8_t)id;
        say_number("CHANNEL ", (int)id + 1, "");
    } else if (id >= 16 && id < 24) { /* track 1-8 of the MPC's current eight */
        send(0xb0U | CH_BUTTONS, CC_TRACK + id - 16U, 127);
        if (!mpc_active()) say_number("TRACK ", (int)id - 15, "");
    } else if (id >= 24 && id < 36) {
        scale_root = (uint8_t)(id - 24);
        say_pair("ROOT ", chord_note_name(scale_root));
    } else if (id == 36) {
        smk37_controls_panic();
        defaults();
        say("RESET");
    }
}

static void key_event(unsigned id, int velocity)
{
    key_up(id);
    if (velocity <= 0) return;
    if (buttons_down & BIT_OF(SMK37_ARP)) {
        buttons_used |= BIT_OF(SMK37_ARP);
        arp_key(id);
        return;
    }
    if (buttons_down & BIT_OF(SMK37_GLOBE)) {
        globe_key(id);
        return;
    }
    unsigned note = KEY_LOW + id + 12U * octave_step - 12U * OCTAVES;
    if (note > 127) return;
    ++presses;
    if (velocity > 127) velocity = 127;
    key[id].channel = key_channel;
    if (buttons_down & BIT_OF(SMK37_CHORD)) { /* playing the shape to store */
        buttons_used |= BIT_OF(SMK37_CHORD);
        if (chord_count < VOICES) chord_keys[chord_count++] = (uint8_t)note;
        key[id].count = 1;
        key[id].notes[0] = (uint8_t)note;
        key[id].arpeggiated = 0;
    } else {
        key[id].count = (uint8_t)build(note, key[id].notes);
        key[id].arpeggiated = arp_on;
    }
    for (unsigned i = 0; i < key[id].count; ++i)
        if (key[id].arpeggiated) arp_add(key_channel, key[id].notes[i], (unsigned)velocity);
        else note_on(key_channel, key[id].notes[i], (unsigned)velocity);
}

static void store_chord(void)
{
    if (chord_count < 2) return;
    unsigned low = chord_keys[0];
    for (unsigned i = 1; i < chord_count; ++i)
        if (chord_keys[i] < low) low = chord_keys[i];
    for (unsigned i = 0; i < chord_count; ++i) {
        unsigned step = chord_keys[i] - low, j = i;
        for (; j && shape[j - 1] > step; --j) shape[j] = shape[j - 1];
        shape[j] = (uint8_t)step;
    }
    shape_size = chord_count;
    chord_on = 1;
    say("CHORD SAVED");
}

/* ---------------------------------------------------------------- pads */

static void control_pad(unsigned at, int down)
{
    static const char *const names[SMK37_TRANSPORTS] = {"PLAY START", "STOP", "OVERDUB", "BAR BACK",
        "BAR FWD", "STEP BACK", "STEP FWD", "UNDO", "PLAY", "Q-LINK ROW/COL", "REC", "METRONOME", "LOOP",
        "STOP CLIPS", "TAP TEMPO", "REDO"};
    send(0xb0U | CH_BUTTONS, CC_CONTROL + at, down ? 127 : 0);
    /* The MPC confirms these itself; a second label would only flicker under it. */
    if (!down || mpc_active()) return;
    say(names[at]);
}

/* The scanner counts the upper row first. Everything here counts pads as the
 * MPC does, from the lower row with the printed symbols; the pad id is also the
 * control number. */
static unsigned from_scan(unsigned pad) { return pad ^ (PADS / 2U); }
static void pad_event(unsigned id, int velocity)
{
    unsigned bit = 1U << id;
    if (control_down & bit) {
        if (velocity <= 0) {
            control_down &= (uint16_t)~bit;
            control_pad(id, 0);
        }
        return;
    }
    if (pad_note[id] < 128) {
        note_off(CH_PADS, pad_note[id]);
        pad_note[id] = 255;
    }
    if (velocity <= 0) return;
    if (buttons_down & BIT_OF(SMK37_GLOBE)) { /* pad 1: full level, pad 2: 16 levels */
        buttons_used |= BIT_OF(SMK37_GLOBE);
        if (id == 0) {
            full_level = !full_level;
            say(full_level ? "FULL LEVEL ON" : "FULL LEVEL OFF");
        } else if (id == 1) {
            levels_on = !levels_on;
            say(levels_on ? "16 LEVELS ON" : "16 LEVELS OFF");
        }
        return;
    }
    if (buttons_down & BIT_OF(SMK37_SCALE)) {
        buttons_used |= BIT_OF(SMK37_SCALE);
        if (id < SCALES) {
            scale_type = (uint8_t)id;
            scale_on = 1;
            say_pair("SCALE ", scale_names[id]);
        }
        return;
    }
    if (control_page) {
        control_down |= (uint16_t)bit;
        control_pad(id, 1);
        return;
    }
    unsigned bank = smk37_pad_bank(), note = PAD_NOTE + PADS * bank + id;
    if (velocity > 127 || full_level) velocity = 127;
    if (levels_on) { /* one sound, sixteen velocities */
        note = levels_note;
        velocity = (int)(id * 8U + 7U);
    } else {
        levels_note = (uint8_t)note;
    }
    pad_note[id] = (uint8_t)note;
    repeat_velocity[id] = (uint8_t)velocity;
    note_on(CH_PADS, note, (unsigned)velocity);
    static const char *const banks[BANKS] = {" A", " B", " C", " D"};
    /* In the other SEQ modes the MPC names what the pad did. */
    if (mpc_active() && mpc_state()->pad_mode != MPC_MODE_PADS) return;
    say_number("PAD ", (int)((note - PAD_NOTE) % PADS) + 1, banks[((note - PAD_NOTE) / PADS) % BANKS]);
}

/* ---------------------------------------------------------------- buttons */

static void toggle(uint8_t *flag, const char *name)
{
    *flag = !*flag;
    say_pair(name, *flag ? " ON" : " OFF");
}

/* The pads of the control page, by their place on it. */
enum { AT_PLAY_START = 0, AT_STOP = 1, AT_OVERDUB = 2, AT_UNDO = 7, AT_PLAY = 8, AT_REC = 10, AT_REDO = 15 };

/* FX, SEQ PLAY and SEQ REC work as control pads; GLOBE gives the second one. */
static void transport_button(unsigned id, int down)
{
    static uint8_t held[3]; /* what each sent, so GLOBE may be let go first */
    unsigned which = id == SMK37_REC ? 0U : id == SMK37_SEQ_PLAY ? 1U : 2U;
    if (down) {
        unsigned globe = !!(buttons_down & BIT_OF(SMK37_GLOBE));
        unsigned playing = mpc_active() && (mpc_state()->flags & MPC_PLAYING);
        if (globe) buttons_used |= BIT_OF(SMK37_GLOBE);
        if (id == SMK37_REC) held[which] = globe ? AT_REDO : AT_UNDO;
        else if (id == SMK37_SEQ_PLAY) held[which] = globe ? AT_PLAY_START : playing ? AT_STOP : AT_PLAY;
        else held[which] = globe ? AT_OVERDUB : AT_REC;
    }
    control_pad(held[which], down);
}

static void button(unsigned id, int down)
{
    uint32_t bit = BIT_OF(id);
    if (!!(buttons_down & bit) == !!down) return;
    if (down) {
        buttons_down |= bit;
        buttons_used &= ~bit;
    } else {
        buttons_down &= ~bit;
    }
    /* Printed PATCH: it switches the pads to the control page, inside the
     * keyboard. PLAY is a pad there. */
    if (id == SMK37_PLAY) {
        if (down) {
            static const char *const pages[BANKS] = {"PADS A", "PADS B", "PADS C", "PADS D"};
            control_page ^= 1;
            say(control_page ? "CONTROL" : pages[pad_page]);
        }
        return;
    }
    /* Printed PARA: the knob help screen, inside the keyboard. STOP is a pad on
     * the control page. */
    if (id == SMK37_STOP) {
        if (down) help_page ^= 1;
        return;
    }
    if (id == SMK37_REC || id == SMK37_SEQ_PLAY || id == SMK37_SEQ_REC) {
        transport_button(id, down);
        return;
    }
    /* Coming back from the control page shows the mode left behind: only the
     * next press moves on to another one. */
    if (id == SMK37_SEQ && down && control_page) {
        control_page = 0;
        /* A bank switch may have left the mode already: then ask for it back. */
        if (!(mpc_active() && mpc_state()->pad_mode == MPC_MODE_PADS)) return;
    }
    send(0xb0U | CH_BUTTONS, CC_BUTTON + id, down ? 127 : 0);
    const uint32_t banks = BIT_OF(SMK37_KNOB_BANK) | BIT_OF(SMK37_FADER_BANK);
    if (down) {
        if (id == SMK37_OCT_DOWN || id == SMK37_OCT_UP) {
            if ((buttons_down & BIT_OF(SMK37_OCT_DOWN)) && (buttons_down & BIT_OF(SMK37_OCT_UP)))
                octave_step = OCTAVES;
            else if (id == SMK37_OCT_DOWN && octave_step > 0) --octave_step;
            else if (id == SMK37_OCT_UP && octave_step < 2 * OCTAVES) ++octave_step;
            say_number("OCTAVE ", (int)octave_step - OCTAVES, "");
        } else if ((bit & banks) && (buttons_down & banks) == banks) { /* printed: PAD BANK */
            static const char *const pages[BANKS] = {"PADS A", "PADS B", "PADS C", "PADS D"};
            buttons_used |= banks;
            pad_page = (uint8_t)((pad_page + 1U) % BANKS);
            control_page = 0;
            /* Picking a bank also leaves a SEQ mode; SEQ brings it back. */
            if (mpc_active()) send(0xb0U | CH_BUTTONS, CC_TO_PADS, 127);
            say(pages[pad_page]);
        } else if (id == SMK37_CHORD) {
            chord_count = 0;
        } else if (id == SMK37_BT) {
            bt_on = !bt_on;
            (void)fm1_bluetooth_configure(bt_on ? FM1_BT_MIDI | FM1_BT_AUDIO : 0);
            say(bt_on ? "BLUETOOTH ON" : "BLUETOOTH OFF");
        } else if (id == SMK37_PREV || id == SMK37_NEXT) {
            if (mpc_active() && mpc_state()->pad_mode == MPC_MODE_CLIPS) {
                /* They move the clip matrix frame: see the MPC profile. */
                if (buttons_down & BIT_OF(SMK37_GLOBE))
                    say(id == SMK37_PREV ? "CLIPS LEFT" : "CLIPS RIGHT");
                else
                    say(id == SMK37_PREV ? "CLIPS UP" : "CLIPS DOWN");
            } else if (mpc_active() && mpc_state()->pad_mode == MPC_MODE_SCENES) {
                say(id == SMK37_PREV ? "SCENES BACK" : "SCENES ON");
            } else {
                say(id == SMK37_PREV ? "PREV TRACK" : "NEXT TRACK");
            }
        }
        return;
    }
    /* Modes switch on release, unless the button was used to set something. */
    if (buttons_used & bit) {
        if (id == SMK37_CHORD) store_chord();
        return;
    }
    if (id == SMK37_KNOB_BANK) {
        knob_bank ^= 1;
        say(knob_bank ? "KNOBS 9-16" : "KNOBS 1-8");
    } else if (id == SMK37_FADER_BANK) {
        fader_bank ^= 1;
        say(fader_bank ? "FADERS 5-8" : "FADERS 1-4");
    } else if (id == SMK37_ARP) {
        smk37_controls_panic();
        toggle(&arp_on, "ARP");
    } else if (id == SMK37_NOTE_REPEAT) {
        toggle(&repeat_on, "NOTE REPEAT");
    } else if (id == SMK37_SCALE) {
        toggle(&scale_on, "SCALE");
        if (scale_on) {
            say_pair(chord_note_name(scale_root), " ");
            say_more(scale_names[scale_type]);
        }
    } else if (id == SMK37_CHORD) {
        toggle(&chord_on, "CHORD");
    }
}

/* ---------------------------------------------------------- continuous */

static void wheel(unsigned which, int value)
{
    value = value < 0 ? 0 : value > 127 ? 127 : value;
    unsigned first = !(wheel_seen & (1U << which));
    wheel_seen |= (uint8_t)(1U << which);
    if (wheel_value[which] == value) return;
    wheel_value[which] = (uint8_t)value;
    if (first) return; /* Resting position at power on. */
    if (which) {
        send(0xb0U | key_channel, CC_MOD, (unsigned)value);
        say_number("MOD ", value, "");
    } else {
        unsigned bend = value == 127 ? 16383U : (unsigned)value << 7;
        send(0xe0U | key_channel, bend & 127U, bend >> 7);
        say_number("PITCH ", value - 64, "");
    }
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
    unsigned number = 4U * fader_bank + id;
    send(0xb0U, CC_FADER + number, (unsigned)value);
    say_number("FADER ", (int)number + 1, "  ");
    add_number(value);
}

void smk37_control_event(unsigned kind, unsigned id, int value)
{
    if (kind == SMK37_KEY && id < KEYS) {
        key_event(id, value);
    } else if (kind == SMK37_PAD && id < PADS) {
        pad_event(from_scan(id), value);
    } else if (kind == SMK37_PRESSURE && id < PADS) {
        id = from_scan(id);
        if (pad_note[id] < 128)
            send(0xa0U | CH_PADS, pad_note[id], value < 0 ? 0U : value > 127 ? 127U : (unsigned)value);
    } else if (kind == SMK37_ENCODER && id < 8 && value) {
        ++turns;
        /* Relative, two's complement: 1..63 clockwise, 127..65 back. */
        int step = value > 63 ? 63 : value < -63 ? -63 : value;
        unsigned number = 8U * knob_bank + id;
        send(0xb0U, CC_ENCODER + number, (unsigned)step & 127U);
        say_number("KNOB ", (int)number + 1, step > 0 ? " +" : " -");
    } else if (kind == SMK37_FADER && id < 4) {
        fader(id, value);
    } else if (kind == SMK37_FADER && id < 6) {
        wheel(id - 4, value);
    } else if (kind == SMK37_PEDAL) {
        unsigned down = value >= 64;
        if (down != pedal_down) {
            pedal_down = (uint8_t)down;
            send(0xb0U | key_channel, CC_SUSTAIN, down ? 127 : 0);
            say(down ? "SUSTAIN ON" : "SUSTAIN OFF");
        }
    } else if (kind == SMK37_BUTTON && id < SMK37_BUTTONS) {
        button(id, value);
    }
}

void smk37_controls_run(uint32_t now)
{
    now_ms = now;
    arp_host_tempo(mpc_active() ? mpc_state()->bpm10 : 0);
    arp_host_rate(mpc_active() ? mpc_state()->tc_ticks : 0);
    if (arp_run(now) && repeat_on) {
        for (unsigned i = 0; i < PADS; ++i)
            if (pad_note[i] < 128) {
                send(0x80U | CH_PADS, pad_note[i], 0);
                send(0x90U | CH_PADS, pad_note[i], repeat_velocity[i]);
            }
    }
    flush();
}

/* Lost scanner events could leave notes hanging: release everything. */
void smk37_controls_panic(void)
{
    for (unsigned i = 0; i < KEYS; ++i) key_up(i);
    arp_clear();
    for (unsigned i = 0; i < PADS; ++i)
        if (pad_note[i] < 128) {
            note_off(CH_PADS, pad_note[i]);
            pad_note[i] = 255;
        }
    for (unsigned at = 0; at < SMK37_TRANSPORTS; ++at)
        if (control_down & (1U << at)) send(0xb0U | CH_BUTTONS, CC_CONTROL + at, 0);
    control_down = 0;
    if (pedal_down) send(0xb0U | key_channel, CC_SUSTAIN, 0);
    pedal_down = 0;
}

void smk37_controls_reset(void)
{
    memset(key, 0, sizeof key);
    memset(pad_note, 255, sizeof pad_note);
    memset(sounding, 0, sizeof sounding);
    head = 0;
    memset(tail, 0, sizeof tail);
    defaults();
    help_page = pad_page = control_page = knob_bank = fader_bank = pedal_down = fader_seen = wheel_seen = 0;
    bt_on = 1;
    levels_note = PAD_NOTE;
    wheel_value[0] = 64;
    wheel_value[1] = 0;
    control_down = 0;
    buttons_down = buttons_used = tap_at = now_ms = 0;
    chord_count = 0;
    presses = status_revision = 0;
    status[0] = 0;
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
        for (unsigned n = 0; n < key[i].count && count < KEYS; ++n) notes[count++] = key[i].notes[n];
    return count;
}
unsigned smk37_note_presses(void) { return presses; }
unsigned smk37_knob_turns(void) { return turns; }
int smk37_octave(void) { return (int)octave_step - OCTAVES; }
unsigned smk37_pad_bank(void) { return pad_page; }
unsigned smk37_help(void) { return help_page; }
unsigned smk37_knob_bank(void) { return knob_bank; }
unsigned smk37_pad_transport(void) { return control_page; }
unsigned smk37_pads_down(void)
{
    unsigned bits = control_down;
    for (unsigned i = 0; i < PADS; ++i)
        if (pad_note[i] < 128) bits |= 1U << i;
    /* The caller drives the lights, numbered like the scanner. */
    return (bits >> 8 | bits << 8) & 0xffffU;
}
unsigned smk37_button_leds(void)
{
    return (unsigned)(knob_bank << SMK37_KNOB_BANK | fader_bank << SMK37_FADER_BANK |
                      arp_on << SMK37_ARP | repeat_on << SMK37_NOTE_REPEAT | scale_on << SMK37_SCALE |
                      chord_on << SMK37_CHORD | bt_on << SMK37_BT |
                      control_page << SMK37_PLAY |
                      help_page << SMK37_STOP);
}
const char *smk37_status(unsigned *revision)
{
    *revision = status_revision;
    return status;
}

unsigned smk37_screen_pad_key(unsigned pad) { return pad; }
uint32_t smk37_pad_color(unsigned pad, unsigned lit)
{
    static const uint32_t idle[BANKS] = {0x040804, 0x040410, 0x100804, 0x100410};
    static const uint32_t hit[BANKS] = {0x183010, 0x101838, 0x382008, 0x381038};
    unsigned bank = smk37_pad_bank();
    if (pad < PADS) pad = from_scan(pad);
    if (control_page) {
        static const uint32_t colors[SMK37_TRANSPORTS] = {
            0x081c00, 0x301800, 0x302000, 0x101018, 0x101018, 0x302800, 0x302800, 0x002830,
            0x103800, 0x380800, 0x380000, 0x080808, 0x080808, 0x080808, 0x080808, 0x001018};
        if (lit) return 0x383838U;
        return colors[pad & 15U];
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
