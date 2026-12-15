/* cc -std=c99 -O2 tools/test-relic-cycle.c -o /tmp/test-relic-cycle */
#include "../ap/ap_relic_cycle.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    const unsigned counts[3] = {15, 10, 7};
    ctr_relic_config c = {0};
    ctr_relic_cycle a, b, retry;
    c.seed = UINT32_MAX;
    c.interval_ms = 2000;
    c.min_ms = 500;
    c.max_ms = 10000;
    assert(!ctr_relic_cycle_init(&a, &c, 3, 0, counts));
    c.mode = CTR_RELIC_STATIC;
    for (int i = 0; i < 21; ++i) {
        c.weights[i] = 100000;
        assert(ctr_relic_cycle_init(&a, &c, 3, 0, counts));
        assert(a.value == i-10 && !ctr_relic_cycle_update(&a, &c, 960000));
        assert(a.value == i-10 && !a.warning);
        c.weights[i] = 0;
    }
    c.mode = CTR_RELIC_CYCLING;
    c.track_balanced = 1;
    for (int i = 0; i < 21; ++i) c.weights[i] = -1;
    assert(ctr_relic_cycle_init(&a, &c, 3, 2, counts));
    assert(a.cumulative[11] == 1500 && a.cumulative[12] == 2500 && a.cumulative[20] == 3200);
    c.weights[11] = 0;
    c.weights[0] = 2;
    assert(ctr_relic_cycle_init(&a, &c, 3, 2, counts));
    assert(a.cumulative[0] == 64 && a.cumulative[20] == 1764);
    for (int i = 0; i < 21; ++i) c.weights[i] = 0;
    assert(!ctr_relic_cycle_init(&a, &c, 3, 2, counts));
    c.track_balanced = 0;
    c.weights[11] = 90;
    c.weights[20] = 10;
    for (int mode = 0; mode < 4; ++mode) {
        c.behavior = mode;
        assert(ctr_relic_cycle_init(&a, &c, 3, 0, counts));
        assert(ctr_relic_cycle_init(&b, &c, 3, 1, counts));
        assert(ctr_relic_cycle_init(&retry, &c, 3, 0, counts));
        if (mode == CTR_RELIC_STAGGERED) assert(a.deadline != b.deadline);
        if (mode == CTR_RELIC_SIMULTANEOUS_INDIVIDUAL) assert(a.deadline == b.deadline && a.values != b.values);
        unsigned tens = 0;
        uint32_t start = 0;
        for (int i = 0; i < 20000; i++) {
            uint32_t t = a.deadline;
            int next = a.next, change = a.value != next;
            uint32_t lead = (t-start)/2;
            if (lead > 576) lead = 576;
            start = t;
            ctr_relic_cycle_update(&a, &c, t-lead-1);
            assert(!a.warning);
            ctr_relic_cycle_update(&a, &c, t-lead);
            assert(a.warning == change);
            assert(ctr_relic_cycle_update(&a, &c, t) == change);
            assert(!a.warning && a.value == next);
            assert(a.value == 1 || a.value == 10);
            tens += a.value == 10;
            assert(a.deadline-t >= 480 && a.deadline-t <= 9600);
            if (mode != CTR_RELIC_RANDOM_INTERVALS) assert(a.deadline-t == 1920);
            if (mode == CTR_RELIC_SIMULTANEOUS_SHARED) {
                ctr_relic_cycle_update(&b, &c, t);
                assert(!memcmp(&a, &b, sizeof a));
            }
            if (i%37 == 0) {
                ctr_relic_cycle_update(&retry, &c, t);
                assert(!memcmp(&a, &retry, sizeof a));
            }
        }
        assert(tens > 1800 && tens < 2200);
        printf("timing %d, 10-second outcomes %u/20000\n", mode, tens);
    }
    return 0;
}
