#ifndef AP_RELIC_HOST_H
#define AP_RELIC_HOST_H
/* What ap_relic_runtime.c needs from an Expanded host. The rules stay in
 * ap_relic_runtime.c; the host names the live Relic Race, supplies the 21
 * crate models and reports a layout it cannot use. Included only under
 * CTR_EXPANDED_AP. */
#include <stdint.h>
#include "ap_content_plan.h"
#include "ap_relic_runtime.h"
#include "ap_seedcfg.h"

typedef struct AP_RelicRaceContext {
	const char *trackID;
	uint64_t seedEpoch;
	/* For an attempt report. No pad when this attempt must not be reported. */
	const ctr_content_pad *pad;
	int laps, racer, targets[3];
} AP_RelicRaceContext;

/* NULL outside a live Relic Race of the connected room. */
const AP_RelicRaceContext *AP_RelicHostRace(const struct GameTracker *g);

int AP_RelicArtPrepare(void);
struct Model *AP_RelicArtModel(int value, int warning);

/* Time crates the room adds to a track without them: whether this race has
 * any, the player's contact with them, and which instances they are. */
int AP_TrackFillRaceActive(const struct GameTracker *g);
void AP_TrackFillCollide(struct GameTracker *g);
int AP_RelicArtIsFill(const struct Instance *inst);

/* The rank this attempt drives with, by AP_CAP_CHAIN_*. -1 without upgrades. */
int AP_RelicHostRank(int chain);

void AP_LogLine(const char *msg);
#endif
