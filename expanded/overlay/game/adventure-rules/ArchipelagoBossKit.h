#pragma once
#include <common.h>

// The weapons of a hosted boss: a garage's drawn kit, N. Oxide's composed attack
// and the drawn attacker of each Purple Gem Cup leg. The schedule is fixed when a
// race starts. The shield, mask and mine rules are the native client's own files.
#if defined(CTR_EXPANDED_AP)
// Once per level start, after the restart points are loaded. NULL keeps the retail weapons.
struct MetaDataBOSS *APBossKit_Start(void);
// The first section of the running schedule, or NULL.
struct MetaDataBOSS *APBossKit_Schedule(void);
// The room can turn off the breathing space retail gives after a loss.
int APBossKit_Losses(int losses);
// Live hosted final opponents after spawning. The garage's own solo racer
// uses the ordinary boss path. Partial fields keep their original format.
int APBossKit_Rivals(void);
int AP_ChaosFinalNow(void);
static inline bool APBossKit_FiveRivals(void) { return APBossKit_Rivals() == 5; }
bool APBossKit_Turns(void (*attack)(struct Driver *rival));
struct Driver *APBossKit_Pace(struct Driver *boss);
// The kart that attacks like a boss in an ordinary cup race, or NULL.
struct Driver *APBossKit_Attacker(void);
// Shield, mask, clock, warp orb, turbo, invisibility and super engine. False for the retail weapons.
bool APBossKit_Fire(struct Driver *boss, struct Driver *player, struct MetaDataBOSS *section);
// Around a retail weapon's shot. A missile or bomb the kit added aims at the player when retail finds nobody.
void APBossKit_Shot(struct Driver *boss, const struct MetaDataBOSS *section);
struct Driver *APBossKit_Target(const struct Driver *shooter);
// Every unpaused race frame.
void APBossKit_Tick(void);
// True when the boss's own shield or mask took this hit, or his ally dealt it.
bool APBossKit_Protects(struct Driver *victim, const struct Driver *attacker);
// The two rivals of one final.
bool APBossKit_Allies(const struct Driver *a, const struct Driver *b);
// One of two rivals who chases the player shoots ahead instead of back.
bool APBossKit_AimsAhead(const struct Driver *boss, const struct Driver *player);
// Mines a boss leaves behind in a race retail never had go away after half a lap.
void APBossMines_Reset(void);
void APBossMines_Dropped(struct MineWeapon *mine, struct Instance *inst);
void APBossMines_Removed(struct MineWeapon *mine);
void APBossMines_Progress(struct Driver *driver, int remaining, int length, int checkpoint, const SVec3 *backward);
#else
static inline struct MetaDataBOSS *APBossKit_Start(void) { return NULL; }
static inline struct MetaDataBOSS *APBossKit_Schedule(void) { return NULL; }
static inline int APBossKit_Losses(int losses) { return losses; }
static inline int APBossKit_Rivals(void) { return 0; }
static inline int AP_ChaosFinalNow(void) { return 0; }
static inline bool APBossKit_FiveRivals(void) { return false; }
static inline bool APBossKit_Turns(void (*attack)(struct Driver *rival)) { (void)attack; return false; }
static inline struct Driver *APBossKit_Pace(struct Driver *boss) { return boss; }
static inline struct Driver *APBossKit_Attacker(void) { return NULL; }
static inline bool APBossKit_Fire(struct Driver *boss, struct Driver *player, struct MetaDataBOSS *section) { (void)boss; (void)player; (void)section; return false; }
static inline void APBossKit_Shot(struct Driver *boss, const struct MetaDataBOSS *section) { (void)boss; (void)section; }
static inline struct Driver *APBossKit_Target(const struct Driver *shooter) { (void)shooter; return NULL; }
static inline void APBossKit_Tick(void) {}
static inline bool APBossKit_Protects(struct Driver *victim, const struct Driver *attacker) { (void)victim; (void)attacker; return false; }
static inline bool APBossKit_Allies(const struct Driver *a, const struct Driver *b) { (void)a; (void)b; return false; }
static inline bool APBossKit_AimsAhead(const struct Driver *boss, const struct Driver *player) { (void)boss; (void)player; return false; }
static inline void APBossMines_Reset(void) {}
static inline void APBossMines_Dropped(struct MineWeapon *mine, struct Instance *inst) { (void)mine; (void)inst; }
static inline void APBossMines_Removed(struct MineWeapon *mine) { (void)mine; }
static inline void APBossMines_Progress(struct Driver *driver, int remaining, int length, int checkpoint, const SVec3 *backward) { (void)driver; (void)remaining; (void)length; (void)checkpoint; (void)backward; }
#endif
