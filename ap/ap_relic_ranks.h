#ifndef AP_RELIC_RANKS_H
#define AP_RELIC_RANKS_H

// Keep in step with worlds/ctr/relic_ranks.py. Zero disables the gate.
static inline int AP_StatMinimum(int profile, int axis)
{
    static const int ranks[6][3] = {
        {0,0,0}, {1,1,1}, {1,1,0}, {2,2,1}, {3,3,2}, {1,1,2}
    };
    return ranks[profile][axis];
}
#endif
