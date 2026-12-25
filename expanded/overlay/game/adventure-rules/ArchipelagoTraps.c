// Included by ArchipelagoSession.c. Supplies the room, the player's kart limits
// and the item feed to the trap rules shared with the native client (ap_traps.c).
#include "ArchipelagoTraps.h"
#include <game/231/chaos/RB_ChaosDrift.h>
#include <ap_trap_host.h>
#include <ap_traps.h>
#include <ap_race_stats_logic.h>

CTR_STATIC_ASSERT(AP_RS_BATTLE_MODE == BATTLE_MODE && AP_RS_TIME_TRIAL == TIME_TRIAL &&
                  AP_RS_ADVENTURE_MODE == ADVENTURE_MODE && AP_RS_ADVENTURE_ARENA == ADVENTURE_ARENA &&
                  AP_RS_ARCADE_MODE == ARCADE_MODE && AP_RS_RELIC_RACE == RELIC_RACE &&
                  AP_RS_CRYSTAL_CHALLENGE == CRYSTAL_CHALLENGE && AP_RS_ADVENTURE_CUP == ADVENTURE_CUP &&
                  AP_RS_ADVENTURE_BOSS == ADVENTURE_BOSS);

int AP_CapabilityRoomStatsRace(void)
{
	const struct GameTracker *game = GAME_TRACKER;
	return s_ap.attached && game && AP_RaceStats_RoomApplies(game->gameMode1, game->numPlyrCurrGame);
}

int AP_CapabilityAppliedBoostTier(void)
{
	return AP_CapabilityRoomStatsRace() ? ArchipelagoKart_Boost(0) : -1;
}

int AP_SurfaceHeld(int item)
{
	return item >= 0 && item < AP_SURFACE_ITEM_COUNT && s_ap.surfaces[item];
}

int AP_WumpaRaceCount(struct Driver *driver)
{
	return driver ? driver->numWumpas : 0;
}

int AP_TrapHostDurationMs(void)
{
	return APOptions_TrapSeconds(s_ap.options) * 1000;
}

// Keep the room's weighted traps independent of Expanded's random scheduler.
// The AP card already owns a temporary copy of Chaos settings. Players must
// opt in again when they open another slot, even in a room that allows it.
const char *ArchipelagoSession_ChaosVisuals(bool toggle)
{
	if (!s_ap.ready || !ap_content_plan_allow_chaos()) { return "SEED OFF"; }
	if (!GAME_TRACKER || !(GAME_TRACKER->gameMode1 & ADVENTURE_ARENA)) { return "HUB ONLY"; }
	if (toggle)
	{
		struct ChaosSettings *settings = &sdata->chaosSettings;
		s_ap.chaosVisuals = !s_ap.chaosVisuals;
		memset(settings->effects, 0, sizeof(settings->effects));
		settings->effects[CHAOS_EFFECT_X_RAY_VISION] = true;
		settings->effects[CHAOS_EFFECT_OUT_OF_BUDGET] = true;
		settings->enabledCount = 2;
		settings->trigger = CHAOS_TRIGGER_RANDOM;
		settings->armed = s_ap.chaosVisuals;
	}
	return s_ap.chaosVisuals ? "ON" : "OFF";
}

static bool APTraps_Target(int effect, const struct Driver *driver)
{
	return s_ap.attached && AP_TrapExpandedActive(effect) && AP_CapabilityRoomStatsRace() &&
	       driver && driver == GAME_TRACKER->drivers[0] &&
	       !(driver->actionsFlagSet & (ACTION_BOT | ACTION_RACE_FINISHED));
}

bool APTraps_TopDown(const struct Driver *driver)
{
	return APTraps_Target(AP_TRAP_CLASSIC_GTA, driver);
}

const struct ChaosActivation *APTraps_TiltPanic(const struct Driver *driver)
{
	return APTraps_Target(AP_TRAP_TILT_PANIC, driver) ? &s_ap.tilt : NULL;
}

static int HostSlideLevels(void)
{
	if (!AP_CapabilityRoomStatsRace() || !AP_TrapAllowBoostGrant(GAME_TRACKER->drivers[0]) ||
	    AP_TrapWeakenBoostTier(ArchipelagoKart_Boost(0)) <= AP_CAP_BOOST_NONE) { return 0; }
	return ArchipelagoKart_SlideTurbo(0);
}

int AP_TrapHostCanSlide(void) { return HostSlideLevels() > 0; }

int APTraps_DriftLimit(const struct Driver *driver)
{
	return APTraps_Target(AP_TRAP_WRONG_KART_GAME, driver) ? HostSlideLevels() : 0;
}

static void HostExpandedEffects(const struct GameTracker *game)
{
	if (!game || (game->gameMode1 & PAUSE_ALL)) { return; }
	const struct Driver *driver = game->drivers[0];
	Chaos_SyncDriftCharge(0, driver, APTraps_DriftLimit(driver));
	// The native timer owns expiry and refresh. Only the sway phase advances
	// locally, staying frozen through a pause or rescue.
	if (!AP_TrapExpandedActive(AP_TRAP_TILT_PANIC)) { return; }
	int cursor = 0, ms, effect;
	while ((effect = AP_TrapNextTimer(&cursor, &ms)) >= 0)
	{
		if (effect != AP_TRAP_TILT_PANIC) { continue; }
		s_ap.tilt.remainingMS = ms < 0 ? INT32_MAX : ms;
		s_ap.tilt.elapsedMS += game->elapsedTimeMS;
		break;
	}
}

// Read the scheduler's live clock. A refresh extends the same row, and a
// pause, map change or reconnect cannot leave a separate HUD timer behind.
bool APTraps_NextIndicator(int *cursor, char *line, int capacity)
{
	if (!s_ap.attached) { return false; }
	int effect, ms;
	while ((effect = AP_TrapNextTimer(cursor, &ms)) >= 0)
	{
		if (AP_TrapMudSeasonBlocked(effect, AP_SurfaceHeld(AP_SURFACE_DIRT))) { continue; }
		char name[48];
		AP_RewardTextName(AP_TRAP_DESC[effect].name, name, sizeof(name) - 1);
		if (ms < 0) { snprintf(line, capacity, "%s  FULL RACE", name); }
		else { snprintf(line, capacity, "%s  %dS", name, (ms + 999) / 1000); }
		return true;
	}
	return false;
}

void AP_FeedTrapLine(int effect, int slot, unsigned seq, int stage, const char *text, int racing)
{
	// FIRE and REFRESH arrive before AP_TrapTick publishes the new active
	// effects. Start a fresh sway on FIRE, retain its phase on REFRESH.
	if (stage == AP_FEED_TRAP_FIRED && effect == AP_TRAP_TILT_PANIC && !AP_TrapExpandedActive(effect))
	{
		s_ap.tilt.elapsedMS = 0;
	}
	char line[AP_FEED_TEXT_CAP];
	if (!ArchipelagoSession_FeedEnabled() || !AP_RewardTextName(text, line, sizeof(line) - 1)) { return; }
	if (stage == AP_FEED_TRAP_FIRED && (unsigned)effect < AP_TRAP_EFFECT_COUNT &&
	    AP_TrapSchedHasTimer(&AP_TRAP_DESC[effect]) && !AP_TrapMudSeasonBlocked(effect, AP_SurfaceHeld(AP_SURFACE_DIRT)))
	{
		AP_FeedLinesRetireTrap(&s_ap.feed, effect);
		return;
	}
	AP_FeedLinesTrapGrouped(&s_ap.feed, effect, slot, seq, stage, line, AP_ITEM_CLASS_TRAP, racing);
}

void AP_FeedTrapReissue(int effect, int oldSlot, unsigned oldSeq, int slot, unsigned seq)
{
	AP_FeedLinesReissue(&s_ap.feed, effect, oldSlot, oldSeq, slot, seq);
}

int APTraps_Reroll(const struct Driver *driver, int rolled, unsigned rng)
{
	const struct GameTracker *game = GAME_TRACKER;
	int excluded = AP_TrapRerollExcludedItem();
	if (!game || driver != game->drivers[0] || excluded < 0) { return rolled; }
	excluded = AP_ItemsanityCanonicalWeapon(excluded);
	if (AP_ItemsanityWeaponIndex(excluded) < 0 || AP_ItemsanityCanonicalWeapon(rolled) != excluded) { return rolled; }

	unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT];
	memset(owned, 1, sizeof(owned));
	if (APWeapons_Filter(driver)) { memcpy(owned, s_ap.weapons.owned, sizeof(owned)); }
	const unsigned arena = game->gameMode1 & (CRYSTAL_CHALLENGE | BATTLE_MODE) ? AP_ITEMSANITY_ARENA_EXCLUDED_IDS : 0;
	const int other = AP_ItemsanitySelectOwned(rng, arena | AP_ITEMSANITY_ID_BIT((unsigned)excluded),
	                                           AP_ITEMSANITY_FULL_POOL, AP_ITEMSANITY_FULL_POOL_SIZE, owned);
	// With one weapon in the pool the ruling allows the repeat.
	return other == AP_ITEMSANITY_NO_ITEM ? rolled : other;
}

// Runs before input, physics and the camera, connected or not: a trap that is
// already running keeps its time when the connection drops.
static void HostTrapFrame(void)
{
	AP_TrapTick(GAME_TRACKER);
	HostExpandedEffects(GAME_TRACKER);
	AP_DemoCamTick(GAME_TRACKER);
}

// The next slot may be another room. Give the camera and the picture back first.
static void HostTrapClose(void)
{
	AP_Trap_ConnectReset();
	s_ap.tilt = (struct ChaosActivation){0};
	Chaos_SyncDriftCharge(0, NULL, 0);
	AP_DemoCam_ConnectReset();
	HostTrapFrame();
}
