/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#ifndef SMK37_CONTROLS_H
#define SMK37_CONTROLS_H
#include "fm1.h"

enum { SMK37_BUTTON, SMK37_KEY, SMK37_PRESSURE, SMK37_PAD,
       SMK37_ENCODER, SMK37_COMBINATION, SMK37_PEDAL, SMK37_FADER };
/* Button numbers from the scanner: the panel read left to right, block by
 * block, with the names printed on the SMK-37 Pro. LED numbers are the same. */
enum { SMK37_KNOB_BANK, SMK37_FADER_BANK, SMK37_PREV, SMK37_NEXT, SMK37_OCT_DOWN, SMK37_OCT_UP,
       SMK37_ARP, SMK37_NOTE_REPEAT, SMK37_SCALE, SMK37_CHORD, SMK37_GLOBE, SMK37_BT,
       SMK37_PLAY, SMK37_STOP, SMK37_REC, SMK37_SEQ, SMK37_SEQ_PLAY, SMK37_SEQ_REC, SMK37_BUTTONS };
/* Lower pad row on the control page, as printed under it, then the upper row. */
enum { SMK37_T_PLAY_START, SMK37_T_STOP, SMK37_T_OVERDUB, SMK37_T_BACK, SMK37_T_FORWARD,
       SMK37_T_LEFT, SMK37_T_RIGHT, SMK37_T_UNDO,
       SMK37_T_PLAY, SMK37_T_QLINK, SMK37_T_REC, SMK37_T_METRONOME, SMK37_T_LOOP,
       SMK37_T_STOP_CLIPS, SMK37_T_TAP, SMK37_T_REDO, SMK37_TRANSPORTS };

void smk37_controls_reset(void);
void smk37_control_event(unsigned kind, unsigned id, int value);
void smk37_controls_snapshot(struct fm1_controls *out);
void smk37_controls_panic(void);
/* Run the arpeggiator and send queued MIDI; call from the control task. */
void smk37_controls_run(uint32_t now);

/* State shown on the screen and the LEDs. */
unsigned smk37_held_notes(uint8_t notes[37]);
unsigned smk37_note_presses(void);   /* grows on every key press */
unsigned smk37_help(void);           /* the knob help screen is asked for */
unsigned smk37_knob_bank(void);
unsigned smk37_knob_turns(void);     /* grows on every knob step */
int smk37_octave(void);
unsigned smk37_pad_bank(void);
unsigned smk37_pad_transport(void);  /* 1: pads are control buttons */
unsigned smk37_pads_down(void);      /* bit per pad */
unsigned smk37_button_leds(void);    /* bit per button, the modes that are on */
/* The control touched last, in words; revision grows with each change. */
const char *smk37_status(unsigned *revision);

/* Board LED interface. */
unsigned smk37_screen_pad_key(unsigned pad);
uint32_t smk37_pad_color(unsigned pad, unsigned lit);
void smk37_led(unsigned id, unsigned state);
#endif
