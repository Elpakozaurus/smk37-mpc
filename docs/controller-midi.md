# SMK-37 controller firmware: what it sends

The built-in instrument is silent. Everything below goes to USB and Bluetooth
MIDI. Channels are numbered from 1.

| Control | Message | Channel |
| --- | --- | --- |
| Keys | notes, 48-84 at octave 0, -3 to +3 with OCT- / OCT+ (both: reset) | 1 |
| Pitch wheel | pitch bend | 1 |
| Modulation wheel | CC 1 | 1 |
| Sustain pedal | CC 64 | 1 |
| Encoders 1-8 | CC 70-77, relative (1-63 up, 127-65 down) | 1 |
| Faders 1-4 | CC 20-23, or CC 24-27 after FADER BANK | 1 |
| Pads | notes from 36, 16 per bank A-D | 10 |
| Lower pad row on the control page | CC 40-47, 127 down and 0 up | 16 |
| Pad pressure | polyphonic aftertouch | 10 |
| Buttons | CC 20 + button number, 127 down and 0 up | 16 |

Button numbers: 0 SHIFT, 1 FADER BANK, 2 HOME, 3 SAVE, 4 OCT-, 5 OCT+,
6 ARP, 7 PAD/STEP, 8 SCL, 9 ENV/LFO, 10 GLO, 11 BT, 12 unconfirmed, 13 EDIT,
14 FX, 15 SEQ, 16 PLAY, 17 REC. Taken from the SDK's scanner tables; not yet
checked on a keyboard.

SHIFT with OCT- or OCT+ sends the buttons only and leaves the octave alone.

## With the MPC profile (mpc/SMK37 MPC)

| Control | In the MPC |
| --- | --- |
| PLAY, SHIFT+PLAY | play/pause from start, stop |
| REC, SHIFT+REC | record, overdub |
| SCL | loop on/off |
| EDIT, SHIFT+EDIT | undo, redo |
| SHIFT+OCT- / OCT+ | previous / next track |
| Encoders | Q-Links, finer with SHIFT |
| FX | encoders drive Q-Links 1-8 or 9-16 |
| Faders, both banks | volume of tracks 1-8; a fader acts once it reaches the current level |
| SEQ, SHIFT+SEQ | pad mode: MPC pads, clips, mute, rec arm |
| Pads in MPC pads mode | MPC pads, banks A-D |
| Control page: play, stop, record | play from here, stop, record (SHIFT: overdub) |
| Control page: back, forward | one bar back, forward |
| Control page: left, right | one TC step back, forward (SHIFT: previous, next track) |
| Control page: undo | undo (SHIFT: redo) |

PAD/STEP walks through bank A, the control page, then B, C and D; SHIFT+PAD/STEP
goes back. On the control page the lower pads follow the symbols printed under
them (CC 40 play, 41 the pause symbol used as stop, 42 record, 43 back, 44
forward, 45 left, 46 right, 47 undo) and the upper row does nothing. Which pad
row the scanner numbers first is not yet checked on a keyboard.

Faders and wheels send nothing until first moved after power on. Incoming notes
are ignored; the MPC screen uses SysEx (mpc-protocol.md).
