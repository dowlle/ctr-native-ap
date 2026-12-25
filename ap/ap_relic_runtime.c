// Weighted time boxes belong to a single Adventure attempt. The original
// InstDefs keep their collision metadata and remain clean for a restart.
#if defined(CTR_AP) && (defined(CTR_CUSTOM_TRACKS) || defined(CTR_EXPANDED_AP))

#include <common.h>
#include <limits.h>
#ifdef CTR_EXPANDED_AP
#include "ap_relic_host.h"
#else
#include <platform/native_custom_tracks.h>
#include "ap_hooks.h"
#include "ap_relic_art.h"
typedef struct CustomTrackRaceContext AP_RelicRaceContext;
#endif
#include "ap_relic_cycle.h"

struct AP_RelicLiveBox
{
	struct Instance *inst;
	ctr_relic_cycle cycle;
	int original, quarter;
};

struct AP_RelicRun
{
	int count, filled, failed;
	int rank, last;
	unsigned elapsed;
	struct AP_RelicLiveBox boxes[AP_CONTENT_MAX_FILL_CRATES];
};

static struct AP_RelicRun apRelicRun;
static ctr_relic_config apRelicSettings;
static uint64_t apRelicEpoch;

#if defined(CTR_EXPANDED_AP) && defined(CTR_AP_RELIC_CALIBRATION)
#include "ap_content_modes.h"
#include "ap_lap_upload.h"
#include "ap_traps.h"
#include "ap_relic_calibration.h"

void AP_RelicReportClock(struct GameTracker *g)
{
	if (g->gameMode1 & RELIC_RACE) AP_CalibrationClock(g);
}

void AP_RelicReportHit(struct GameTracker *g, const struct Driver *driver)
{
	if (driver == g->drivers[0]) AP_CalibrationHit(g->timeCrateTypeSmashed);
}

void AP_RelicReportFinish(int finalTime) { AP_CalibrationEnd(1, finalTime); }
void AP_RelicReportRestart(void) { AP_CalibrationRestart(); }
#endif

#if defined(CTR_INTERNAL) && !defined(CTR_EXPANDED_AP)
// Quick states are single-slot. Keep their process-local model pointers
// and random streams together, valid only until the pool is reset.
static struct AP_RelicRun apRelicSaved;
static unsigned apRelicSaveSerial, apRelicSavedId;

unsigned AP_RelicQuickSaveId(void)
{
	if (!apRelicRun.count) return 0;
	if (!++apRelicSaveSerial) ++apRelicSaveSerial;
	return apRelicSaveSerial;
}

void AP_RelicQuickSaved(unsigned id)
{
	apRelicSavedId = id;
	if (id) apRelicSaved = apRelicRun;
}

int AP_RelicQuickCanRestore(unsigned id)
{
	return apRelicRun.count ? id && id == apRelicSavedId : !id;
}

void AP_RelicQuickRestore(void)
{
#ifdef CTR_AP_RELIC_CALIBRATION
	AP_CalibrationRestore();
#endif
	if (apRelicRun.count && apRelicSavedId)
		apRelicRun = apRelicSaved;
}
#endif

int AP_RelicRuntimePrepare(void)
{
	// Freeze the rules at pad admission. A new connection cannot change
	// an in-flight race, or a retry on the same resident track.
	apRelicSettings = ctr_cfg.relic_boxes;
	apRelicEpoch = ap_content_plan_epoch();
	return (!apRelicSettings.mode && !apRelicSettings.levels) || AP_RelicArtPrepare();
}

void AP_RelicRuntimeReset(void)
{
#ifdef CTR_AP_RELIC_CALIBRATION
	AP_CalibrationEnd(0, 0);
#endif
	apRelicRun.count = apRelicRun.filled = apRelicRun.failed = 0;
	apRelicRun.elapsed = 0;
#if defined(CTR_INTERNAL) && !defined(CTR_EXPANDED_AP)
	apRelicSavedId = 0;
#endif
}

int AP_RelicRuntimeActive(void) { return apRelicRun.count > 0; }
int AP_RelicRuntimeFailed(void) { return apRelicRun.failed != 0; }

static int AP_RelicOriginalValue(int model)
{
	switch (model)
	{
	case STATIC_TIME_CRATE_01: case PU_TIME_CRATE_1: return 1;
	case STATIC_TIME_CRATE_02: case PU_TIME_CRATE_2: return 2;
	case STATIC_TIME_CRATE_03: case PU_TIME_CRATE_3: return 3;
	default: return 0;
	}
}

static void AP_RelicShow(struct AP_RelicLiveBox *box)
{
	int value = ctr_relic_reward(box->cycle.value, box->quarter, apRelicRun.rank);
	// Progressive upgrades can cap two different rolls at the same value.
	int warn = box->cycle.warning &&
	           value != ctr_relic_reward(box->cycle.next, box->quarter, apRelicRun.rank);
	box->inst->model = AP_RelicArtModel(value, warn);
}

static const AP_RelicRaceContext *AP_RelicRace(struct GameTracker *g)
{
	if ((!apRelicSettings.mode && !apRelicSettings.levels) || g->numPlyrCurrGame != 1 || g->boolDemoMode ||
	    (g->gameMode1 & (ADVENTURE_MODE | RELIC_RACE)) != (ADVENTURE_MODE | RELIC_RACE))
		return NULL;
#ifdef CTR_EXPANDED_AP
	return AP_RelicHostRace(g);
#else
	const struct CustomTrackRaceContext *race = CustomTrack_StandaloneContext(g->levelID);
	return race && race->mode == AP_CONTENT_MODE_RELIC && !race->cup && !race->crystal ? race : NULL;
#endif
}

void AP_RelicRuntimeRegisterHud(struct GameTracker *g)
{
	// Custom layouts can omit the one-second model used by the results HUD.
	if (!g->modelPtr[STATIC_TIME_CRATE_01] && AP_RelicRace(g) && AP_RelicArtPrepare())
		g->modelPtr[STATIC_TIME_CRATE_01] = AP_RelicArtModel(1, 0);
}

void AP_RelicRuntimeStart(struct GameTracker *g)
{
	const AP_RelicRaceContext *race = AP_RelicRace(g);
	if (!race) return;

	unsigned counts[3] = {0}, total = 0, aliases = 0;
	if (!race->seedEpoch || race->seedEpoch != apRelicEpoch || g->timeCratesInLEV < 0 ||
	    !g->level1 || !AP_RelicArtPrepare())
		goto fail;

	// Use a stable content key rather than the borrowed engine slot.
	uint32_t track = UINT32_C(2166136261);
	for (const unsigned char *p = (const unsigned char *)race->trackID; *p; ++p)
		track = (track ^ *p) * UINT32_C(16777619);

	apRelicRun.filled = AP_TrackFillRaceActive(g);
	if (apRelicRun.filled)
	{
		// The HUD also references the fill donor. Only pool entries spawned
		// by AP_TrackFillSpawn are world crates. The list order is stable
		// across retries and does not depend on allocation addresses.
		for (struct Instance *i = (struct Instance *)g->JitPools.instance.taken.first; i; i = i->next)
		{
			if (!AP_RelicArtIsFill(i)) continue;
			int n = AP_RelicOriginalValue(i->model->id);
			if (!n || total >= AP_CONTENT_MAX_FILL_CRATES) goto fail;
			counts[n - 1]++;
			apRelicRun.boxes[total].original = n;
			apRelicRun.boxes[total++].inst = i;
		}
	}
	else
	{
		for (unsigned i = 0; i < g->level1->numInstances; ++i)
		{
			const struct InstDef *def = &g->level1->ptrInstDefs[i];
			int n = AP_RelicOriginalValue(def->model->id);
			if (!n) continue;
			if (total >= AP_CONTENT_MAX_FILL_CRATES || !def->ptrInstance ||
			    def->ptrInstance->instDef != def) goto fail;
			if (def->model->id >= PU_TIME_CRATE_1 && def->model->id <= PU_TIME_CRATE_3)
			{
				// Match the retail time-crate draw/collision flag set by
				// INSTANCE_LevInitAll only for STATIC_TIME_CRATE models.
				def->ptrInstance->flags |= 1;
				aliases++;
			}
			counts[n - 1]++;
			apRelicRun.boxes[total].original = n;
			apRelicRun.boxes[total++].inst = def->ptrInstance;
		}
	}

	// numTimeCrates is a signed byte in the original driver layout. Do
	// not install a partial set or make a perfect impossible on overflow.
	if (!total || total != (unsigned)g->timeCratesInLEV + aliases) goto fail;
	// Receipts may arrive on the previous lap. Snapshot only at attempt start.
	apRelicRun.rank = apRelicSettings.levels ? ctr_cfg.relic_boxes.received : 0;
	apRelicRun.last = -1;
	for (unsigned i = 0; i < total; ++i)
	{
		struct AP_RelicLiveBox *box = &apRelicRun.boxes[i];
		box->quarter = ctr_relic_mix(apRelicSettings.upgrade_seed ^ track ^ ctr_relic_mix(i)) >> 30;
		if (!apRelicSettings.mode) {
			box->cycle = (ctr_relic_cycle){0};
			box->cycle.value = box->original;
		} else if (!ctr_relic_cycle_init(&box->cycle, &apRelicSettings, track, i, counts))
			goto fail;
	}
	g->timeCratesInLEV = (int)total;
	apRelicRun.count = (int)total;
	for (int i = 0; i < apRelicRun.count; ++i)
		AP_RelicShow(&apRelicRun.boxes[i]);
	return;

fail:
	apRelicRun.failed = 1;
	AP_LogLine("[Relic] weighted time boxes unavailable: check the layout, weights and disc assets\n");
}

void AP_RelicRuntimeTick(struct GameTracker *g)
{
#ifndef CTR_EXPANDED_AP
	if (apRelicRun.failed == 1 && sdata->Loading.stage == LOAD_IDLE)
	{
		apRelicRun.failed = 2;
		AP_FeedNoticeLine("CHECK RELIC BOX WEIGHTS AND TRACK");
		UI_RaceEnd_ExitToMap();
		return;
	}
#endif
	if (!apRelicRun.count || sdata->Loading.stage != LOAD_IDLE || g->trafficLightsTimer > 0 ||
	    !(g->gameMode1 & RELIC_RACE) || (g->gameMode1 & (PAUSE_ALL | START_OF_RACE | END_OF_RACE | DEBUG_MENU)))
		return;

	// Match the native pickup order. The frame being simulated collects
	// the previously visible values, then presents the next ones.
	if (apRelicRun.filled) AP_TrackFillCollide(g);
	if (apRelicSettings.mode != CTR_RELIC_CYCLING) return;
	apRelicRun.elapsed += g->elapsedTimeMS;
	for (int i = 0; i < apRelicRun.count; ++i)
	{
		struct AP_RelicLiveBox *box = &apRelicRun.boxes[i];
		if (box->inst->scale.x != 0 &&
		    ctr_relic_cycle_update(&box->cycle, &apRelicSettings, apRelicRun.elapsed))
			AP_RelicShow(box);
	}
}

int AP_RelicRuntimeHit(struct GameTracker *g, struct Driver *driver, struct Instance *inst)
{
	for (int i = 0; i < apRelicRun.count; ++i)
	{
		struct AP_RelicLiveBox *box = &apRelicRun.boxes[i];
		if (box->inst != inst) continue;

		apRelicRun.last = i;
		int value = ctr_relic_reward(box->cycle.value, box->quarter, apRelicRun.rank);
		g->timeCrateTypeSmashed = value;
		if (value > 0)
			g->frozenTimeRemaining += value * 960;
		else if (value < 0)
		{
			// A penalty applies immediately, even during a freeze and even
			// on the final line, after the driver's last clock copy.
			int penalty = -value * 960;
			g->elapsedEventTime = g->elapsedEventTime > INT_MAX - penalty
			                   ? INT_MAX : g->elapsedEventTime + penalty;
			driver->timeElapsedInRace = g->elapsedEventTime;
		}
		return 1;
	}
	return 0;
}

int AP_RelicFreezeLabel(char *text, int capacity, int ticks)
{
	if (ticks <= 0) return 0;
	// Round up to the next tenth while the race clock is still frozen.
	unsigned tenths = ((unsigned)ticks + 95u) / 96u;
	int length = snprintf(text, capacity, "FREEZE %u.%u", tenths / 10, tenths % 10);
	return length > 0 && length < capacity;
}

int AP_RelicPickupLabel(char *text, int capacity, int value)
{
	if (!value)
	{
		snprintf(text, capacity, "0");
		return GRAY;
	}
	snprintf(text, capacity, "%+d", -value);
	return value < 0 ? RED : PERIWINKLE;
}
#endif
