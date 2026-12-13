# MPC screen protocol, version 1

Messages from the MPC controller script to the SMK-37, sent over any MIDI input
the firmware accepts SysEx on.

    F0 7D 4D 50 01 <type> <data...> F7

- `7D` is the MIDI non-commercial ID, `4D 50` spells "MP", `01` is the version.
- Every data byte is 7-bit. Text is ASCII; the sender replaces other
  characters with `?`. Strings are separated by one `00` byte.
- `<type>` plus data is at most 63 bytes. Longer frames are ignored.

| Type | Name | Data | Shown |
| --- | --- | --- | --- |
| `00` | ping | none | nothing; keeps the MPC screen on |
| `01` | track | number lo, number hi, red, green, blue (0-127), track type, name (20) | colour bar, number, name |
| `02` | parameter | Q-Link slot, name (20), `00`, value (12) | large name and value |
| `03` | mixer | volume (8), `00`, preset name (20) | volume and preset |
| `04` | transport | flags, BPM x10 lo, BPM x10 hi, Time Correct in 24 PPQN ticks (0: off) | play/stop, rec, loop, tempo; the ticks set the arpeggiator rate |
| `05` | pads | bank (0-3, or 127 for all), pad mode (0 MPC pads, 1 clips, 2 mute, 3 rec arm, 4 solo, 5 clip stop, 6 scenes), 16 x red, green, blue (0-127) | pad LEDs, mode in the header |
| `06` | notice | colour (0 white on black, 1 cyan, 2 yellow, 3 red, 4 blue, 5 green), line (12), `00`, line (12) | first line as a name, second large, in the parameter panel for 5 s or until a key or knob is used |
| `07` | knob | knob (0-15), position (0-127), 1 if assigned, name (20) | the knob help screen (PARA) |
| `7F` | bye | none | returns to the normal screen |

Numbers in brackets are the longest text kept. Transport flags: 1 playing,
2 recording, 4 overdub, 8 loop. "lo, hi" is 7 bits each, low part first.

The first message switches the keyboard to the MPC screen. It returns to the
normal screen on `bye`, or after 5 seconds without any message, so the script
must send `ping` about once a second when nothing changes. The keyboard can
queue 7 frames; the script should not send longer bursts, and should repeat its
whole state every few seconds in case one was lost.
