#pragma once
#include <common.h>

// Numbered, cycling and progressive time crates in a hosted Relic Race. The
// rules are the native client's own ap_relic_runtime.c. Without Archipelago
// every hook is an empty inline.
#if defined(CTR_EXPANDED_AP)
void AP_RelicRuntimeReset(void);
void AP_RelicRuntimeTick(struct GameTracker *game);
int AP_RelicRuntimeActive(void);
int AP_RelicRuntimeHit(struct GameTracker *game, struct Driver *driver, struct Instance *inst);
int AP_RelicPickupLabel(char *text, int capacity, int value);
// Whether the race being loaded needs the 21 numbered crate models.
bool ArchipelagoSession_NumbersCrates(void);
// The time that is still frozen, for the race clock's label row.
bool ArchipelagoSession_FreezeLabel(const struct GameTracker *game, const struct Driver *driver, char *text, int size);
void LOAD_ResetNumberedCrates(void);
#else
static inline void AP_RelicRuntimeReset(void) {}
static inline void AP_RelicRuntimeTick(struct GameTracker *game) { (void)game; }
static inline int AP_RelicRuntimeActive(void) { return 0; }
static inline int AP_RelicRuntimeHit(struct GameTracker *game, struct Driver *driver, struct Instance *inst) { (void)game; (void)driver; (void)inst; return 0; }
static inline int AP_RelicPickupLabel(char *text, int capacity, int value) { (void)text; (void)capacity; (void)value; return 0; }
static inline void LOAD_ResetNumberedCrates(void) {}
#endif
