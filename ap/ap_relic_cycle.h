#ifndef AP_RELIC_CYCLE_H
#define AP_RELIC_CYCLE_H

#include "ap_relic_config.h"
#include <string.h>

/* State belongs to a placed box, never to a frame, player or pickup order.
 * The runner supplies unpaused simulation time since green, at 960 Hz. */
typedef struct {
    uint32_t values, delays, deadline, interval;
    int value, next, warning;
    uint64_t cumulative[21];
} ctr_relic_cycle;

static inline uint32_t ctr_relic_mix(uint32_t x)
{
    x ^= x >> 16;
    x *= UINT32_C(0x7feb352d);
    x ^= x >> 15;
    x *= UINT32_C(0x846ca68b);
    return x ^ (x >> 16);
}

/* Rejection sampling keeps arbitrary integer weights proportional. */
static inline uint64_t ctr_relic_draw(uint32_t *stream, uint64_t limit)
{
    uint64_t r, threshold = (0 - limit) % limit;
    do {
        *stream += UINT32_C(0x9e3779b9);
        r = (uint64_t)ctr_relic_mix(*stream) << 32;
        *stream += UINT32_C(0x9e3779b9);
        r |= ctr_relic_mix(*stream);
    } while (r < threshold);
    return r % limit;
}

static inline int ctr_relic_pick(ctr_relic_cycle *s)
{
    uint64_t r = ctr_relic_draw(&s->values, s->cumulative[20]);
    int i = 0;
    while (r >= s->cumulative[i]) ++i;
    return i - 10;
}

static inline uint32_t ctr_relic_ticks(unsigned ms)
{
    return (ms * 24u + 12u) / 25u;
}

static inline unsigned ctr_relic_delay(ctr_relic_cycle *s, const ctr_relic_config *cfg)
{
    if (cfg->behavior != CTR_RELIC_RANDOM_INTERVALS)
        return ctr_relic_ticks(cfg->interval_ms);
    unsigned low = ctr_relic_ticks(cfg->min_ms), high = ctr_relic_ticks(cfg->max_ms);
    return low + (unsigned)ctr_relic_draw(&s->delays, high - low + 1);
}

static inline int ctr_relic_cycle_init(ctr_relic_cycle *s, const ctr_relic_config *cfg,
                                       unsigned track, unsigned index, const unsigned counts[3])
{
    uint64_t count = (uint64_t)counts[0] + counts[1] + counts[2], total = 0;
    memset(s, 0, sizeof(*s));
    if (!cfg->mode || !count) return 0;
    for (int i = 0; i < 21; i++) {
        int weight = cfg->weights[i];
        if (weight >= 0)
            total += (cfg->track_balanced ? count : 1) * weight;
        else if (i >= 11 && i <= 13)
            total += (uint64_t)counts[i - 11] * 100;
        s->cumulative[i] = total;
    }
    if (!total) return 0;
    uint32_t key = ctr_relic_mix(ctr_relic_mix(cfg->seed) ^ track);
    if (cfg->mode == CTR_RELIC_CYCLING && cfg->behavior == CTR_RELIC_SIMULTANEOUS_SHARED)
        index = 0;
    s->values = ctr_relic_mix(key ^ index);
    s->delays = ctr_relic_mix(s->values ^ UINT32_C(0x8c3c010d));
    s->value = ctr_relic_pick(s);
    if (cfg->mode == CTR_RELIC_CYCLING) {
        s->next = ctr_relic_pick(s);
        s->deadline = ctr_relic_delay(s, cfg);
        /* Give every first change a full warning window. */
        if (cfg->behavior == CTR_RELIC_STAGGERED)
            s->deadline += (uint32_t)ctr_relic_draw(&s->delays, s->deadline);
        s->interval = s->deadline;
    }
    return 1;
}

static inline int ctr_relic_cycle_update(ctr_relic_cycle *s, const ctr_relic_config *cfg,
                                         unsigned elapsed_ticks)
{
    if (cfg->mode != CTR_RELIC_CYCLING || !s->deadline) return 0;
    int old = s->value, warning = s->warning;
    while ((int32_t)(elapsed_ticks - s->deadline) >= 0) {
        s->value = s->next;
        s->next = ctr_relic_pick(s);
        s->interval = ctr_relic_delay(s, cfg);
        s->deadline += s->interval;
    }
    /* Up to 0.6 seconds, leaving at least half of each roll unlit. */
    uint32_t lead = s->interval < 1152 ? s->interval / 2 : 576;
    s->warning = s->next != s->value && s->deadline - elapsed_ticks <= lead;
    return old != s->value || warning != s->warning;
}

#endif
