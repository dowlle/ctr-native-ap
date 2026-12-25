#pragma once

#include <stdbool.h>
struct Driver;

// Called only at the two inventory edges. Use the already sampled roulette
// value for replacements and the original held ID for committed shots.
bool APWeapons_Filter(const struct Driver *driver);
int APWeapons_Roll(struct Driver *driver, int rolled, unsigned rng);
int APWeapons_Grant(struct Driver *driver, int requested);
int APWeapons_Cap(struct Driver *driver, int proposed, unsigned rng);
void APWeapons_Use(struct Driver *driver, int heldItemID);
