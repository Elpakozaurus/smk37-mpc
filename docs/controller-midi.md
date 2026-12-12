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
| Pads | notes from 36, 16 per bank A-D (PAD/STEP; SHIFT+PAD/STEP goes back) | 10 |
| Pad pressure | polyphonic aftertouch | 10 |
| Buttons | CC 20 + button number, 127 down and 0 up | 16 |

Button numbers: 0 SHIFT, 1 FADER BANK, 2 HOME, 3 SAVE, 4 OCT-, 5 OCT+,
6 ARP, 7 PAD/STEP, 8 SCL, 9 ENV/LFO, 10 GLO, 11 BT, 12 unconfirmed, 13 EDIT,
14 FX, 15 SEQ, 16 PLAY, 17 REC. Taken from the SDK's scanner tables; not yet
checked on a keyboard.

Faders and wheels send nothing until first moved after power on. Incoming notes
are ignored; the MPC screen uses SysEx (mpc-protocol.md).
