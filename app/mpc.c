/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "mpc.h"
#include <string.h>

/* One producer (MIDI routing task), one consumer (control task). A full queue
 * drops the newest frame; the MPC script repeats its state periodically. */
enum { QUEUE = 16 };
static struct { uint8_t length, bytes[MPC_MESSAGE_MAX]; } queue[QUEUE];
static volatile unsigned head, tail;
static struct mpc_view view;
static unsigned active;
static uint32_t last_seen, cable_seen;
static volatile unsigned cable_frames;
static unsigned cable_counted, cable;

static void barrier(void)
{
#ifndef FM1_HOST_TEST
    __asm__ volatile("csync" ::: "memory");
#endif
}

int mpc_receive(const uint8_t *m, size_t n)
{
    if (!m || n < 7 || m[0] != 0xf0 || m[1] != 0x7d || m[2] != 'M' || m[3] != 'P' || m[n - 1] != 0xf7)
        return 0;
    /* version, type, data */
    size_t length = n - 5;
    if (m[4] != 1 || length > MPC_MESSAGE_MAX) return 1;
    for (size_t i = 5; i < n - 1; ++i)
        if (m[i] & 0x80) return 1;
    unsigned at = head, next = (at + 1U) % QUEUE;
    if (next == tail) return 1;
    queue[at].length = (uint8_t)length;
    memcpy(queue[at].bytes, m + 4, length);
    barrier();
    head = next;
    return 1;
}

/* Copy text up to NUL or the end of the frame; returns bytes consumed. */
static unsigned take(char *out, unsigned size, const uint8_t *data, unsigned n)
{
    unsigned used = 0, at = 0;
    while (used < n && data[used]) {
        if (at + 1U < size) out[at++] = data[used] >= 32 && data[used] < 127 ? (char)data[used] : '?';
        ++used;
    }
    memset(out + at, 0, size - at);
    return used < n ? used + 1U : used;
}

static void changed(unsigned area) { ++view.revision[area]; }

static void apply(unsigned type, const uint8_t *d, unsigned n)
{
    if (type == MPC_TRACK && n >= 6) {
        /* number lo/hi, red, green, blue, track type, name */
        view.number = (uint16_t)(d[0] | (d[1] << 7));
        view.color = (uint16_t)(((d[2] >> 2) << 11) | ((d[3] >> 1) << 5) | (d[4] >> 2));
        view.type = d[5];
        take(view.track, sizeof view.track, d + 6, n - 6);
        changed(MPC_AREA_TRACK);
    } else if (type == MPC_PARAM && n >= 1) {
        /* Q-Link slot, name NUL value */
        view.slot = d[0];
        unsigned used = take(view.param, sizeof view.param, d + 1, n - 1);
        take(view.value, sizeof view.value, d + 1 + used, n - 1 - used);
        changed(MPC_AREA_PARAM);
    } else if (type == MPC_MIXER) {
        /* volume NUL preset */
        unsigned used = take(view.volume, sizeof view.volume, d, n);
        take(view.preset, sizeof view.preset, d + used, n - used);
        changed(MPC_AREA_MIXER);
    } else if (type == MPC_TRANSPORT && n >= 3) {
        /* flags, BPM x10 lo/hi, optional Time Correct ticks */
        view.tc_ticks = n > 3 ? d[3] : 0;
        view.flags = d[0];
        view.bpm10 = (uint16_t)(d[1] | (d[2] << 7));
        changed(MPC_AREA_TRANSPORT);
    } else if (type == MPC_NOTICE && n >= 1) {
        /* colour, first line NUL second line */
        view.notice_colour = d[0] < 6 ? d[0] : 0;
        unsigned used = take(view.notice[0], sizeof view.notice[0], d + 1, n - 1);
        take(view.notice[1], sizeof view.notice[1], d + 1 + used, n - 1 - used);
        changed(MPC_AREA_NOTICE);
    } else if (type == MPC_KNOB && n >= 3 && d[0] < 16) {
        /* knob, position, assigned, name */
        view.knob[d[0]].position = d[1];
        view.knob[d[0]].assigned = d[2];
        take(view.knob[d[0]].name, sizeof view.knob[d[0]].name, d + 3, n - 3);
        changed(MPC_AREA_KNOBS);
    } else if (type == MPC_PADS && n >= 50 && d[1] < MPC_MODES && (d[0] < 4 || d[0] == 127)) {
        /* bank (127: all four), pad mode, 16 x red green blue */
        view.pad_mode = d[1];
        for (unsigned bank = 0; bank < 4; ++bank)
            if (d[0] == 127 || d[0] == bank) memcpy(view.pad_rgb[bank], d + 2, sizeof view.pad_rgb[bank]);
        changed(MPC_AREA_PADS);
    }
}

int mpc_poll(uint32_t now)
{
    while (tail != head) {
        unsigned at = tail;
        barrier();
        unsigned type = queue[at].bytes[1], n = queue[at].length - 2U;
        if (type == MPC_BYE) {
            active = 0;
        } else {
            if (!active) memset(&view, 0, sizeof view);
            active = 1;
            last_seen = now;
            apply(type, queue[at].bytes + 2, n);
        }
        barrier();
        tail = (at + 1U) % QUEUE;
    }
    if (active && now - last_seen >= MPC_TIMEOUT_MS) active = 0;
    if (cable_counted != cable_frames) {
        cable_counted = cable_frames;
        cable = 1;
        cable_seen = now;
    } else if (cable && now - cable_seen >= MPC_CABLE_MS) {
        cable = 0;
    }
    return (int)active;
}

const struct mpc_view *mpc_state(void) { return &view; }
int mpc_active(void) { return (int)active; }
void mpc_cable_heard(void) { ++cable_frames; }
int mpc_cable(void) { return (int)cable; }

void mpc_reset(void)
{
    head = tail = active = cable = 0;
    cable_counted = cable_frames;
    memset(&view, 0, sizeof view);
}
