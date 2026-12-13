/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "arp.h"
#include <string.h>

struct arp_settings arp;

/* Held notes in the order they were added. "down" counts physical holders, so
 * latch can keep a note after it was released. */
static struct { uint8_t channel, note, velocity, down; } pool[ARP_NOTES];
static unsigned count, position, repeated, running;
static arp_output *out;
static struct { uint8_t channel, note, on; } sounding;
static uint32_t next_us, off_us, seed, clock_seen_ms;
static unsigned host_rate, host_bpm10, swung, clock_used, clock_left, off_ticks;
static volatile uint32_t clock_ticks;

static const uint8_t ticks_per_step[ARP_RATES] = {24, 16, 12, 8, 6, 4, 3, 2};

const char *arp_mode_name(unsigned mode)
{
    static const char *const names[ARP_MODES] = {"UP", "DOWN", "INCL", "EXCL", "RAND", "ORDER"};
    return names[mode % ARP_MODES];
}
const char *arp_rate_name(unsigned rate)
{
    static const char *const names[ARP_RATES] = {"1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/32T"};
    return names[rate % ARP_RATES];
}

static void silence(void)
{
    if (sounding.on) out(sounding.channel, sounding.note, 0);
    sounding.on = 0;
}

void arp_reset(arp_output *output)
{
    out = output;
    arp = (struct arp_settings){.octaves = 1, .repeats = 1, .gate = 50, .swing = 50, .rate = 4, .sync = 1, .bpm = 120};
    count = position = repeated = running = swung = 0;
    sounding.on = 0;
    host_bpm10 = 0;
    host_rate = ARP_RATES;
    clock_ticks = clock_used = clock_left = off_ticks = 0;
    clock_seen_ms = 0;
    seed = 0x2545f491U;
}

static void drop(unsigned at)
{
    memmove(pool + at, pool + at + 1, (--count - at) * sizeof *pool);
}

void arp_add(unsigned channel, unsigned note, unsigned velocity)
{
    /* With latch, a press after everything was let go starts a new set. */
    unsigned held = 0;
    for (unsigned i = 0; i < count; ++i) held += pool[i].down;
    if (arp.latch && !held) count = position = repeated = 0;
    for (unsigned i = 0; i < count; ++i)
        if (pool[i].note == note && pool[i].channel == channel) {
            ++pool[i].down;
            return;
        }
    if (count == ARP_NOTES) return;
    pool[count].channel = (uint8_t)channel;
    pool[count].note = (uint8_t)note;
    pool[count].velocity = (uint8_t)velocity;
    pool[count].down = 1;
    ++count;
}

void arp_remove(unsigned channel, unsigned note)
{
    for (unsigned i = 0; i < count; ++i)
        if (pool[i].note == note && pool[i].channel == channel && pool[i].down) {
            if (!--pool[i].down && !arp.latch) drop(i);
            return;
        }
}

void arp_clear(void)
{
    silence();
    count = position = repeated = 0;
}

void arp_set_latch(unsigned on)
{
    arp.latch = (uint8_t)on;
    if (!on)
        for (unsigned i = count; i--;)
            if (!pool[i].down) drop(i);
}

void arp_host_tempo(unsigned bpm10) { host_bpm10 = bpm10; }
void arp_host_rate(unsigned ticks)
{
    if (!ticks) host_rate = ARP_RATES;
    for (unsigned i = 0; i < ARP_RATES; ++i)
        if (ticks_per_step[i] == ticks) host_rate = i;
}
int arp_rate_locked(void) { return arp.sync && host_rate < ARP_RATES; }
unsigned arp_step_rate(void) { return arp_rate_locked() ? host_rate : arp.rate % ARP_RATES; }
void arp_midi_clock(void) { ++clock_ticks; }

/* The step's note: an index into the pool sorted by pitch, or as played. */
static void pick(unsigned step, unsigned *channel, unsigned *note, unsigned *velocity)
{
    uint8_t order[ARP_NOTES];
    for (unsigned i = 0; i < count; ++i) {
        unsigned j = i;
        if (arp.mode != ARP_ORDER)
            for (; j && pool[order[j - 1]].note > pool[i].note; --j) order[j] = order[j - 1];
        order[j] = (uint8_t)i;
    }
    unsigned length = count * arp.octaves, at;
    if (arp.mode == ARP_RAND) {
        seed ^= seed << 13;
        seed ^= seed >> 17;
        seed ^= seed << 5;
        at = seed % length;
    } else if (arp.mode == ARP_INCL) { /* both ends twice */
        at = step % (2U * length);
        if (at >= length) at = 2U * length - 1U - at;
    } else if (arp.mode == ARP_EXCL) {
        at = length > 1 ? step % (2U * length - 2U) : 0;
        if (at >= length) at = 2U * length - 2U - at;
    } else {
        at = step % length;
        if (arp.mode == ARP_DOWN) at = length - 1U - at;
    }
    unsigned n = order[at % count], pitch = pool[n].note + 12U * (at / count);
    while (pitch > 127) pitch -= 12;
    *channel = pool[n].channel;
    *note = pitch;
    *velocity = pool[n].velocity;
}

static void play_step(void)
{
    silence();
    if (!count) return;
    unsigned channel, note, velocity;
    pick(position, &channel, &note, &velocity);
    if (++repeated >= arp.repeats) {
        repeated = 0;
        ++position;
    }
    out(channel, note, velocity);
    sounding.channel = (uint8_t)channel;
    sounding.note = (uint8_t)note;
    sounding.on = 1;
}

int arp_run(uint32_t now)
{
    uint32_t us = now * 1000U, ticks = clock_ticks, fresh = ticks - clock_used;
    clock_used = ticks;
    if (fresh) clock_seen_ms = now ? now : 1U; /* not now | 1: that can be ahead */
    unsigned per = ticks_per_step[arp_step_rate()];
    if (arp.sync && clock_seen_ms && now - clock_seen_ms < 500U) {
        /* Follow incoming MIDI clock. */
        if (off_ticks && fresh) {
            off_ticks = off_ticks > fresh ? off_ticks - fresh : 0;
            if (!off_ticks) silence();
        }
        if (!fresh) return 0;
        if (clock_left > fresh) {
            clock_left -= fresh;
            return 0;
        }
        clock_left = per;
        running = 0;
        play_step();
        off_ticks = per * arp.gate / 100U;
        if (!off_ticks) off_ticks = 1;
        return 1;
    }
    unsigned bpm10 = arp.sync && host_bpm10 ? host_bpm10 : arp.bpm * 10U;
    uint32_t step_us = (uint32_t)(600000000ULL / bpm10) * per / 24U;
    if (!running) { /* The first step sounds at once. */
        running = 1;
        swung = 0;
        next_us = us;
    }
    if (sounding.on && arp.gate < 100 && (int32_t)(us - off_us) >= 0) silence();
    if ((int32_t)(us - next_us) < 0) return 0;
    /* Swing lengthens the first of each pair of steps and shortens the second. */
    uint32_t length = step_us / 50U * (swung ? 100U - arp.swing : arp.swing);
    swung ^= 1;
    next_us += length;
    if ((int32_t)(us - next_us) >= 0) next_us = us + length;
    play_step();
    off_us = us + length / 100U * arp.gate;
    return 1;
}
