/* Host test: cc -DFM1_HOST_TEST -Iapp -Wall -Wextra -Werror app/mpc.c tests/mpc_test.c */
#include "mpc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static int send(unsigned type, const void *data, unsigned n)
{
    uint8_t m[128] = {0xf0, 0x7d, 'M', 'P', 1, (uint8_t)type};
    if (n) memcpy(m + 6, data, n);
    m[6 + n] = 0xf7;
    return mpc_receive(m, n + 7);
}

int main(void)
{
    mpc_reset();
    assert(!mpc_poll(0));

    /* Frames of other protocols are left to their owners. */
    const uint8_t other[] = {0xf0, 0x7d, 'F', 'M', 2, 0, 0, 0xf7};
    assert(!mpc_receive(other, sizeof other) && !mpc_poll(0));

    const uint8_t track[] = {5, 1, 127, 0, 0, 2, 'D', 'r', 'u', 'm', ' ', '0', '0', '1'};
    assert(send(MPC_TRACK, track, sizeof track));
    assert(mpc_poll(100));
    const struct mpc_view *v = mpc_state();
    assert(v->number == 133 && v->color == 0xf800 && v->type == 2);
    assert(!strcmp(v->track, "Drum 001") && v->revision[MPC_AREA_TRACK] == 1);

    const uint8_t param[] = {3, 'C', 'u', 't', 'o', 'f', 'f', 0, '4', '2', ' ', '%'};
    assert(send(MPC_PARAM, param, sizeof param));
    const uint8_t mixer[] = {'-', '6', '.', '0', 0, 'P', 'a', 'd'};
    assert(send(MPC_MIXER, mixer, sizeof mixer));
    const uint8_t transport[] = {MPC_PLAYING | MPC_LOOP, 1200 & 127, 1200 >> 7};
    assert(send(MPC_TRANSPORT, transport, sizeof transport));
    assert(mpc_poll(200));
    assert(v->slot == 3 && !strcmp(v->param, "Cutoff") && !strcmp(v->value, "42 %"));
    assert(!strcmp(v->volume, "-6.0") && !strcmp(v->preset, "Pad"));
    assert(v->flags == 9 && v->bpm10 == 1200);

    /* Long and unterminated text is cut; truncated frames are harmless. */
    uint8_t wide[46];
    memset(wide, 'x', sizeof wide);
    assert(send(MPC_PARAM, wide, sizeof wide));
    assert(mpc_poll(300) && strlen(v->param) == 20 && !v->value[0]);
    assert(send(MPC_TRACK, track, 3) && send(MPC_TRANSPORT, transport, 1) && send(MPC_PARAM, 0, 0));
    assert(mpc_poll(300) && v->number == 133 && v->bpm10 == 1200);

    /* Oversized, wrong version and 8-bit frames are ignored. */
    uint8_t big[60] = {0};
    assert(send(MPC_PING, big, sizeof big) && send(MPC_PING, "\x80", 1));
    const uint8_t v2[] = {0xf0, 0x7d, 'M', 'P', 2, 0, 0xf7};
    assert(mpc_receive(v2, sizeof v2));

    /* Timeout, including millisecond wrap, and a fresh state afterwards. */
    assert(send(MPC_PING, 0, 0) && mpc_poll(0xfffffff0U));
    assert(mpc_poll(100) && !mpc_poll(0xfffffff0U + MPC_TIMEOUT_MS));
    assert(send(MPC_PING, 0, 0) && mpc_poll(9000) && !v->track[0] && !v->bpm10);
    assert(send(MPC_BYE, 0, 0) && !mpc_poll(9001));

    /* A full queue drops extra frames and keeps working. */
    for (unsigned i = 0; i < 20; ++i) assert(send(MPC_PING, 0, 0));
    assert(mpc_poll(10000));
    assert(send(MPC_BYE, 0, 0) && !mpc_poll(10001));
    puts("mpc: all checks passed");
    return 0;
}
