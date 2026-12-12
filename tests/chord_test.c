/* cc -Iapp -Wall -Wextra -Werror app/chord.c tests/chord_test.c */
#include "chord.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check(const char *expected, int result, const uint8_t *notes, unsigned count)
{
    char name[CHORD_NAME_SIZE];
    int r = chord_name(notes, count, name);
    if (r != result || strcmp(name, expected)) {
        printf("expected '%s' (%d), got '%s' (%d)\n", expected, result, name, r);
        assert(0);
    }
}
#define CHORD(text, ...) do { const uint8_t n[] = {__VA_ARGS__}; check(text, 1, n, sizeof n); } while (0)

int main(void)
{
    CHORD("C", 60, 64, 67);
    CHORD("Cm", 60, 63, 67);
    CHORD("C/E", 64, 67, 72);
    CHORD("C/G", 55, 60, 64);
    CHORD("Am7", 57, 60, 64, 67);
    CHORD("C6", 60, 64, 67, 69);           /* same notes, C in the bass */
    CHORD("G7", 55, 59, 62, 65);
    CHORD("G7/F", 53, 55, 59, 62);
    CHORD("Cmaj7", 60, 64, 67, 71);
    CHORD("F#m7b5", 54, 57, 60, 64);
    CHORD("Bbdim7", 58, 61, 64, 67);
    CHORD("Csus4", 60, 65, 67);
    CHORD("Csus2", 60, 62, 67);
    CHORD("Caug", 60, 64, 68);
    CHORD("Dm9", 50, 53, 57, 60, 64);
    CHORD("C13", 48, 52, 55, 58, 62, 69);
    CHORD("E7", 52, 56, 62);               /* no fifth */
    CHORD("C5", 48, 55, 60);
    CHORD("C", 72, 48, 64, 67, 76);        /* any order, doubled octaves */
    const uint8_t one[] = {60, 72};
    check("", 0, one, 2);
    check("", 0, one, 0);
    const uint8_t cluster[] = {60, 61, 62, 63};
    check("", -1, cluster, 4);
    puts("chord: all checks passed");
    return 0;
}
