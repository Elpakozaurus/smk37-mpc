/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * SMK-37 controller screen: chord names, last control, and the MPC view. */
#include "fm1.h"
#include "chord.h"
#include "mpc.h"
#include "smk37_controls.h"
#include <string.h>

void groove_screen_init(void);
void groove_screen_control(void);
void groove_screen_mmc(unsigned command);

enum { BACK = 0x0000, PANEL = 0x18e3, TEXT = 0xef5d, ACCENT = 0x07ff, DIM = 0x738e,
       GREEN = 0x07e0, AMBER = 0xfd20, YELLOW = 0xffe0, BLUE = 0x2b5f, RED = 0xf800 };
/* Five columns per glyph, bit 0 at the top. Digits followed by uppercase. */
static const uint8_t font[36][5] = {
    {0x3e, 0x51, 0x49, 0x45, 0x3e}, {0, 0x42, 0x7f, 0x40, 0},       {0x42, 0x61, 0x51, 0x49, 0x46},
    {0x21, 0x41, 0x45, 0x4b, 0x31}, {0x18, 0x14, 0x12, 0x7f, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3c, 0x4a, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03}, {0x36, 0x49, 0x49, 0x49, 0x36},
    {0x06, 0x49, 0x49, 0x29, 0x1e}, {0x7e, 0x11, 0x11, 0x11, 0x7e}, {0x7f, 0x49, 0x49, 0x49, 0x36},
    {0x3e, 0x41, 0x41, 0x41, 0x22}, {0x7f, 0x41, 0x41, 0x22, 0x1c}, {0x7f, 0x49, 0x49, 0x49, 0x41},
    {0x7f, 0x09, 0x09, 0x09, 0x01}, {0x3e, 0x41, 0x49, 0x49, 0x7a}, {0x7f, 0x08, 0x08, 0x08, 0x7f},
    {0, 0x41, 0x7f, 0x41, 0},       {0x20, 0x40, 0x41, 0x3f, 0x01}, {0x7f, 0x08, 0x14, 0x22, 0x41},
    {0x7f, 0x40, 0x40, 0x40, 0x40}, {0x7f, 0x02, 0x0c, 0x02, 0x7f}, {0x7f, 0x04, 0x08, 0x10, 0x7f},
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, {0x7f, 0x09, 0x09, 0x09, 0x06}, {0x3e, 0x41, 0x51, 0x21, 0x5e},
    {0x7f, 0x09, 0x19, 0x29, 0x46}, {0x46, 0x49, 0x49, 0x49, 0x31}, {0x01, 0x01, 0x7f, 0x01, 0x01},
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, {0x1f, 0x20, 0x40, 0x20, 0x1f}, {0x3f, 0x40, 0x38, 0x40, 0x3f},
    {0x63, 0x14, 0x08, 0x14, 0x63}, {0x07, 0x08, 0x70, 0x08, 0x07}, {0x61, 0x51, 0x49, 0x45, 0x43}};
/* ASCII punctuation in its four contiguous ranges. Direct indexing avoids
 * searching up to 32 glyphs and stores no redundant character-code column. */
static const uint8_t punctuation[32][5] = {
    {0,0,0x5f,0,0}, {0,7,0,7,0}, {0x14,0x7f,0x14,0x7f,0x14},
    {0x24,0x2a,0x7f,0x2a,0x12}, {0x63,0x13,8,0x64,0x63},
    {0x36,0x49,0x55,0x22,0x50}, {0,5,3,0,0}, {0,0x1c,0x22,0x41,0},
    {0,0x41,0x22,0x1c,0}, {0x14,8,0x3e,8,0x14}, {8,8,0x3e,8,8},
    {0,0x50,0x30,0,0}, {8,8,8,8,8}, {0,0x60,0x60,0,0}, {0x60,0x18,6,1,0},
    {0,0x36,0x36,0,0}, {0,0x56,0x36,0,0}, {8,0x14,0x22,0x41,0},
    {0x14,0x14,0x14,0x14,0x14}, {0x41,0x22,0x14,8,0}, {2,1,0x51,9,6},
    {0x32,0x49,0x79,0x41,0x3e}, {0,0x7f,0x41,0x41,0},
    {1,6,0x18,0x60,0}, {0,0x41,0x41,0x7f,0}, {4,2,1,2,4},
    {0x40,0x40,0x40,0x40,0x40}, {0,1,2,4,0}, {0,8,0x36,0x41,0},
    {0,0,0x7f,0,0}, {0,0x41,0x36,8,0}, {8,4,8,0x10,8}
};
/* Lower case matters in chord names: "m" is minor, "M" is not. Other text
 * is drawn in capitals, as the font only has a few small letters. */
static const struct { char letter; uint8_t shape[5]; } lower[] = {
    {'a', {0x20, 0x54, 0x54, 0x54, 0x78}}, {'b', {0x7f, 0x48, 0x44, 0x44, 0x38}},
    {'d', {0x38, 0x44, 0x44, 0x48, 0x7f}}, {'g', {0x0c, 0x52, 0x52, 0x52, 0x3e}},
    {'i', {0x00, 0x44, 0x7d, 0x40, 0x00}}, {'j', {0x20, 0x40, 0x44, 0x3d, 0x00}},
    {'m', {0x7c, 0x04, 0x18, 0x04, 0x78}}, {'s', {0x48, 0x54, 0x54, 0x54, 0x20}},
    {'u', {0x3c, 0x40, 0x40, 0x20, 0x7c}}, {'f', {0x08, 0x7e, 0x09, 0x01, 0x02}},
    {'k', {0x7f, 0x10, 0x28, 0x44, 0x00}}, {'l', {0x00, 0x41, 0x7f, 0x40, 0x00}},
    {'o', {0x38, 0x44, 0x44, 0x44, 0x38}}, {'p', {0x7c, 0x14, 0x14, 0x14, 0x08}},
    {'r', {0x7c, 0x08, 0x04, 0x04, 0x08}}, {'y', {0x0c, 0x50, 0x50, 0x50, 0x3c}}};

/* Everything on the screen; a changed part repaints its rows. */
struct model {
    char header[24], flags[24], chord[CHORD_NAME_SIZE], notes[40], status[24];
    uint8_t mpc, splash, mode; /* mode: MPC pad mode shown as a banner */
    uint8_t notice_colour;
    uint8_t help, knob_bank;
    char notice[2][13]; /* large confirmation from the MPC, over its screen */
};
static struct model shown;
static struct mpc_view remote;

/* The screen is drawn in bands of 16 rows, one DMA transfer each. */
enum { ROWS = 16, BANDS = FM1_SCREEN_HEIGHT / ROWS, CHORD_HOLD_MS = 1500, SETTLE_MS = 150,
       SPLASH_MS = 2500, NOTICE_MS = 5000 };
static uint16_t pixels[FM1_SCREEN_WIDTH * ROWS];
static unsigned dirty, top, small_letters;
static unsigned seen_presses, seen_count, seen_last, notice_presses, notice_turns;
static uint32_t released_at, silent_at, status_at, started_at, notice_at;
static unsigned splash_over;

static void mark(unsigned y, unsigned h)
{
    for (unsigned b = y / ROWS; b <= (y + h - 1) / ROWS && b < BANDS; ++b) dirty |= 1U << b;
}

static void fill(unsigned x, unsigned y, unsigned w, unsigned h, uint16_t color)
{
    unsigned first = y < top ? top : y, end = y + h < top + ROWS ? y + h : top + ROWS;
    for (unsigned row = first; row < end; ++row)
        for (unsigned col = x; col < x + w && col < FM1_SCREEN_WIDTH; ++col)
            pixels[(row - top) * FM1_SCREEN_WIDTH + col] = color;
}

static const uint8_t *glyph(char c)
{
    static const uint8_t blank[5] = {0};
    for (unsigned i = 0; small_letters && i < sizeof lower / sizeof *lower; ++i)
        if (c == lower[i].letter) return lower[i].shape;
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= '0' && c <= '9') return font[c - '0'];
    if (c >= 'A' && c <= 'Z') return font[10 + c - 'A'];
    unsigned u = (unsigned char)c;
    if (u >= '!' && u <= '~')
        return punctuation[u - (u < ':' ? 33U : u < '[' ? 43U : u < '{' ? 69U : 95U)];
    return blank;
}

static void text(unsigned x, unsigned y, const char *s, unsigned scale, uint16_t color)
{
    if (y >= top + ROWS || y + 7U * scale <= top) return;
    for (; *s && x + 5U * scale <= FM1_SCREEN_WIDTH; ++s, x += 6U * scale) {
        const uint8_t *shape = glyph(*s);
        for (unsigned column = 0; column < 5; ++column)
            for (unsigned row = 0; row < 7; ++row)
                if (shape[column] & (1U << row))
                    fill(x + column * scale, y + row * scale, scale, scale, color);
    }
}

/* Largest size that fits the width, centred. */
static void big(unsigned y, const char *s, unsigned largest, uint16_t color)
{
    unsigned length = (unsigned)strlen(s);
    if (!length) return;
    unsigned scale = 240U / (6U * length);
    if (scale > largest) scale = largest;
    if (scale < 1) scale = 1;
    unsigned width = 6U * scale * length - scale;
    text(width < 240 ? (240U - width) / 2U : 0, y, s, scale, color);
}

/* Chord and note names keep their case. */
static void music(unsigned y, const char *s, unsigned largest, uint16_t color)
{
    small_letters = 1;
    big(y, s, largest, color);
    small_letters = 0;
}

static void append(char *out, unsigned size, const char *s)
{
    unsigned at = (unsigned)strlen(out);
    while (*s && at + 1U < size) out[at++] = *s++;
    out[at] = 0;
}

static void append_number(char *out, unsigned size, int value)
{
    char digits[12];
    unsigned n = sizeof digits - 1, magnitude = value < 0 ? 0U - (unsigned)value : (unsigned)value;
    digits[n] = 0;
    do {
        digits[--n] = (char)('0' + magnitude % 10U);
        magnitude /= 10U;
    } while (magnitude);
    if (value < 0) digits[--n] = '-';
    append(out, size, digits + n);
}

/* The title, for a moment after power on and while nothing is played without an MPC. */
static void draw_splash(void)
{
    music(58, "SMK-37", 6, TEXT);
    music(116, "for MPC", 4, ACCENT);
    music(170, "by Elpako", 2, DIM);
}

static void draw_local(void)
{
    text(8, 10, shown.header, 1, DIM);
    text(128, 10, shown.flags, 1, AMBER);
    fill(0, 28, 240, 1, PANEL);
    if (shown.chord[0]) music(62, shown.chord, 8, TEXT);
    else if (!shown.notes[0]) draw_splash();
    music(150, shown.notes, 2, ACCENT);
    fill(0, 196, 240, 44, PANEL);
    big(210, shown.status, 2, TEXT);
}

/* A knob's travel, 270 degrees from lower left to lower right, radius 64. */
static const int8_t arc[33][2] = {
    {-45, 45}, {-51, 38}, {-56, 30}, {-60, 22}, {-63, 12}, {-64, 3}, {-64, -6}, {-62, -16}, {-59, -24}, {-55, -33}, {-49, -41}, {-43, -47}, {-36, -53}, {-27, -58}, {-19, -61}, {-9, -63}, {0, -64}, {9, -63}, {19, -61}, {27, -58}, {36, -53}, {43, -47}, {49, -41}, {55, -33}, {59, -24}, {62, -16}, {64, -6}, {64, 3}, {63, 12}, {60, 22}, {56, 30}, {51, 38}, {45, 45}};

/* Up to two lines of ten characters, centred on a knob. */
static void knob_name(unsigned x, unsigned y, const char *name)
{
    unsigned length = (unsigned)strlen(name), cut = length;
    if (length > 10) {
        cut = 10;
        while (cut > 3 && name[cut] != ' ') --cut;
        if (name[cut] != ' ') cut = 10;
    }
    for (unsigned line = 0; line < 2 && *name; ++line) {
        char part[11];
        unsigned n = line ? (unsigned)strlen(name) : cut;
        if (n > 10) n = 10;
        memcpy(part, name, n);
        part[n] = 0;
        if (n) text(x - (6U * n - 1U) / 2U, y + 11U * line, part, 1, TEXT);
        name += n;
        while (*name == ' ') ++name;
    }
}

/* Help: the eight knobs of the bank, where they stand and what they turn. */
static void draw_help(void)
{
    unsigned first = 8U * shown.knob_bank;
    text(8, 8, shown.knob_bank ? "KNOBS 9-16" : "KNOBS 1-8", 2, ACCENT);
    if (!shown.mpc) {
        big(120, "NO MPC", 3, DIM);
        return;
    }
    for (unsigned i = 0; i < 8; ++i) {
        unsigned cx = 30U + 60U * (i % 4U), top_y = 32U + 104U * (i / 4U), cy = top_y + 38U;
        unsigned position = remote.knob[first + i].position, assigned = remote.knob[first + i].assigned;
        unsigned at = (position * 32U + 63U) / 127U;
        if (at > 32) at = 32;
        char label[4] = {'K', (char)('1' + i), 0, 0};
        text(cx - 5U, top_y, label, 1, DIM);
        for (unsigned step = 0; step <= 32; ++step)
            fill((unsigned)((int)cx + arc[step][0] * 23 / 64 - 1), (unsigned)((int)cy + arc[step][1] * 23 / 64 - 1),
                 3, 3, assigned && step <= at ? ACCENT : PANEL);
        if (!assigned) {
            text(cx - 2U, top_y + 68U, "-", 1, DIM);
            continue;
        }
        for (int r = 3; r <= 17; ++r)
            fill((unsigned)((int)cx + arc[at][0] * r / 64 - 1), (unsigned)((int)cy + arc[at][1] * r / 64 - 1),
                 3, 3, TEXT);
        knob_name(cx, top_y + 68U, remote.knob[first + i].name);
    }
}

static void draw_mpc(void)
{
    const struct mpc_view *m = &remote;
    char digits[12] = "";
    fill(0, 0, 240, 6, m->track[0] ? m->color : DIM);
    text(8, 14, "MPC  TRACK", 1, DIM);
    if (m->track[0]) {
        append_number(digits, sizeof digits, m->number);
        text(74, 14, digits, 1, DIM);
    }
    text(132, 14, shown.header, 1, DIM);
    text(8, 32, m->track[0] ? m->track : "CONNECTED", 2, TEXT);
    fill(0, 62, 240, 90, PANEL);
    if (shown.notice[0][0]) {
        /* A confirmation from the MPC, laid out like a Q-Link parameter. */
        static const uint16_t inks[6] = {ACCENT, ACCENT, YELLOW, RED, BLUE, GREEN};
        const char *name = shown.notice[0], *value = shown.notice[1];
        if (!value[0]) value = name, name = "";
        text(8, 72, name, 2, inks[shown.notice_colour]);
        text(8, 104, value, strlen(value) > 9 ? 3 : 4, TEXT);
    } else if (shown.chord[0]) {
        /* Playing a chord takes over the parameter area. */
        music(74, shown.chord, 6, TEXT);
        music(128, shown.notes, 2, ACCENT);
    } else {
        text(8, 72, m->param, 2, ACCENT);
        text(8, 104, m->value, strlen(m->value) > 9 ? 3 : 4, TEXT);
    }
    if (shown.status[0]) {
        /* A setting changed on the keyboard takes the mixer's place. */
        big(170, shown.status, 2, AMBER);
    } else if (shown.mode) {
        /* What the pads do now, in the colour they have on the keyboard. */
        static const char *const names[MPC_MODES] = {"", "CLIPS", "MUTE", "REC ARM", "SOLO", "CLIP STOP", "SCENES"};
        static const uint16_t colors[MPC_MODES] = {0, ACCENT, YELLOW, RED, BLUE, GREEN, TEXT};
        fill(0, 154, 240, 46, colors[shown.mode]);
        big(163, names[shown.mode], 4, BACK);
    } else {
        text(8, 160, "VOL", 1, DIM);
        text(38, 158, m->volume, 2, TEXT);
        text(8, 184, m->preset, 1, DIM);
    }
    fill(0, 202, 240, 38, PANEL);
    unsigned playing = m->flags & MPC_PLAYING;
    text(8, 214, playing ? "PLAY" : "STOP", 2, playing ? GREEN : DIM);
    if (m->flags & (MPC_RECORDING | MPC_OVERDUB))
        text(70, 214, m->flags & MPC_RECORDING ? "REC" : "OVR", 2, AMBER);
    if (m->flags & MPC_LOOP) text(114, 218, "LOOP", 1, DIM);
    if (m->bpm10) {
        digits[0] = 0;
        append_number(digits, sizeof digits, m->bpm10 / 10);
        append(digits, sizeof digits, ".");
        append_number(digits, sizeof digits, m->bpm10 % 10);
        text(168, 214, digits, 2, TEXT);
    }
}

static void paint(void)
{
    uint32_t started = fm1_millis();
    for (unsigned band = 0; band < BANDS && dirty; ++band) {
        if (!(dirty & (1U << band))) continue;
        /* A band takes less than the budget to send: wait for it. */
        while (fm1_screen_pending())
            if (fm1_millis() - started >= 4U) return;
        top = band * ROWS;
        fill(0, top, 240, ROWS, BACK);
        if (shown.help) draw_help();
        else if (shown.splash) draw_splash();
        else if (shown.mpc) draw_mpc();
        else draw_local();
        if (fm1_screen_submit(0, top, 240, ROWS, pixels, FM1_SCREEN_WIDTH * ROWS)) return;
        dirty &= ~(1U << band);
        if (fm1_millis() - started >= 4U) return;
    }
}

static void describe_header(struct model *m)
{
    int octave = smk37_octave();
    static const char banks[] = "ABCD";
    static const char *const modes[MPC_MODES] = {"PADS ", "CLIPS", "MUTE", "ARM", "SOLO", "STOP", "SCENE"};
    char bank[2] = {banks[smk37_pad_bank() & 3U], 0};
    unsigned mode = m->mpc ? mpc_state()->pad_mode : MPC_MODE_PADS, on = smk37_button_leds();
    append(m->header, sizeof m->header, "OCT ");
    if (octave > 0) append(m->header, sizeof m->header, "+");
    append_number(m->header, sizeof m->header, octave);
    append(m->header, sizeof m->header, " ");
    if (smk37_pad_transport()) {
        append(m->header, sizeof m->header, "CTRL");
    } else {
        append(m->header, sizeof m->header, modes[mode]);
        if (mode == MPC_MODE_PADS) append(m->header, sizeof m->header, bank);
    }
    if (on & (1U << SMK37_ARP)) append(m->flags, sizeof m->flags, "ARP ");
    if (on & (1U << SMK37_NOTE_REPEAT)) append(m->flags, sizeof m->flags, "RPT ");
    if (on & (1U << SMK37_CHORD)) append(m->flags, sizeof m->flags, "CHD ");
    if (on & (1U << SMK37_SCALE)) append(m->flags, sizeof m->flags, "SCL");
}

/* The control touched last stays for two seconds. */
static void describe_last(struct model *m, uint32_t now)
{
    unsigned revision;
    const char *words = smk37_status(&revision);
    if (revision != seen_last) {
        seen_last = revision;
        status_at = now;
    }
    if (revision && now - status_at < 2000U) append(m->status, sizeof m->status, words);
}

/* The chord follows every key press at once. Releasing keys one by one must
 * not rename it on the way up, and the last name stays for a moment. */
static void describe_chord(struct model *m, uint32_t now)
{
    uint8_t held[37];
    unsigned count = smk37_held_notes(held), presses = smk37_note_presses(), update = 0;
    if (presses != seen_presses) {
        seen_presses = presses;
        update = 1;
        released_at = 0;
    } else if (count < seen_count) {
        released_at = now ? now : 1U;
    }
    if (released_at && count && now - released_at >= SETTLE_MS) {
        update = 1;
        released_at = 0;
    }
    if (count) silent_at = now;
    seen_count = count;
    memcpy(m->chord, shown.chord, sizeof m->chord);
    memcpy(m->notes, shown.notes, sizeof m->notes);
    if (update && count) {
        /* Lowest first, without repeating a note name. */
        unsigned used = 0;
        for (unsigned i = 1; i < count; ++i)
            for (unsigned j = i; j && held[j - 1] > held[j]; --j) {
                uint8_t swap = held[j]; held[j] = held[j - 1]; held[j - 1] = swap;
            }
        memset(m->notes, 0, sizeof m->notes);
        for (unsigned i = 0; i < count; ++i) {
            unsigned bit = 1U << (held[i] % 12U);
            if (used & bit) continue;
            used |= bit;
            if (m->notes[0]) append(m->notes, sizeof m->notes, " ");
            append(m->notes, sizeof m->notes, chord_note_name(held[i]));
        }
        memset(m->chord, 0, sizeof m->chord);
        (void)chord_name(held, count, m->chord);
        /* A note or two without a chord name is shown as large as one. */
        if (!m->chord[0] && strlen(m->notes) < sizeof m->chord) {
            memcpy(m->chord, m->notes, strlen(m->notes));
            memset(m->notes, 0, sizeof m->notes);
        }
    } else if (!count && now - silent_at >= CHORD_HOLD_MS) {
        memset(m->chord, 0, sizeof m->chord);
        memset(m->notes, 0, sizeof m->notes);
    }
}

static void refresh(uint32_t now)
{
    struct model m;
    memset(&m, 0, sizeof m);
    m.mpc = (uint8_t)mpc_poll(now);
    describe_header(&m);
    m.help = (uint8_t)smk37_help();
    m.knob_bank = (uint8_t)smk37_knob_bank();
    if (m.mpc && !smk37_pad_transport()) m.mode = mpc_state()->pad_mode;
    describe_chord(&m, now);
    describe_last(&m, now);
    if (!started_at) started_at = now ? now : 1U;
    if (m.mpc) {
        const struct mpc_view *v = mpc_state();
        if (v->revision[MPC_AREA_NOTICE] != remote.revision[MPC_AREA_NOTICE]) {
            notice_at = v->revision[MPC_AREA_NOTICE] ? (now ? now : 1U) : 0;
            notice_presses = smk37_note_presses();
            notice_turns = smk37_knob_turns();
        }
        /* Playing or turning a knob takes the panel back. */
        else if (notice_presses != smk37_note_presses() || notice_turns != smk37_knob_turns())
            notice_at = 0;
        /* A setting changed on the keyboard is worth more than an old notice. */
        else if (m.status[0] && strcmp(m.status, shown.status))
            notice_at = 0;
        if (notice_at && now - notice_at >= NOTICE_MS) notice_at = 0;
        if (notice_at) {
            memcpy(m.notice, v->notice, sizeof m.notice);
            m.notice_colour = v->notice_colour;
        }
    } else {
        notice_at = 0;
    }
    if (now - started_at >= SPLASH_MS || m.chord[0] || m.notes[0] || m.status[0]) splash_over = 1;
    m.splash = !splash_over;
    if (m.mpc != shown.mpc || m.splash != shown.splash || m.help != shown.help) {
        dirty = (1U << BANDS) - 1U;
    } else if (m.help) {
        if (m.knob_bank != shown.knob_bank || mpc_state()->revision[MPC_AREA_KNOBS] != remote.revision[MPC_AREA_KNOBS])
            dirty = (1U << BANDS) - 1U;
    } else if (m.mpc) {
        const struct mpc_view *v = mpc_state();
        if (strcmp(m.status, shown.status) || m.mode != shown.mode) mark(152, 50);
        if (strcmp(m.header, shown.header) || v->revision[MPC_AREA_TRACK] != remote.revision[MPC_AREA_TRACK])
            mark(0, 62);
        if (v->revision[MPC_AREA_PARAM] != remote.revision[MPC_AREA_PARAM] ||
            strcmp(m.chord, shown.chord) || strcmp(m.notes, shown.notes) ||
            m.notice_colour != shown.notice_colour || memcmp(m.notice, shown.notice, sizeof m.notice))
            mark(62, 90);
        if (v->revision[MPC_AREA_MIXER] != remote.revision[MPC_AREA_MIXER]) mark(152, 50);
        if (v->revision[MPC_AREA_TRANSPORT] != remote.revision[MPC_AREA_TRANSPORT]) mark(202, 38);
    } else {
        if (strcmp(m.header, shown.header) || strcmp(m.flags, shown.flags)) mark(0, 29);
        if (strcmp(m.chord, shown.chord) || strcmp(m.notes, shown.notes)) mark(29, 167);
        if (strcmp(m.status, shown.status)) mark(196, 44);
    }
    shown = m;
    remote = *mpc_state();
}

/* Button LEDs show the modes that are on; REC and overdub follow the MPC. */
static void lights(void)
{
    unsigned flags = shown.mpc ? remote.flags : 0, pads = smk37_pads_down();
    unsigned leds = smk37_button_leds();
    if (flags & (MPC_RECORDING | MPC_OVERDUB)) leds |= 1U << SMK37_SEQ_REC;
    if (flags & MPC_PLAYING) leds |= 1U << SMK37_SEQ_PLAY;
    for (unsigned i = 0; i < SMK37_BUTTONS; ++i) smk37_led(i, !!(leds & (1U << i)));
    for (unsigned i = 0; i < 16; ++i) fm1_led_set(14 + i, !!(pads & (1U << i)));
}

/* The SDK build refuses firmware without these services. The old panel used
 * them; keep them linked although this screen has no menu for them yet. */
#ifndef FM1_HOST_TEST
extern char keep0[] __asm__("fm1_ble_set_role");
extern char keep1[] __asm__("fm1_ble_scan");
extern char keep2[] __asm__("fm1_ble_connect");
extern char keep3[] __asm__("fm1_ble_disconnect");
extern char keep4[] __asm__("fm1_ble_get_status");
extern char keep5[] __asm__("fm1_ble_get_device");
extern char keep6[] __asm__("fm1_bluetooth_configure");
extern char keep7[] __asm__("fm1_bluetooth_get_status");
extern char keep12[] __asm__("groove_tuning_capture");
extern char keep13[] __asm__("groove_tuning_apply");
extern char keep14[] __asm__("groove_project_apply_edit");
static char *const volatile sdk_services[] = {
    keep0, keep1, keep2, keep3, keep4, keep5, keep6, keep7, keep12, keep13, keep14};
#endif

void groove_screen_init(void)
{
    smk37_controls_reset();
    mpc_reset();
    memset(&shown, 0, sizeof shown);
    memset(&remote, 0, sizeof remote);
    seen_presses = seen_count = seen_last = 0;
    released_at = silent_at = status_at = started_at = splash_over = 0;
    fm1_controls_init();
    for (unsigned key = 0; key < 41; ++key) fm1_led_set(key, 0);
    fm1_screen_init();
#ifndef FM1_HOST_TEST
    (void)sdk_services[0];
#endif
    dirty = (1U << BANDS) - 1U;
}

/* Called by the SDK's control task. Reading the panel delivers its events. */
void groove_screen_control(void)
{
    struct fm1_controls panel;
    fm1_controls_read(&panel);
    smk37_controls_run(fm1_millis());
    /* One picture at a time: with new notes taken in halfway, the screen would
     * show the top of one chord over the bottom of another. */
    if (dirty) (void)mpc_poll(fm1_millis());
    else refresh(fm1_millis());
    lights();
    paint();
}

/* MIDI Machine Control used to drive the built-in sequencer. */
void groove_screen_mmc(unsigned command) { (void)command; }
