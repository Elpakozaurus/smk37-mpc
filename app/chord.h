/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
#ifndef FM1_CHORD_H
#define FM1_CHORD_H
#include <stdint.h>

enum { CHORD_NAME_SIZE = 16 };
/* Name the notes held together. notes[] may be in any order and repeat octaves.
 * Returns 0 for fewer than two different notes, 1 for a recognised chord or
 * interval, -1 when nothing matches (name is then empty). */
int chord_name(const uint8_t *notes, unsigned count, char name[CHORD_NAME_SIZE]);
const char *chord_note_name(unsigned note);
#endif
