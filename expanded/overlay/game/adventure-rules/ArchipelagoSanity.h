#pragma once
#include <common.h>

// Checks on weapon crates, Wumpa crates and loose Wumpa Fruit. The rules are the
// native client's own ap_hooks_sanity.c; ArchipelagoSanity.c connects them to this
// session. Without Archipelago every hook is an empty inline.
#if defined(CTR_EXPANDED_AP)
void AP_SanityLevelInstances(struct InstDef *defs, int count);
// Zero only when a computer racer must leave a fruit with an open check.
int AP_SanityPickup(struct Instance *inst, struct Driver *driver);
void AP_SanityTick(struct GameTracker *gGT);
// Each open check's number in the room's order. Off unless the player asks for it.
void AP_SanityDrawNumbers(void);
// How an instance's open check is coloured: enum NativeTint, zero for retail.
int ArchipelagoSanity_Tint(struct Instance *inst);
#else
static inline void AP_SanityLevelInstances(struct InstDef *defs, int count) { (void)defs; (void)count; }
static inline int AP_SanityPickup(struct Instance *inst, struct Driver *driver) { (void)inst; (void)driver; return 1; }
static inline void AP_SanityTick(struct GameTracker *gGT) { (void)gGT; }
#endif
