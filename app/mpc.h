/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#ifndef FM1_MPC_H
#define FM1_MPC_H
#include <stddef.h>
#include <stdint.h>

/* MPC companion screen. Protocol: docs/mpc-protocol.md.
 * F0 7D 'M' 'P' 01 type data... F7, all data bytes 7-bit, text ASCII. */
enum { MPC_PING = 0, MPC_TRACK = 1, MPC_PARAM = 2, MPC_MIXER = 3, MPC_TRANSPORT = 4, MPC_PADS = 5, MPC_NOTICE = 6, MPC_KNOB = 7, MPC_BYE = 0x7f };
enum { MPC_MODE_PADS, MPC_MODE_CLIPS, MPC_MODE_MUTE, MPC_MODE_ARM, MPC_MODE_SOLO, MPC_MODE_STOP, MPC_MODE_SCENES, MPC_MODES };
enum { MPC_PLAYING = 1, MPC_RECORDING = 2, MPC_OVERDUB = 4, MPC_LOOP = 8 };
/* Screen regions that are redrawn independently. */
enum { MPC_AREA_TRACK, MPC_AREA_PARAM, MPC_AREA_MIXER, MPC_AREA_TRANSPORT, MPC_AREA_PADS, MPC_AREA_NOTICE, MPC_AREA_KNOBS, MPC_AREAS };
enum { MPC_MESSAGE_MAX = 64, MPC_TIMEOUT_MS = 5000, MPC_CABLE_MS = 3000 };

struct mpc_view {
    uint16_t number, color, bpm10;
    uint8_t type, slot, flags;
    uint8_t tc_ticks; /* Time Correct in 24 PPQN ticks, 0: unknown or off */
    char track[21], param[21], value[13], volume[9], preset[21];
    uint8_t pad_mode;
    uint8_t pad_rgb[4][16][3]; /* per keyboard pad bank, 7 bits */
    uint8_t notice_colour;     /* 0 white, cyan, yellow, red, blue, green */
    char notice[2][13];
    struct { uint8_t position, assigned; char name[21]; } knob[16];
    uint16_t revision[MPC_AREAS];
};

/* MIDI routing task: returns 1 when the frame belongs to this protocol. */
int mpc_receive(const uint8_t *m, size_t n);
/* Control task: apply queued frames. Returns 1 while the MPC screen is shown. */
int mpc_poll(uint32_t now);
const struct mpc_view *mpc_state(void);
/* Whether the last mpc_poll() left the MPC screen shown. */
int mpc_active(void);
void mpc_reset(void);
/* MIDI routing task: a protocol frame came in over the USB cable. */
void mpc_cable_heard(void);
/* Whether the MPC has been talking over the cable within MPC_CABLE_MS. */
int mpc_cable(void);
#endif
