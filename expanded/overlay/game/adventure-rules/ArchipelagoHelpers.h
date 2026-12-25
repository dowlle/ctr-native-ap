#pragma once
#include <common.h>

// Received helpers for one race: Tizi Helper's Mask on Papu's Pyramid, the Turbo
// Grant and the Blue Fire flames. The rules are the native client's own files;
// ArchipelagoHelpers.c runs them only in this room's races.
#if defined(CTR_EXPANDED_AP)
void APHelpers_LevelInstances(struct InstDef *defs, int count);
void APHelpers_WeaponBoxHit(struct Driver *driver, struct Instance *crate);
int APHelpers_Roll(struct Driver *driver, int rolled);
#else
static inline void APHelpers_LevelInstances(struct InstDef *defs, int count) { (void)defs; (void)count; }
static inline void APHelpers_WeaponBoxHit(struct Driver *driver, struct Instance *crate) { (void)driver; (void)crate; }
static inline int APHelpers_Roll(struct Driver *driver, int rolled) { (void)driver; return rolled; }
#endif
