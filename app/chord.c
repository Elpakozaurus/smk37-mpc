/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#include "chord.h"
#include <string.h>

#define N(x) (1U << (x))
/* Intervals above the root as a 12-bit set. Order breaks ties between roots. */
static const struct { uint16_t set; char suffix[7]; } shapes[] = {
    {N(0)|N(4)|N(7), ""}, {N(0)|N(3)|N(7), "m"},
    {N(0)|N(4)|N(7)|N(10), "7"}, {N(0)|N(3)|N(7)|N(10), "m7"},
    {N(0)|N(4)|N(7)|N(11), "maj7"}, {N(0)|N(3)|N(6), "dim"}, {N(0)|N(4)|N(8), "aug"},
    {N(0)|N(5)|N(7), "sus4"}, {N(0)|N(2)|N(7), "sus2"},
    {N(0)|N(4)|N(7)|N(9), "6"}, {N(0)|N(3)|N(7)|N(9), "m6"},
    {N(0)|N(3)|N(6)|N(9), "dim7"}, {N(0)|N(3)|N(6)|N(10), "m7b5"},
    {N(0)|N(3)|N(7)|N(11), "mmaj7"}, {N(0)|N(5)|N(7)|N(10), "7sus4"},
    {N(0)|N(4)|N(8)|N(10), "aug7"}, {N(0)|N(4)|N(8)|N(11), "maj7#5"},
    {N(0)|N(4)|N(6)|N(10), "7b5"},
    {N(0)|N(2)|N(4)|N(7), "add9"}, {N(0)|N(2)|N(3)|N(7), "madd9"},
    {N(0)|N(4)|N(5)|N(7), "add11"},
    {N(0)|N(2)|N(4)|N(7)|N(10), "9"}, {N(0)|N(2)|N(4)|N(7)|N(11), "maj9"},
    {N(0)|N(2)|N(3)|N(7)|N(10), "m9"}, {N(0)|N(2)|N(4)|N(7)|N(9), "6/9"},
    {N(0)|N(1)|N(4)|N(7)|N(10), "7b9"}, {N(0)|N(3)|N(4)|N(7)|N(10), "7#9"},
    {N(0)|N(2)|N(4)|N(5)|N(7)|N(10), "11"}, {N(0)|N(2)|N(3)|N(5)|N(7)|N(10), "m11"},
    {N(0)|N(2)|N(4)|N(7)|N(9)|N(10), "13"},
    /* Common voicings that leave out the fifth. */
    {N(0)|N(4)|N(10), "7"}, {N(0)|N(3)|N(10), "m7"}, {N(0)|N(4)|N(11), "maj7"},
    {N(0)|N(2)|N(4)|N(10), "9"}, {N(0)|N(2)|N(3)|N(10), "m9"}, {N(0)|N(2)|N(4)|N(11), "maj9"},
    {N(0)|N(7), "5"},
};

const char *chord_note_name(unsigned note)
{
    static const char names[12][3] = {"C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B"};
    return names[note % 12U];
}

int chord_name(const uint8_t *notes, unsigned count, char name[CHORD_NAME_SIZE])
{
    unsigned set = 0, low = 255;
    name[0] = 0;
    for (unsigned i = 0; i < count; ++i) {
        set |= N(notes[i] % 12U);
        if (notes[i] < low) low = notes[i];
    }
    if (!(set & (set - 1U))) return 0;
    unsigned bass = low % 12U, root = 12, shape = 0;
    /* The lowest note is the root whenever it explains the chord; otherwise
     * the first shape in the table wins and the bass is written after "/". */
    for (unsigned s = 0; s < sizeof shapes / sizeof *shapes && root == 12; ++s) {
        unsigned turned = ((set >> bass) | (set << (12U - bass))) & 0xfffU;
        if (turned == shapes[s].set) { root = bass; shape = s; }
    }
    for (unsigned s = 0; s < sizeof shapes / sizeof *shapes && root == 12; ++s)
        for (unsigned r = 0; r < 12; ++r) {
            unsigned turned = ((set >> r) | (set << (12U - r))) & 0xfffU;
            if ((set & N(r)) && turned == shapes[s].set) { root = r; shape = s; break; }
        }
    if (root == 12) return -1;
    strcpy(name, chord_note_name(root));
    strcat(name, shapes[shape].suffix);
    if (root != bass) {
        strcat(name, "/");
        strcat(name, chord_note_name(bass));
    }
    return 1;
}
