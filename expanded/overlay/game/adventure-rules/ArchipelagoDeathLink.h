#pragma once
#include <common.h>

// The engine's side of DeathLink. The rules are the native client's own
// ap_deathlink.c; ArchipelagoDeathLink.c connects them to this session. Without
// Archipelago every hook is an empty inline.
#if defined(CTR_EXPANDED_AP)
int AP_DeathLinkForceReset(struct Driver *driver);
void AP_DeathLinkOnHit(struct Driver *victim, int damageType, int reason);
void AP_DeathLinkOnRaceEnd(struct GameTracker *game, struct Driver *player);
void AP_DeathLinkOnCupLost(void);
void AP_DeathLinkOnPauseLeave(int quit);
void AP_RaceAttempt_OnLevelStart(struct GameTracker *game);
// A received death ended this race: nothing its result would pay is given.
int AP_RaceAttemptIsForcedLoss(void);

enum { AP_DEATH_ROW_RECEIVE, AP_DEATH_ROW_FALL, AP_DEATH_ROW_HIT, AP_DEATH_ROW_LOSS, AP_DEATH_ROWS };
void ArchipelagoDeathLink_RowText(int row, int choice, char *text, int size);
#else
static inline int AP_DeathLinkForceReset(struct Driver *driver) { (void)driver; return 0; }
static inline void AP_DeathLinkOnHit(struct Driver *victim, int damageType, int reason) { (void)victim; (void)damageType; (void)reason; }
static inline void AP_DeathLinkOnRaceEnd(struct GameTracker *game, struct Driver *player) { (void)game; (void)player; }
static inline void AP_DeathLinkOnPauseLeave(int quit) { (void)quit; }
static inline void AP_RaceAttempt_OnLevelStart(struct GameTracker *game) { (void)game; }
#endif
