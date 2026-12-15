#ifndef AP_RELIC_CONFIG_H
#define AP_RELIC_CONFIG_H

#include <stdint.h>

enum { CTR_RELIC_OFF, CTR_RELIC_STATIC, CTR_RELIC_CYCLING };
enum { CTR_RELIC_STAGGERED, CTR_RELIC_SIMULTANEOUS_INDIVIDUAL,
       CTR_RELIC_SIMULTANEOUS_SHARED, CTR_RELIC_RANDOM_INTERVALS };

typedef struct {
    int mode, behavior;
    int interval_ms, min_ms, max_ms;
    uint32_t seed;
    int track_balanced;
    int weights[21]; /* index = seconds of benefit + 10, -1 inherits track share */
    uint32_t upgrade_seed;
    int levels, received;
} ctr_relic_config;

/* Each permanent quarter of the layout keeps its place across all cycles. */
static inline int ctr_relic_reward(int original, int quarter, int rank)
{
    int bonus = (rank >= 3 || (rank == 2 && quarter < 2) || (rank == 1 && quarter == 0))
              + ((rank == 4 && quarter == 0) || (rank == 5 && quarter < 2));
    return original + bonus > 10 ? 10 : original + bonus;
}

#endif
