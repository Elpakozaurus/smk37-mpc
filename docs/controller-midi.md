# SMK-37 controller firmware

The built-in instrument is silent. MIDI goes to USB and Bluetooth. Channels are
numbered from 1. Button names are the ones printed on the SMK-37 Pro.

## Buttons

| Button | Tap | Hold |
| --- | --- | --- |
| KNOB BANK | encoders 1-8 or 9-16 | |
| FADER BANK | faders 1-4 or 5-8 | |
| KNOB BANK + FADER BANK ("PAD BANK") | pads: A, B, C, D | |
| < and > | previous / next track | |
| OCT- and OCT+ | octave, -3 to +3; both: reset | |
| ARP | arpeggiator on/off | + key: arpeggiator setting |
| NOTE REPEAT | held pads retrigger at the arpeggiator rate | |
| SCALE | keys snap to the scale | + key: root; + pad 1-8: scale |
| CHORD | one key plays a chord | + keys: store that chord shape |
| GLOBE | | + key: channel, track, scale root, reset |
| BT | Bluetooth on/off | |
| PATCH | pads to the control page and back | |
| PARA | help screen: the eight knobs, where they stand and what they turn | |
| FX | MPC undo | + GLOBE: redo |
| SEQ | MPC pad mode: pads, clips, scenes, mute, solo, rec arm, clip stop; from the control page it only returns to the current mode | |
| SEQ PLAY | MPC play / stop | + GLOBE: play from the start |
| SEQ REC | MPC record | + GLOBE: overdub |

ARP held, upper printed row under the keys: UP, DOWN, INCL, EXCL, RAND, ORDER,
REPEAT (1-4), OCT+ (1-4 octaves), LATCH, GATE+, GATE-, TAP, SWING+, SWING-,
TEMPO+, TEMPO-, SYNC; RATE 1/4 to 1/32T under the keys marked so. SYNC follows
incoming MIDI clock, or the MPC tempo while its screen is shown; it is on after
power on.

GLOBE held, lower printed row: CHN 1-16 (channel of keys, wheels and pedal), SC
C-B (scale root), RESET. PRE 1-8 select a track of the MPC's current eight.

Scales: major, minor, harmonic minor, dorian, mixolydian, major pentatonic,
minor pentatonic, blues. With no stored shape CHORD plays a major triad, or the
scale's triad while SCALE is on.

## Control page (PATCH)

| Pads | Left to right |
| --- | --- |
| Lower row, as printed | play start, stop (the pause symbol), overdub, one bar back, one bar forward, fine step back, fine step forward, undo |
| Upper row | play, Q-Link rows/columns, record, metronome, loop, stop all clips, tap tempo, redo |

While the MPC talks to the keyboard over the USB cable, keys, pads and controls
are not sent over Bluetooth as well; three seconds after it stops, they are.

In clips mode < and > move the clip matrix frame one scene up or down, and one
track sideways while GLOBE is held; otherwise they select the previous or next
track.

In scenes mode each pad launches a scene in the scene's own colour, from the
left pad of the upper row, then the lower row; < and > move by one scene.

Pads are numbered from the lower left, as on the MPC. GLOBE + pad 1 toggles full
level and GLOBE + pad 2 toggles 16 levels, on any pad page.

## Messages

| Control | Message | Channel |
| --- | --- | --- |
| Keys | notes, 48-84 at octave 0 | 1, or as set with GLOBE |
| Pitch wheel, modulation, sustain | bend, CC 1, CC 64 | as keys |
| Encoders | CC 70-85, relative (1-63 up, 127-65 down) | 1 |
| Faders | CC 20-27 | 1 |
| Pads | notes from 36, 16 per bank A-D; polyphonic aftertouch | 10 |
| Buttons | CC 20 + button number, 127 down and 0 up | 16 |
| Control page pads, FX, SEQ PLAY, SEQ REC | CC 40-55, 127 down and 0 up | 16 |
| GLOBE + PRE 1-8 | CC 60-67, 127 | 16 |
| Pad bank picked, MPC connected | CC 68, 127: leave the SEQ mode, SEQ returns to it | 16 |

Button numbers, the panel read left to right: 0 KNOB BANK, 1 FADER BANK, 2 <,
3 >, 4 OCT-, 5 OCT+, 6 ARP, 7 NOTE REPEAT, 8 SCALE, 9 CHORD, 10 GLOBE, 11 BT,
12 PLAY, 13 STOP, 14 REC, 15 SEQ, 16 SEQ PLAY, 17 SEQ REC. PATCH (12) sends
nothing, nor does PARA (13); FX, SEQ PLAY and SEQ REC send the control page CCs.

Faders and wheels send nothing until first moved after power on. Incoming notes
are ignored; the MPC screen uses SysEx (mpc-protocol.md).

## With the MPC profile (mpc/SMK37 MPC)

Encoders 1-4 are the bottom Q-Link row, 5-8 the row above (or, after the
rows/columns pad, down the left column and down the next one);
the second knob bank the upper two. Clips mode shows two scenes of eight tracks,
the upper pad row being the upper scene. Note repeat and the arpeggiator take the MPC's Time
Correct value while SYNC is on (it is after power on), and the RATE keys do
nothing then. With SYNC off the step and the tempo are the keyboard's own. Faders set the volume of tracks 1-8; a fader acts
once it reaches the current level. Pads are MPC pads A-D, or clips, or one of
mute (yellow, pale when muted), solo (blue), rec arm (red) and clip stop
(green) for the first 16 tracks (SEQ). The transport buttons, track arrows and control
page do what their names say.

On the keyboard screen any pad mode other than the MPC pads is a banner in the
colour the pads have: clips, mute, solo, rec arm, clip stop.
