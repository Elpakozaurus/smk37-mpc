/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#ifndef FM1_ARP_H
#define FM1_ARP_H
#include <stdint.h>

/* Arpeggiator and the step clock it shares with note repeat. Control task only,
 * except arp_midi_clock(). */
enum { ARP_UP, ARP_DOWN, ARP_INCL, ARP_EXCL, ARP_RAND, ARP_ORDER, ARP_MODES };
enum { ARP_RATES = 8, ARP_NOTES = 24 };

struct arp_settings {
    uint8_t mode, octaves, repeats, latch, gate, swing, rate, sync;
    uint16_t bpm;
};
extern struct arp_settings arp;

typedef void arp_output(unsigned channel, unsigned note, unsigned velocity);

void arp_reset(arp_output *output);
void arp_add(unsigned channel, unsigned note, unsigned velocity);
void arp_remove(unsigned channel, unsigned note);
void arp_clear(void);
void arp_set_latch(unsigned on);
/* MPC tempo x10 while its screen protocol runs, else 0. */
void arp_host_tempo(unsigned bpm10);
/* MPC Time Correct as 24 PPQN ticks, 0 while unknown or off. With SYNC on it
 * sets the step and arp.rate is not used; a value with no matching rate keeps
 * the last one that had it. */
void arp_host_rate(unsigned ticks);
/* The rate in use: the MPC's while arp_rate_locked(), else arp.rate. */
unsigned arp_step_rate(void);
int arp_rate_locked(void);
void arp_midi_clock(void); /* one incoming 0xF8, any task */
/* Returns 1 on the passes where a new step starts (note repeat follows it). */
int arp_run(uint32_t now);
const char *arp_mode_name(unsigned mode);
const char *arp_rate_name(unsigned rate);
#endif
