#ifndef AP_SANITY_HOST_H
#define AP_SANITY_HOST_H
/* What ap_hooks_sanity.c needs from an Expanded host. The pickup rules stay in
 * ap_hooks_sanity.c; the host names the live race's pickups, sends a check and
 * answers the exported logic. Included only under CTR_EXPANDED_AP. */
#include <stdint.h>
#include <string.h>
#include "ap_content_plan.h"
#include "ap_net.h"

/* The pickups of the running race's track, NULL outside a race that has any. */
const ctr_content_sanity *AP_SanityHostRoute(const struct GameTracker *g);
/* Sends an unchecked code, or keeps it for the next connection. */
int AP_SanityHostSend(long code);
/* Moves when a received item, a checked location or a boss win can change logic. */
unsigned AP_PadRedrawGen(void);
int AP_LocationLogicState(long long code);
void AP_LogLine(const char *msg);
/* The local "Crate and Fruit Numbers" row. */
int AP_SanityHostNumbers(void);
#define AP_SANITY_NUMBERS_ON AP_SanityHostNumbers()
/* Weapon crates the room adds to a track without them, in the room's order. */
int AP_TrackFillWeaponCount(struct GameTracker *g);
struct Instance *AP_TrackFillWeaponOrdinal(struct GameTracker *g, int index);

void AP_SanityLevelInstances(struct InstDef *defs, int count);
int AP_SanityPickup(struct Instance *inst, struct Driver *driver);
void AP_SanityTick(struct GameTracker *gt);

#define AP_AppendLog AP_LogLine
#define AP_EmitClassCheck(code, ...) AP_SanityHostSend(code)
static inline const ctr_content_sanity *AP_SanityRoute(struct GameTracker *g) { return AP_SanityHostRoute(g); }
#endif
