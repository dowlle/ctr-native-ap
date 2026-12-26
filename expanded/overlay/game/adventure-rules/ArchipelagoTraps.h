#pragma once
#include <common.h>

// The engine's side of the Archipelago traps. The rules are the native client's
// own ap_traps.c; ArchipelagoTraps.c connects them to this session. Without
// Archipelago every hook is an empty inline.
#if defined(CTR_EXPANDED_AP)
bool APTraps_TopDown(const struct Driver *driver);
const struct ChaosActivation *APTraps_TiltPanic(const struct Driver *driver);
int APTraps_DriftLimit(const struct Driver *driver);
bool APTraps_NextIndicator(int *cursor, char *line, int capacity);
int AP_TrapGravity(struct Driver *driver, int gravityY);
void AP_TrapFriction(struct Driver *driver, int *perpendicularFriction, int *forwardFriction);
int AP_TrapLimpSpeed(struct Driver *driver, int speed);
void AP_TrapForceBoost(struct Driver *driver);
void AP_TrapAlwaysJump(struct Driver *driver);
int AP_TrapNoDrift(struct Driver *driver);
void AP_TrapDriveInput(struct Driver *driver, struct GamepadBuffer *pad, u32 *buttonsHeld, u32 *buttonsTapped, u32 *cross, u32 *square);
void AP_TrapNoteWeaponRequest(struct Driver *driver);
void AP_TrapNoteWeaponFire(struct Driver *driver, int weaponID);
int AP_TrapAllowBoostGrant(struct Driver *driver);
int AP_TrapSuppressCrateReward(struct Driver *driver);
int AP_TrapRivalProgress(int deltaPos);
int AP_TrapMudSeason(struct Driver *driver);
int AP_TrapReverseCamera(struct Driver *driver);
int AP_DemoCamOwnsCamera(void);
int AP_TrapMirrorCullFlip(void);
int AP_TrapUpsideDown(void);
void AP_TrapLevelInstances(struct InstDef *defs, int count);
// Item Reroll never returns the weapon it threw away while another is owned.
int APTraps_Reroll(const struct Driver *driver, int rolled, unsigned rng);
#else
static inline bool APTraps_TopDown(const struct Driver *driver) { (void)driver; return false; }
static inline const struct ChaosActivation *APTraps_TiltPanic(const struct Driver *driver) { (void)driver; return NULL; }
static inline int APTraps_DriftLimit(const struct Driver *driver) { (void)driver; return 0; }
static inline int AP_TrapGravity(struct Driver *driver, int gravityY) { (void)driver; return gravityY; }
static inline void AP_TrapFriction(struct Driver *driver, int *perpendicular, int *forward) { (void)driver; (void)perpendicular; (void)forward; }
static inline int AP_TrapLimpSpeed(struct Driver *driver, int speed) { (void)driver; return speed; }
static inline void AP_TrapForceBoost(struct Driver *driver) { (void)driver; }
static inline void AP_TrapAlwaysJump(struct Driver *driver) { (void)driver; }
static inline int AP_TrapNoDrift(struct Driver *driver) { (void)driver; return 0; }
static inline void AP_TrapNoteWeaponRequest(struct Driver *driver) { (void)driver; }
static inline void AP_TrapNoteWeaponFire(struct Driver *driver, int weaponID) { (void)driver; (void)weaponID; }
static inline int AP_TrapAllowBoostGrant(struct Driver *driver) { (void)driver; return 1; }
static inline int AP_TrapSuppressCrateReward(struct Driver *driver) { (void)driver; return 0; }
static inline int AP_TrapRivalProgress(int deltaPos) { return deltaPos; }
static inline int AP_TrapReverseCamera(struct Driver *driver) { (void)driver; return 0; }
static inline int AP_DemoCamOwnsCamera(void) { return 0; }
static inline void AP_TrapLevelInstances(struct InstDef *defs, int count) { (void)defs; (void)count; }
static inline int APTraps_Reroll(const struct Driver *driver, int rolled, unsigned rng) { (void)driver; (void)rng; return rolled; }
#endif
