#include <common.h>
#if defined(CTR_AP_LAP_UPLOAD)
#include <platform/archipelago_laps.h>
#endif
#include <game/230/custom-content/APSeedRequirements.h>
#include "AdventureSession.h"
#include "ArchipelagoSession.h"
#include "ArchipelagoVenue.h"
#include "ArchipelagoShop.h"
#include "ArchipelagoKart.h"
#include "ArchipelagoReserve.h"
#include "ArchipelagoCrates.h"
#include "ArchipelagoReports.h"
#include "ArchipelagoFill.h"
#include "ArchipelagoTraps.h"
#include <ap_ai_difficulty.h>
#include "ArchipelagoDeathLink.h"
#include <platform/custom-tracks/native_track_library.h>
#include <ap_net.h>
#include <ap_spoiler_items.h>
#include <ap_surface_logic.h>
#include "ArchipelagoBoxes.h"
#include <ap_door_history.h>
#include <ap_goal_logic.h>
#include <ap_boss_won_flags.h>
#include <ap_expanded_route.h>
#include <ap_expanded_cup.h>
#include <ap_expanded_venue.h>
#include <ap_arena_content.h>
#include <ap_hit_policy.h>
#include <ap_roster_swap.h>
#include <ap_seedcfg.h>
#include <ap_progression_ids.h>
#include <ap_itemsanity_logic.h>
#include <ap_content_modes.h>
#include <ap_lettersanity.h>
#include <ap_unlock_reasons_logic.h>
#include <ap_feed_lines_logic.h>
#include <ap_item_aliases.h>
#include <ap_item_flags.h>
#include <ap_reward_text.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

void AP_LogLine(const char *msg);

#include "ArchipelagoSessionVerify.c"

// One connected AP slot. Only the server's receipt stream owns its counters.
static struct
{
	char uuid[32];
	bool attached;
	bool ready;
	bool goalSent, goalArmed, goalGemsReady, creditsPending;
	bool boxColors, padPreview, pickupColors;
	struct
	{
		bool enabled;
		unsigned char owned[AP_ITEMSANITY_WEAPON_COUNT];
	} weapons;
	int counts[AP_ITEM_INDEX_COUNT];
	int surfaces[AP_SURFACE_ITEM_COUNT];
	unsigned gatesPaid, gatesOpen; // the room's last answer about each hub gate
	ap_xroute_session session;
	ap_xroute attempt;
	struct
	{
		ap_hit_cursors cursors[CTR_CFG_HIT_TRACK_COUNT + CTR_CFG_HIT_CUP_COUNT + CTR_CFG_HIT_CONTENT_CUP_COUNT];
		ap_hit_field field;
		int grid[RACE_FIELD_CONFIG_MAX_RACERS - 1]; // the field as seated in this race
		// Racers past the usual seven, in a race the room gives a larger grid.
		int extras[RACE_FIELD_CONFIG_MAX_RACERS - 1 - AP_HIT_FIELD_MAX], extraCount;
		unsigned sent;
		// The room's own racers in this field, by place in its list. They take the
		// first seats. The next draw starts after the first one seated here.
		int customs[AP_HIT_FIELD_MAX / 2], customCount, customCursor;
		bool customSent[AP_CUSTOM_RACER_MAX];
		bool initialized;
		int rivals; // racers in the Final Challenge's grid: 1, 2 or 5, 0 in any other race
	} hit;
	struct
	{
		uint64_t epoch;
		int pad, hub, mode;
	} choice;
	unsigned letters;
	// By unlock slot of the pad, one bit for each of C, T and R.
	u8 letterItems[AP_UNLOCK_PAD_COUNT];
	u8 letterChecks[AP_UNLOCK_PAD_COUNT];
	unsigned letterAnnounced, letterHeld;
	// What the feed knows to be open. What waits for a gate survives a reconnect.
	struct
	{
		AP_UnlockWatch watch;
		bool valid, lifetimeKnown;
		unsigned pads[AP_UNLOCK_DOOR_COUNT];
		AP_UnlockGarageHold garages;
		long long lifetime;
		unsigned frames;
	} opens;
	unsigned letterUnsure; // Complete at the start, before the room told which pads were found.
	int relicGrade;
	struct { uint32_t attempt; int tier, elapsed; } relicGoal; // The target on the race HUD.
	bool invalidRelicLayout;
	bool challengeFinished, ctrWon;
	struct { bool first, final, ending; } oxide; // Personal wins of this session.
	int ctrPrize;
	struct { int countdown, best, place, ms, checked; } held;
	struct { int64_t codes[AP_RESULT_CHECKS]; int count; } sent; // New checks of the race on screen.
	const char *challengeError;
	int challengeErrorFrames;
	bool serverDown; // This room's own server ended and is not started again.
	ap_xcup cup;
	int cupHub, cupPad;
	bool cupReturning;
	long long lastReceipt;
	struct ArchipelagoReserve reserve;
	AP_FeedLines feed;
	// Only check IDs wait for display. A run of pickups can exceed the HUD ring.
	struct { long long *codes; size_t count, capacity; } pendingSends;
	struct APOptions options;
	struct ChaosActivation tilt;
	bool chaosVisuals;
	bool feedLive, noticeInHub;
	u32 feedFrame;
	unsigned feedNoticeID;
	int feedNoticeMS;
	int loadErrorFrames;
} s_ap;

// Feed lines carry an item class, or one of these: a death that did nothing, and
// what an item opened.
enum { HOST_FEED_IGNORED = AP_ITEM_CLASS_FILLER + 1, HOST_FEED_OPEN };

static int HostChecked(int64_t code)
{
	return ap_net_location_checked(code);
}

static int HostCanLoad(int physical)
{
	const ctr_content_pad *pad = ap_content_plan_pad(physical);
	if (!pad || !pad->occupied) { return 0; }
	if (pad->crystal) { return AP_ArenaName(pad->retail_id) != NULL; }
	if (!pad->cup)
	{
		if (pad->retail_id >= 0) { return 1; }
		for (int i = 0; i < pad->mode_count; i++)
		{
			if (ArchipelagoVenue_Level(ap_xvenue_pad_source(pad, pad->modes[i])) < 0) { return 0; }
		}
		return pad->mode_count > 0;
	}
	for (int i = 0; i < AP_CONTENT_CUP_LEGS; i++)
	{
		const ctr_content_leg *leg = &pad->legs[i];
		if (leg->laps < 1 || leg->retail_id >= 18 || (leg->retail_id < 0 && ArchipelagoVenue_Level(ap_xvenue_leg_source(leg)) < 0))
		{
			return 0;
		}
	}
	return 1;
}

static int HostRacer(int racer)
{
	return ArchipelagoKart_RacerState(racer) == AP_RACER_AVAILABLE;
}

// AP_StandaloneRelicTarget uses the raw retail table. Expanded's local
// GAMEPROG_RelicTargetTime applies the player's Adventure difficulty.
static int HostRetailTarget(int track, int tier)
{
	if ((unsigned)track >= 18 || (unsigned)tier >= 3) { return -1; }
	return data.RelicTime[track * 3 + tier];
}

// Which letter of a pad's track an item is, or -1. Custom tracks bring their
// own item codes, so only the bound plan can name them.
static int HostLetterSlot(const ctr_content_pad *pad, int64_t item)
{
	for (int slot = 0; pad && item > 0 && slot < 3; slot++)
	{
		if (pad->letter_items[slot] == item) { return slot; }
	}
	return -1;
}

static void HostLetterReceive(int64_t item)
{
	for (int i = 0; i < AP_UNLOCK_PAD_COUNT; i++)
	{
		const int slot = HostLetterSlot(ap_content_plan_pad(AP_UnlockSlotPad(i)), item);
		if (slot >= 0) { s_ap.letterItems[i] |= 1u << slot; }
	}
}

static int HostLetterReceived(int64_t item)
{
	for (int i = 0; i < AP_UNLOCK_PAD_COUNT; i++)
	{
		const int slot = s_ap.letterItems[i] ? HostLetterSlot(ap_content_plan_pad(AP_UnlockSlotPad(i)), item) : -1;
		if (slot >= 0 && s_ap.letterItems[i] & (1u << slot)) { return 1; }
	}
	return 0;
}

static int HostBossesWon(void)
{
	return ap_net_boss_won_known() ? (int)ap_net_boss_won_bits() : -1;
}

static int HostWumpaMet(void)
{
	return AP_WumpaGoalMet(ctr_wumpa_shop.goal, ap_net_wumpa_lifetime());
}

static int HostSharedLeft(const ctr_content_pad *pad);

static const ap_xroute_io s_io = {
	.plain_left = HostSharedLeft,
	.bosses_won = HostBossesWon,
	.wumpa_met = HostWumpaMet,
	.letter_received = HostLetterReceived,
	.retail_target = HostRetailTarget,
	.racer_unlocked = HostRacer,
	.counts = s_ap.counts,
	.checked = HostChecked,
	.may_load = HostCanLoad,
	.custom_host = ArchipelagoVenue_Level,
	.arenas = 1,
	.trial_letters = 1,
	.allow_replay = 1,
};

static void HostArenaReset(void);
static void HostDeathCupEntered(void);
static int HostArenaRestart(void);

// Expanded represents totals with its ordinary gem, token and relic counters.
// Keep the AP count separate from the model used to illustrate the price.
enum
{
	HOST_ANY_TOKENS = 31u << AP_IDX_TOKEN_RED,
	HOST_ANY_RELICS = 7u << AP_IDX_SAPPHIRE,
	HOST_ANY_GEMS = 31u << AP_IDX_GEM_RED,
};

static bool HostCounter(unsigned mask, struct AdventureUnlockProgress *row)
{
	if (!mask || mask >> AP_ITEM_INDEX_COUNT) { return false; }
	row->family = (mask & (mask - 1)) != 0;
	row->color = 0;
	if (row->family)
	{
		if (!(mask & ~HOST_ANY_TOKENS)) { row->counter = ADV_COUNTER_TOKENS; }
		else if (!(mask & ~HOST_ANY_RELICS)) { row->counter = ADV_COUNTER_RELICS; }
		else if (!(mask & ~HOST_ANY_GEMS)) { row->counter = ADV_COUNTER_GEMS; }
		else { return false; }
		return true;
	}
	int item = 0;
	while (item < AP_ITEM_INDEX_COUNT - 1 && !(mask & (1u << item))) { item++; }
	switch (item)
	{
	case AP_IDX_TROPHY: row->counter = ADV_COUNTER_TROPHIES; break;
	case AP_IDX_KEY: row->counter = ADV_COUNTER_KEYS; break;
	case AP_IDX_SAPPHIRE: row->counter = ADV_COUNTER_RELICS; break;
	case AP_IDX_GOLD: row->counter = ADV_COUNTER_GOLD_RELICS; break;
	case AP_IDX_PLATINUM: row->counter = ADV_COUNTER_PLATINUM_RELICS; break;
	default:
		row->counter = item < AP_IDX_GEM_RED ? ADV_COUNTER_TOKEN_COLOR : ADV_COUNTER_GEMS;
		row->color = item - (item < AP_IDX_GEM_RED ? AP_IDX_TOKEN_RED : AP_IDX_GEM_RED);
		break;
	}
	return true;
}

static bool HostView(int hub, int pad, struct AdventurePadView *view)
{
	// A refused or interrupted connection must never fall back to local rules.
	view->destination = -1;
	if (!s_ap.ready)
	{
		return true;
	}
	ap_xroute_pad_view answer;
	ap_xroute_pad_view_of(&s_ap.session, &s_io, pad, hub,
	                      sdata->advMultiplayer.numPlayers > ADV_MULTIPLAYER_DEFAULT_PLAYERS, &answer);
	view->destination = answer.host_level;
	const ctr_content_pad *entry = ap_content_plan_pad(pad);
	if (entry && entry->cup && entry->gem_cup) { view->destination = entry->gem_cup; }
	view->enterable = answer.enterable;
	view->complete = answer.complete;
	for (int i = 0; i < answer.row_count && i < ADV_RULES_MAX_CLAUSES; i++)
	{
		const ap_xroute_pad_row *rule = &answer.rows[i];
		struct AdventureUnlockProgress *row = &view->requirements[view->requirementCount];
		if (!HostCounter(rule->mask, row)) { continue; }
		row->owned = rule->owned;
		row->needed = rule->needed;
		view->requirementCount++;
	}
	return true;
}

#include "ArchipelagoHidden.c"

static int HostEnterCup(int hub, int pad)
{
	ap_xcup_stage stage;
	if (ap_xcup_enter(&s_ap.cup, &s_io, pad, GAME_TRACKER->numPlyrCurrGame, &stage) != AP_XCUP_OK) { return -1; }
	s_ap.hit.field.count = 0;
	memset(&s_ap.attempt, 0, sizeof(s_ap.attempt));
	HostDeathCupEntered();
	s_ap.cupHub = hub;
	s_ap.cupPad = pad;
	s_ap.cupReturning = false;
	HostFoundLeg(pad, 1);
	return stage.level;
}

static int HostEnterPad(int hub, int pad)
{
	const uint64_t epoch = s_ap.choice.epoch;
	s_ap.choice.epoch = 0;
	if (epoch && (epoch != ap_content_plan_epoch() || s_ap.choice.hub != hub || s_ap.choice.pad != pad)) { return -1; }
	struct AdventurePadView view = {0};
	HostView(hub, pad, &view);
	if (!view.enterable) { return -1; }
	const ctr_content_pad *entry = ap_content_plan_pad(pad);
	s_ap.letters = 0;
	s_ap.relicGrade = -1;
	s_ap.challengeFinished = false;
	s_ap.challengeError = NULL;
	s_ap.challengeErrorFrames = 0;
	if (entry && entry->cup)
	{
		return HostEnterCup(hub, pad);
	}
	if (entry && entry->crystal)
	{
		if (!GAME_TRACKER || GAME_TRACKER->numPlyrCurrGame != 1 ||
		    ap_xroute_enter(&s_ap.session, &s_io, pad, -1, &s_ap.attempt) != AP_XROUTE_OK) { return -1; }
		HostArenaReset();
		s_ap.hit.field.count = 0;
		return s_ap.attempt.host_level;
	}
	const int mode = epoch || !entry || !entry->mode_count ? s_ap.choice.mode : entry->modes[0];
	if (mode != AP_CONTENT_MODE_TROPHY)
	{
		ap_xroute preview;
		if (!GAME_TRACKER || GAME_TRACKER->numPlyrCurrGame != 1 ||
		    ap_xroute_probe_challenge(&s_ap.session, &s_io, pad, hub, 0, mode, &preview) != AP_XROUTE_OK ||
		    preview.host_level < 0 || preview.laps < 1) { return -1; }
	}
	if (ap_xroute_enter(&s_ap.session, &s_io, pad, mode, &s_ap.attempt) != AP_XROUTE_OK)
	{
		return -1;
	}
	s_ap.hit.field.count = 0;
	return s_ap.attempt.host_level;
}

static int HostEnter(int hub, int pad)
{
	const int level = HostEnterPad(hub, pad);
	char line[128];
	snprintf(line, sizeof(line), "[AP TRACE] enter hub=%d pad=%d level=%d racer=%d\n",
	         hub, pad, level, data.characterIDs[0]);
	AP_LogLine(line);
	if (level >= 0) { HostFoundNode(pad); }
	return level;
}

static void HostArrivalTrace(int hub, int previousLevel, int pad, bool cup)
{
	char line[128];
	snprintf(line, sizeof(line), "[AP TRACE] return hub=%d from=%d pad=%d cup=%d\n", hub, previousLevel, pad, cup);
	AP_LogLine(line);
}

static int HostArrival(int hub, int previousLevel)
{
	if (s_ap.cupReturning && s_ap.cupHub == hub)
	{
		s_ap.cupReturning = false;
		HostArrivalTrace(hub, previousLevel, s_ap.cupPad, true);
		return s_ap.cupPad;
	}
	if (s_ap.attempt.attempt && s_ap.attempt.hub == hub && s_ap.attempt.host_level == previousLevel)
	{
		ap_xroute_clear(&s_ap.session);
		s_ap.challengeFinished = false;
		s_ap.letters = 0;
		HostArrivalTrace(hub, previousLevel, s_ap.attempt.physical, false);
		return s_ap.attempt.physical;
	}
	return -1;
}

int ArchipelagoSession_CupID(void)
{
	return ap_xcup_armed(&s_ap.cup) ? s_ap.cup.route.engine_cup : -1;
}

// Named for the garage's racer, as in the native client.
static const char *HostBossCupTitle(int garage, const char *kind)
{
	static char title[96];
	const int racer = ap_content_plan_bosses()->opponent[garage];
	const char *name = racer == PENTA_PENGUIN ? "Penta" : ArchipelagoKart_RacerName(racer);
	snprintf(title, sizeof(title), "%s's %s", name ? name : "Boss", kind);
	return title;
}

const char *ArchipelagoSession_CupTitle(int physical)
{
	if (!s_ap.attached || !ap_content_plan_active()) { return NULL; }
	if (physical < 0)
	{
		if (!ap_xcup_armed(&s_ap.cup)) { return NULL; }
		physical = s_ap.cupPad;
	}
	const ctr_content_pad *entry = ap_content_plan_pad(physical);
	if (!entry || !entry->cup) { return NULL; }
	if (physical >= AP_CONTENT_GARAGE_CUP_PAD) { return HostBossCupTitle(physical - AP_CONTENT_GARAGE_CUP_PAD, "Cup"); }
	if (entry->gem_cup >= 100 && entry->gem_cup <= 104)
	{
		return GAME_LANGUAGE_STRINGS[data.AdvCups[entry->gem_cup - 100].lngIndex_CupName];
	}
	return *entry->room_title ? entry->room_title : "CUP";
}

// A racer-locked pad does not only ask for its racer, it races you as them.
// Cup races and retries keep the seat. Any other level gives it back.
static void HostSeat(int level)
{
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	const ctr_content_pad *pad = s_ap.attached && route->attempt && route->host_level == level ? ap_content_plan_pad(route->physical) : NULL;
	if (pad && pad->racer_lock >= 0) { ArchipelagoKart_Lend(pad->racer_lock); }
	else { ArchipelagoKart_Return(); }
}

static unsigned s_loadGeneration;
static int s_firstFrames;

// Level objects the full instance pool had no room for. A gate among them
// leaves its invisible wall behind.
static int HostMissingObjects(const struct Level *level)
{
	int missing = 0;
	for (unsigned i = 0; level && level->ptrInstDefs && i < level->numInstances; i++)
	{
		missing += level->ptrInstDefs[i].ptrInstance == NULL;
	}
	return missing;
}

void ArchipelagoSession_LevelReady(void)
{
	if (!s_ap.attached) { return; }
	const struct JitPool *pool = &GAME_TRACKER->JitPools.instance;
	char line[160];
	snprintf(line, sizeof(line), "[AP TRACE] ready load=%u level=%d mode=%x racer=%d free=%d/%d missing=%d\n",
	         s_loadGeneration, GAME_TRACKER->levelID, (unsigned)GAME_TRACKER->gameMode1, data.characterIDs[0],
	         pool->free.count, pool->maxItems, HostMissingObjects(GAME_TRACKER->level1));
	AP_LogLine(line);
	s_firstFrames = 2;
}

// The second frame after a load proves that the level survived its first update.
static void HostFirstFrame(void)
{
	if (!s_firstFrames || !GAME_TRACKER || sdata->Loading.stage != LOAD_IDLE || --s_firstFrames) { return; }
	char line[96];
	snprintf(line, sizeof(line), "[AP TRACE] running load=%u level=%d\n", s_loadGeneration, GAME_TRACKER->levelID);
	AP_LogLine(line);
}

void ArchipelagoSession_Load(int level)
{
	if (s_ap.attached && (sdata->Loading.stage != LOAD_REQUESTED || sdata->Loading.Lev_ID_To_Load != level))
	{
		char line[128];
		snprintf(line, sizeof(line), "[AP TRACE] request load=%u from=%d to=%d mode=%x racer=%d\n",
		         ++s_loadGeneration, GAME_TRACKER->levelID, level, (unsigned)GAME_TRACKER->gameMode1, data.characterIDs[0]);
		AP_LogLine(line);
	}
	HostSeat(level);
	ap_xcup *cup = &s_ap.cup;
	if (!cup->armed) { return; }
	// Expanded repeats a request during some fades. Consume each stage once.
	if (!cup->started && cup->staged_level < 0 && level == cup->route.host_level) { return; }
	ap_xcup_on_load_requested(cup, level);
}

int ArchipelagoSession_CustomLoadFailed(int level)
{
	const ap_xroute *route = &s_ap.attempt;
	if (s_ap.attached && level >= NATIVE_TRACK_CUSTOM_ID_BASE && ap_xcup_armed(&s_ap.cup) && s_ap.cup.route.host_level == level)
	{
		s_ap.loadErrorFrames = 450;
		ArchipelagoKart_Return();
		return ArchipelagoSession_CupExit();
	}
	if (!s_ap.attached || !route->attempt || (route->kind != AP_XROUTE_STANDALONE && route->kind != AP_XROUTE_BOSS) ||
	    route->host_level != level || level < NATIVE_TRACK_CUSTOM_ID_BASE ||
	    route->hub < GEM_STONE_VALLEY || route->hub > CITADEL_CITY) { return -1; }
	ap_xroute_clear(&s_ap.session);
	ArchipelagoKart_Return();
	s_ap.loadErrorFrames = 450;
	// Keep the physical pad for HostArrival. A retry rereads both files.
	GAME_TRACKER->podiumRewardID = NOFUNC;
	sdata->Loading.OnBegin.RemBitsConfig0 &= ~ADVENTURE_ARENA;
	sdata->Loading.OnBegin.AddBitsConfig0 |= ADVENTURE_ARENA;
	if (route->kind == AP_XROUTE_BOSS)
	{
		// The garage clears the attempt when its hub loads.
		sdata->Loading.OnBegin.AddBitsConfig0 &= ~ADVENTURE_BOSS;
		sdata->Loading.OnBegin.RemBitsConfig0 |= ADVENTURE_BOSS;
		sdata->Loading.OnBegin.AddBitsConfig8 |= SPAWN_AT_BOSS;
	}
	return route->hub;
}

static int HostChallengeRefused(const char *reason, int status)
{
	const struct GameTracker *g = GAME_TRACKER;
	char line[256];
	snprintf(line, sizeof(line), "[AP CHALLENGE] %s status=%d pad=%d mode=%d attempt=%u level=%d flags=%x/%x\n",
	         reason, status, s_ap.attempt.physical, s_ap.attempt.mode, (unsigned)s_ap.attempt.attempt,
	         g ? g->levelID : -1, g ? (unsigned)g->gameMode1 : 0u, g ? (unsigned)g->gameMode2 : 0u);
	AP_LogLine(line);
	s_ap.challengeError = reason;
	s_ap.challengeErrorFrames = 450;
	return 0;
}

const char *ArchipelagoSession_ChallengeError(void)
{
	return s_ap.challengeErrorFrames > 0 && (ArchipelagoSession_Challenge() != AP_CHALLENGE_NONE || ArchipelagoSession_ArenaTicks()) ? s_ap.challengeError : NULL;
}

static const char *HostChallengeIssue(enum APChallenge challenge, bool retry)
{
	const struct GameTracker *g = GAME_TRACKER;
	const u32 excluded = ADVENTURE_ARENA | ARCADE_MODE | ADVENTURE_CUP | ADVENTURE_BOSS |
	                     TIME_TRIAL | CRYSTAL_CHALLENGE | BATTLE_MODE | MAIN_MENU | LOADING;
	if (!g || g->numPlyrCurrGame != 1 || !g->drivers[0]) { return "AP INVALID RACER"; }
	if (challenge == AP_CHALLENGE_NONE || !(g->gameMode1 & ADVENTURE_MODE) || (g->gameMode1 & excluded) ||
	    (!retry && (g->gameMode1 & END_OF_RACE)) || (g->gameMode2 & CUP_ANY_KIND) ||
	    !!(g->gameMode2 & TOKEN_RACE) != (challenge == AP_CHALLENGE_CTR) ||
	    !!(g->gameMode1 & RELIC_RACE) != (challenge == AP_CHALLENGE_RELIC)) { return "AP MODE MISMATCH"; }
	if (s_ap.attempt.host_level != g->levelID) { return "AP TRACK MISMATCH"; }
	if (s_ap.attempt.laps != g->numLaps) { return "AP LAPS MISMATCH"; }
	if (!retry && !ap_xroute_is_live(&s_ap.session, &s_ap.attempt)) { return "AP STALE ATTEMPT"; }
	return NULL;
}

// A cup race runs with the bits of its route. A boss cup leg is a boss race too.
static bool HostCupMode(const struct GameTracker *g, const ap_xroute *route)
{
	const u32 mode = g->gameMode1 & (ADVENTURE_CUP | ADVENTURE_BOSS);
	return route->garage < 0 ? mode == ADVENTURE_CUP : mode == (ADVENTURE_CUP | ADVENTURE_BOSS) && route->garage == g->bossID;
}

CTR_STATIC_ASSERT(AP_RESULT_CHECKS >= len(((ctr_content_pad *)0)->box_locations) + 2 * AP_ITEMSANITY_WEAPON_COUNT +
                  RACE_FIELD_CONFIG_MAX_RACERS - 1 + 3 + 2 * AP_XROUTE_AWARD_MAX);
static void HostSentAdd(int64_t code);
static void HostSendCheck(int64_t code);
#include "ArchipelagoWeapons.c"

int ArchipelagoSession_Restart(void)
{
	if (s_ap.cup.armed) { ap_xcup_restart(&s_ap.cup); return 1; }
	if (s_ap.attempt.attempt && s_ap.attempt.kind == AP_XROUTE_ARENA) { return HostArenaRestart(); }
	const enum APChallenge challenge = ArchipelagoSession_Challenge();
	if (challenge == AP_CHALLENGE_NONE)
	{
		// Without the first track again, a final of two races ends here.
		return !s_ap.attempt.attempt || ap_xroute_restart(&s_ap.session, &s_ap.attempt) != AP_XROUTE_E_LOCKED;
	}

	// A paused race still owns its route. A settled result needs a fresh
	// entry, which can be refused while a reconnect restores the inventory.
	const ap_xroute *last = &s_ap.attempt;
	const char *issue = HostChallengeIssue(challenge, true);
	if (issue) { return HostChallengeRefused(issue, AP_XROUTE_E_KIND); }
	int status = AP_XROUTE_E_STALE;
	ap_xroute next;
	if (last->session_id == s_ap.session.session_id && last->plan_epoch == ap_content_plan_epoch() &&
	    last->room_identity == ap_content_plan_room_identity())
	{
		if (s_ap.challengeFinished && !s_ap.session.active)
		{
			status = ap_xroute_enter(&s_ap.session, &s_io, last->physical, last->mode, &next);
		}
		else if (!s_ap.challengeFinished && ap_xroute_is_live(&s_ap.session, last))
		{
			status = ap_xroute_restart(&s_ap.session, &next);
		}
	}
	if (status != AP_XROUTE_OK)
	{
		return HostChallengeRefused("AP RETRY BLOCKED", status);
	}
	s_ap.attempt = next;
	s_ap.challengeFinished = false;
	s_ap.letters = 0;
	s_ap.relicGrade = -1;
	s_ap.challengeError = NULL;
	s_ap.challengeErrorFrames = 0;
	return 1;
}

// Losing or restarting the second race goes back to the first.
int ArchipelagoSession_RestartLevel(void)
{
	return s_ap.attached && s_ap.attempt.kind == AP_XROUTE_BOSS && s_ap.attempt.leg >= 0 &&
	       s_ap.attempt.host_level != GAME_TRACKER->levelID ? s_ap.attempt.host_level : -1;
}

int ArchipelagoSession_FinalNext(void)
{
	if (!s_ap.attached || s_ap.attempt.kind != AP_XROUTE_BOSS || s_ap.attempt.leg < 0) { return -1; }
	if (s_ap.session.leg_taken && ap_xroute_final_next(&s_ap.session, &s_io, &s_ap.attempt) != AP_XROUTE_OK) { return -1; }
	return ArchipelagoSession_RestartLevel();
}

bool ArchipelagoSession_KeepsReturn(int level)
{
	return s_ap.attached && s_ap.attempt.kind == AP_XROUTE_BOSS && s_ap.attempt.leg >= 0 && s_ap.attempt.host_level == level &&
	       GAME_TRACKER->levelID != s_ap.attempt.hub;
}

int ArchipelagoSession_RaceLaps(int level, int leg, int seats)
{
	if (s_ap.cup.armed) { return ap_xcup_level_start(&s_ap.cup, level, leg, seats); }
	if (ArchipelagoSession_Challenge() != AP_CHALLENGE_NONE &&
	    (seats != 1 || !ap_xroute_is_live(&s_ap.session, &s_ap.attempt))) { return 0; }
	return s_ap.attempt.attempt && s_ap.attempt.kind != AP_XROUTE_ARENA && s_ap.attempt.host_level == level ? s_ap.attempt.laps : 0;
}

#include "ArchipelagoCrates.c"
static void HostPickup(int64_t code);

int ArchipelagoSession_RelicTarget(int level, int tier)
{
	if (ArchipelagoSession_Challenge() != AP_CHALLENGE_RELIC || s_ap.attempt.host_level != level || (unsigned)tier >= 3) { return -1; }
	const ctr_content_pad *pad = ap_content_plan_pad(s_ap.attempt.physical);
	return pad ? ap_xroute_relic_target(&s_io, pad, tier) : -1;
}

#include "ArchipelagoRelicTarget.c"

enum APChallenge ArchipelagoSession_Challenge(void)
{
	const ap_xroute *r = &s_ap.attempt;
	if (!s_ap.attached || !r->attempt || r->kind != AP_XROUTE_STANDALONE) { return AP_CHALLENGE_NONE; }
	if (r->mode == AP_CONTENT_MODE_CTR) { return AP_CHALLENGE_CTR; }
	if (r->mode == AP_CONTENT_MODE_RELIC) { return AP_CHALLENGE_RELIC; }
	return AP_CHALLENGE_NONE;
}

static bool HostLetterAvailable(const ctr_content_pad *pad, int slot)
{
	const ctr_content_checks *checks = ap_content_plan_checks();
	if (!checks || !pad || (unsigned)slot >= 3) { return false; }
	const long code = pad->letter_locations[slot] > 0 ? (long)pad->letter_locations[slot] : -1;
	return AP_LetterAvailablePure(1, checks->lettersanity, code, HostLetterReceived(pad->letter_items[slot]));
}

// The letters a CTR Challenge needs in this room, and how many can be picked up.
static int HostLettersReady(const ctr_content_pad *pad, int *required)
{
	int available = 0;
	long codes[3];
	for (int slot = 0; slot < 3; slot++) { available += HostLetterAvailable(pad, slot); }
	ap_content_letter_codes(pad, codes);
	*required = AP_LettersRequiredCountPure(1, ap_content_plan_checks()->lettersanity, codes);
	return available;
}

int ArchipelagoSession_LetterAvailable(int model)
{
	if (model < STATIC_C || model > STATIC_R) { return 0; }
	if (ArchipelagoSession_Challenge() != AP_CHALLENGE_CTR || HostChallengeIssue(AP_CHALLENGE_CTR, false)) { return 0; }
	return HostLetterAvailable(ap_content_plan_pad(s_ap.attempt.physical), model - STATIC_C);
}

int ArchipelagoSession_CollectLetter(const struct Driver *driver, int model)
{
	if (!ArchipelagoSession_LetterAvailable(model) || driver != GAME_TRACKER->drivers[0] ||
	    (driver->actionsFlagSet & ACTION_RACE_FINISHED)) { return 0; }
	const int slot = model - STATIC_C;
	const unsigned bit = 1u << slot;
	if (s_ap.letters & bit) { return 0; }
	s_ap.letters |= bit;
	// Each retry needs physical contact again. The location itself persists
	// across attempts and pays on contact, even if the player loses the race.
	const ctr_content_pad *pad = ap_content_plan_pad(s_ap.attempt.physical);
	const int64_t code = pad->letter_locations[slot];
	const int place = AP_UnlockPadSlot(pad->physical);
	if (code > 0 && place >= 0 && !(s_ap.letterChecks[place] & bit) && !HostChecked(code))
	{
		HostSentAdd(code);
		HostPickup(code);
		s_ap.letterChecks[place] |= bit;
	}
	return 1;
}

static int HostPrize(const ap_xroute_award *award, int64_t check);

// Remember what this race sends, for the results. A check counts once and only when it is new.
// Item boxes and letters are in. Weapon crates and fruit stay out: one race can send hundreds.
static void HostSentAdd(int64_t code)
{
	if (code <= 0 || !ap_net_location_exists(code) || HostChecked(code)) { return; }
	for (int i = 0; i < s_ap.sent.count; ++i) { if (s_ap.sent.codes[i] == code) { return; } }
	if (s_ap.sent.count < AP_RESULT_CHECKS) { s_ap.sent.codes[s_ap.sent.count++] = code; }
}

// Every check leaves through here. Only a new one is announced: a retry or a replay sends it again.
static void HostSendCheck(int64_t code)
{
	const bool fresh = ap_net_location_exists(code) && !HostChecked(code);
	ap_net_send_location(code);
	if (fresh) { ArchipelagoSession_CheckSent(code); }
}

static void HostSend(const ap_xroute_award *award)
{
	for (int i = 0; i < award->count; i++)
	{
		HostSentAdd(award->codes[i]);
		HostSendCheck(award->codes[i]);
	}
}

#include "ArchipelagoPodium.c"

void ArchipelagoSession_ChallengeFinish(void)
{
	const enum APChallenge challenge = ArchipelagoSession_Challenge();
	if (s_ap.challengeFinished) { return; }
	const char *issue = HostChallengeIssue(challenge, false);
	if (issue)
	{
		HostChallengeRefused(issue, AP_XROUTE_E_STALE);
		return;
	}
	const struct GameTracker *g = GAME_TRACKER;
	const struct Driver *driver = g->drivers[0];
	if (driver->lapIndex < g->numLaps)
	{
		HostChallengeRefused("AP LAPS INCOMPLETE", AP_XROUTE_E_ARG);
		return;
	}
	ap_xroute_result facts = {0};
	int mode;
	if (challenge == AP_CHALLENGE_CTR)
	{
		mode = AP_CONTENT_MODE_CTR;
		facts.rank = driver->driverRank;
		facts.letter_mask = s_ap.letters;
	}
	else
	{
		mode = AP_CONTENT_MODE_RELIC;
		if (s_ap.invalidRelicLayout) { HostChallengeRefused("AP TIME CRATES UNAVAILABLE", AP_XROUTE_E_ARG); return; }
		if (g->timeCratesInLEV <= 0 || driver->numTimeCrates < 0 || driver->numTimeCrates > g->timeCratesInLEV)
		{
			HostChallengeRefused("AP INVALID CRATES", AP_XROUTE_E_ARG);
			return;
		}
		// Same ten seconds as MainGameEnd_RelicTier. The results animation
		// later deducts these ticks from the displayed clock, one at a time.
		facts.race_time = driver->timeElapsedInRace;
		facts.perfect = driver->numTimeCrates == g->timeCratesInLEV;
		int bonus = facts.perfect ? ADV_RELIC_PERFECT_BONUS_TICKS : 0;
		// Frozen numbered crates can leave less than the bonus. As in native
		// AP that is a finish of no time at all, for the route one tick.
		if (AP_RelicRuntimeActive() && facts.race_time <= bonus) { facts.race_time = bonus + 1; }
		if (facts.race_time <= bonus)
		{
			HostChallengeRefused("AP INVALID TIME", AP_XROUTE_E_ARG);
			return;
		}
		facts.race_time -= bonus;
		const int graded = driver->timeElapsedInRace - bonus;
		AP_RelicReportFinish(graded > 0 ? graded : 0);
	}
	ap_xroute_award award, rungs;
	// A CTR Challenge that replaces the Trophy Race pays the podium by place.
	ap_xroute_rungs(&s_ap.session, &s_io, &s_ap.attempt, driver->driverRank + 1, 1, &rungs);
	int status = ap_xroute_finish_challenge(&s_ap.session, &s_io, &s_ap.attempt, mode, g->levelID, &facts, &award);
	if (status != AP_XROUTE_OK)
	{
		HostChallengeRefused("AP RESULT REFUSED", status);
		return;
	}
	if (mode == AP_CONTENT_MODE_CTR) { HostSend(&rungs); }
	s_ap.challengeFinished = true;
	s_ap.ctrWon = award.token > 0;
	s_ap.ctrPrize = HostPrize(&award, award.token);
	for (int i = 0; i < 3; ++i) { if (award.relic[i] > 0) { s_ap.relicGrade = i; } }
	HostSend(&award);
}

int ArchipelagoSession_CTRWon(void)
{
	return s_ap.challengeFinished && s_ap.ctrWon && ArchipelagoSession_Challenge() == AP_CHALLENGE_CTR;
}

int ArchipelagoSession_CTRPrize(void)
{
	return ArchipelagoSession_CTRWon() ? s_ap.ctrPrize : ADV_REWARD_KIND_NONE;
}

int ArchipelagoSession_RelicGrade(void)
{
	return s_ap.challengeFinished && ArchipelagoSession_Challenge() == AP_CHALLENGE_RELIC ? s_ap.relicGrade : -1;
}

void ArchipelagoSession_CupResult(int level, int leg, int rank, int leader, int finished)
{
	ap_xroute_award award;
	if (finished && s_ap.cup.armed && s_ap.cup.started && s_ap.cup.route.host_level == level && s_ap.cup.route.leg == leg)
	{
		HostRungs(rank + 1, 1);
	}
	if (ap_xcup_leg_result(&s_ap.cup, &s_io, level, leg, rank, leader && (finished || AP_RaceAttemptIsForcedLoss()), !finished, &award) != AP_XCUP_OK)
	{
		return;
	}
	if (award.garage_won >= 0)
	{
		// The points win stands for the garage's boss race.
		ap_net_boss_won_record(AP_BOSS_WON_BIT(award.garage_won));
		const int64_t check = AP_BOSS_VENUE_LOCATION_BASE + award.garage_won;
		if (!HostChecked(check))
		{
			HostSentAdd(check);
			HostSendCheck(check);
		}
	}
	HostSend(&award);
}

// Won, lost or left. A boss cup returns to its garage, any other cup to its pad.
static int HostCupReturn(void)
{
	struct GameTracker *gGT = GAME_TRACKER;
	const bool garage = s_ap.cupPad >= AP_CONTENT_GARAGE_CUP_PAD;
	gGT->cup.trackIndex = 0;
	memset(gGT->cup.points, 0, sizeof(gGT->cup.points));
	gGT->podiumRewardID = NOFUNC;
	gGT->gameMode2 &= ~VEH_FREEZE_PODIUM;
	sdata->Loading.OnBegin.RemBitsConfig0 |= ADVENTURE_CUP;
	sdata->Loading.OnBegin.AddBitsConfig0 |= ADVENTURE_ARENA;
	if (garage)
	{
		sdata->Loading.OnBegin.RemBitsConfig0 |= ADVENTURE_BOSS;
		sdata->Loading.OnBegin.AddBitsConfig8 |= SPAWN_AT_BOSS;
	}
	s_ap.cupReturning = !garage;
	// A garage return never asks HostArrival for a pad.
	if (garage) { HostArrivalTrace(s_ap.cupHub, gGT->levelID, s_ap.cupPad, true); }
	return s_ap.cupHub;
}

int ArchipelagoSession_CupNext(int leg)
{
	ap_xcup_dest dest;
	if (leg < AP_CONTENT_CUP_LEGS)
	{
		ap_xcup_stage stage;
		if (ap_xcup_advance(&s_ap.cup, &s_io, leg, &stage, &dest) == AP_XCUP_OK)
		{
			HostFoundLeg(s_ap.cupPad, leg + 1);
			return stage.level;
		}
	}
	else { ap_xcup_return(&s_ap.cup, &dest); }
	return HostCupReturn();
}

int ArchipelagoSession_CupExit(void)
{
	ap_xcup_dest dest;
	ap_xcup_exit(&s_ap.cup, &dest);
	return HostCupReturn();
}

static void HostOxideWon(const ap_xroute_award *award);

static void HostWin(int kind, int level)
{
	// A temporary outage blocks new entries. The committed race can still
	// finish against its exact bound plan and journal the check for replay.
	if (!s_ap.attempt.attempt || s_ap.attempt.kind != kind || s_ap.attempt.host_level != level || !ap_xroute_is_live(&s_ap.session, &s_ap.attempt))
	{
		return;
	}
	const ap_xroute_result win = {.rank = 0};
	ap_xroute_award award;
	HostRungs(1, 1);
	if (ap_xroute_finish(&s_ap.session, &s_io, &s_ap.attempt, &win, &award) == AP_XROUTE_OK)
	{
		if (kind == AP_XROUTE_BOSS && award.boss)
		{
			ap_net_boss_won_record(AP_BOSS_WON_BIT(s_ap.attempt.garage));
			HostOxideWon(&award);
		}
		HostSend(&award);
	}
}

static void HostTrophyWin(int level)
{
	// A ctr_first route can pay a paired Trophy, but only through its own
	// finish hook with the observed letter slots and finishing position.
	if (s_ap.attempt.mode != AP_CONTENT_MODE_TROPHY) { return; }
	HostWin(AP_XROUTE_STANDALONE, level);
}

static int HostGarageIndex(int hub)
{
	return hub == GEM_STONE_VALLEY ? AP_XROUTE_OXIDE : hub - N_SANITY_BEACH;
}

static void HostGarage(int hub, struct AdventureGarageView *view)
{
	if (!s_ap.ready)
	{
		return;
	}
	const int garage = HostGarageIndex(hub);
	ap_xroute_boss_view answer;
	ap_xroute_boss_view_of(&s_ap.session, &s_io, garage, hub,
	                       sdata->advMultiplayer.numPlayers > ADV_MULTIPLAYER_DEFAULT_PLAYERS, &answer);
	if (!answer.available)
	{
		return;
	}
	view->available = true;
	view->enterable = answer.enterable;
	view->complete = answer.complete;
	view->level = answer.host_level;
	view->final = answer.final;
	view->cup = answer.cup;
	// The garage keeps its own boss's weapons, whoever the room seats there.
	const struct ctr_custom_racer *custom = ArchipelagoKart_Custom(answer.opponent);
	view->boss = (struct AdventureBoss){
		.character = (uint8_t)(custom ? custom->base : answer.opponent), .weapons = (uint8_t)(garage == AP_XROUTE_OXIDE ? ADV_BOSS_NITROS_OXIDE : ADV_BOSS_RIPPER_ROO + garage),
	};
	if (custom) { snprintf(view->boss.custom, sizeof(view->boss.custom), "%s", custom->id); }
}

static int HostGarageLevel(int hub)
{
	struct AdventureGarageView view = {0};
	HostGarage(hub, &view);
	if (view.enterable && view.cup) { return HostEnterCup(hub, AP_CONTENT_GARAGE_CUP_PAD + HostGarageIndex(hub)); }
	if (!view.enterable || ap_xroute_enter_boss(&s_ap.session, &s_io, HostGarageIndex(hub), &s_ap.attempt) != AP_XROUTE_OK)
	{
		return -1;
	}
	return s_ap.attempt.host_level;
}

static int HostEnterGarage(int hub)
{
	const int level = HostGarageLevel(hub);
	if (level >= 0) { HostFoundNode(AP_CONTENT_GARAGE_CUP_PAD + HostGarageIndex(hub)); }
	return level;
}

// A boss race returns to its garage rather than to a pad, so HostArrival
// never sees it. A lost or abandoned one would otherwise block every entry.
static void HostArriveGarage(int hub)
{
	(void)hub;
	if (s_ap.attempt.kind == AP_XROUTE_BOSS)
	{
		if (ap_xroute_is_live(&s_ap.session, &s_ap.attempt))
		{
			ap_xroute_clear(&s_ap.session);
		}
		memset(&s_ap.attempt, 0, sizeof(s_ap.attempt));
	}
}

static void HostBossWin(int bossID, int level)
{
	const ap_xroute *r = &s_ap.attempt;
	const int expected = r->garage != AP_XROUTE_OXIDE ? r->garage :
	                     r->route_code == AP_BOSS_WON_OXIDE_FIRST_CODE ? ADV_BOSS_ID_OXIDE : ADV_BOSS_ID_OXIDE_FINAL;
	if (expected == bossID)
	{
		// A won first race of two pays nothing and waits for the second.
		HostWin(AP_XROUTE_BOSS, level);
	}
}

// AP records the two entrances to Glacier Park together. Expanded uses a
// different order and one door per entrance, so never shift by the door ID.
static unsigned HostDoorBit(int door)
{
	switch (door)
	{
	case ADV_DOOR_BEACH_TO_GEMSTONE_VALLEY: return 1;
	case ADV_DOOR_GEMSTONE_VALLEY_TO_CUPS: return 8;
	case ADV_DOOR_BEACH_TO_GLACIER_PARK:
	case ADV_DOOR_LOST_RUINS_TO_GLACIER_PARK: return 2;
	case ADV_DOOR_GLACIER_PARK_TO_CITADEL_CITY: return 4;
	default: return 0;
	}
}

// Going offline keeps each gate as the room last reported it, so a gate that
// stands open never turns solid. Only a new answer from the room changes it.
static void HostGateAnswer(unsigned bit, struct AdventureUnlockProgress *keys, bool ready, bool *opened)
{
	if (ready)
	{
		const unsigned paid = keys->owned >= keys->needed ? bit : 0;
		const unsigned open = paid & ap_net_doors_history();
		if (paid != (s_ap.gatesPaid & bit) || open != (s_ap.gatesOpen & bit))
		{
			char line[96];
			snprintf(line, sizeof(line), "[AP TRACE] gate bit=%u owned=%d needed=%d open=%d\n", bit, keys->owned, keys->needed, open != 0);
			AP_LogLine(line);
		}
		s_ap.gatesPaid = (s_ap.gatesPaid & ~bit) | paid;
		s_ap.gatesOpen = (s_ap.gatesOpen & ~bit) | open;
	}
	else if (s_ap.gatesPaid & bit)
	{
		keys->owned = keys->needed;
		// A gate opened offline waits in the history until the room takes it.
		s_ap.gatesOpen |= ap_net_doors_history() & bit;
	}
	*opened = (s_ap.gatesPaid & s_ap.gatesOpen & bit) != 0;
}

static bool HostDoor(int door, struct AdventureUnlockProgress *keys, bool *opened)
{
	unsigned bit = HostDoorBit(door);
	if (!bit) { return false; }
	bool ready = s_ap.ready && ap_net_doors_ready();
	*keys = (struct AdventureUnlockProgress){
		.counter = ADV_COUNTER_KEYS, .needed = AP_DoorKeysPure(bit),
		.owned = ready ? s_ap.counts[AP_IDX_KEY] : 0,
	};
	const AP_HubGates *gates = ap_content_plan_hub_gates();
	for (int i = 0; gates->present && i < AP_GATE_COUNT; i++)
	{
		if (bit != 1u << i) { continue; }
		if (!HostCounter(gates->gate[i].mask, keys)) { return false; }
		keys->needed = gates->gate[i].count;
		keys->owned = ready ? AP_GateOwned(&gates->gate[i], s_ap.counts) : 0;
	}
	HostGateAnswer(bit, keys, ready, opened);
	return true;
}

static void HostOpenDoor(int door)
{
	unsigned bit = HostDoorBit(door);
	if (!(ap_net_doors_history() & bit)) { ap_net_doors_record(bit); }
}

// Keep the garage and the tracker on the same reward counter.
// Oxide's sums and goals are told in words by APHub_OxideNeeds.
static int HostGarageRequirements(int hub, struct AdventureUnlockProgress *row)
{
	if (hub == GEM_STONE_VALLEY)
	{
		struct AdventureGarageView oxide = {.level = -1};
		HostGarage(hub, &oxide);
		if (!oxide.available) { return 0; }
		int rows = 0;
		row[rows++] = (struct AdventureUnlockProgress){
			.counter = ADV_COUNTER_KEYS, .owned = s_ap.counts[AP_IDX_KEY], .needed = ctr_cfg.boss_req[AP_XROUTE_OXIDE].count,
		};
		const ctr_content_bosses *b = ap_content_plan_bosses();
		if (oxide.final && b->final_count > 0 && (unsigned)b->final_unlock < 3)
		{
			row[rows++] = (struct AdventureUnlockProgress){
				.counter = (int[]){ADV_COUNTER_RELICS, ADV_COUNTER_GOLD_RELICS, ADV_COUNTER_PLATINUM_RELICS}[b->final_unlock],
				.owned = s_ap.counts[AP_IDX_SAPPHIRE + b->final_unlock], .needed = b->final_count,
			};
		}
		return rows;
	}
	if (!s_ap.ready || hub < N_SANITY_BEACH || hub > CITADEL_CITY || !ap_content_plan_bosses()->present)
	{
		return 0;
	}
	const ctr_req *req = &ctr_cfg.boss_req[hub - N_SANITY_BEACH];
	if (req->type >= 6 && req->type <= 8)
	{
		const AP_HubGate family = {
			.mask = req->type == 6 ? HOST_ANY_TOKENS : req->type == 7 ? HOST_ANY_RELICS : HOST_ANY_GEMS,
			.count = req->count,
		};
		*row = (struct AdventureUnlockProgress){.owned = AP_GateOwned(&family, s_ap.counts), .needed = family.count};
		return HostCounter(family.mask, row);
	}
	int counter, item;
	switch (req->type)
	{
	case 1: counter = ADV_COUNTER_TROPHIES; item = AP_IDX_TROPHY; break;
	case 2: counter = ADV_COUNTER_KEYS; item = AP_IDX_KEY; break;
	case 3:
	case 5:
		if (req->colour < 0 || req->colour > 4) { return 0; }
		counter = req->type == 3 ? ADV_COUNTER_TOKEN_COLOR : ADV_COUNTER_GEMS;
		item = (req->type == 3 ? AP_IDX_TOKEN_RED : AP_IDX_GEM_RED) + req->colour;
		break;
	case 4:
		if (req->colour < 0 || req->colour > 2) { return 0; }
		counter = (int[]){ADV_COUNTER_RELICS, ADV_COUNTER_GOLD_RELICS, ADV_COUNTER_PLATINUM_RELICS}[req->colour];
		item = AP_IDX_SAPPHIRE + req->colour;
		break;
	default: return 0;
	}
	*row = (struct AdventureUnlockProgress){
		.counter = counter, .owned = s_ap.counts[item], .needed = req->count,
		.color = req->type == 3 || req->type == 5 ? req->colour : 0,
	};
	return 1;
}

static struct AdventureRewardTotals HostTotals(void)
{
	struct AdventureRewardTotals totals = {
		.trophies = s_ap.counts[AP_IDX_TROPHY],
		.keys = s_ap.counts[AP_IDX_KEY],
		.sapphireRelics = s_ap.counts[AP_IDX_SAPPHIRE],
		.goldRelics = s_ap.counts[AP_IDX_GOLD],
		.platinumRelics = s_ap.counts[AP_IDX_PLATINUM],
	};
	for (int i = 0; i < ADV_RULES_TOKEN_COLOR_COUNT; ++i)
	{
		totals.tokensByColor[i] = s_ap.counts[AP_IDX_TOKEN_RED + i];
		totals.tokensTotal += totals.tokensByColor[i];
		totals.gems += s_ap.counts[AP_IDX_GEM_RED + i];
	}
	return totals;
}

static int HostOpponents(struct CharacterReference *out, int capacity);

static const struct AdventurePadHost s_host = {
	.opponents = HostOpponents,
	.totals = HostTotals,
	.door = HostDoor,
	.openDoor = HostOpenDoor,
	.garageRequirements = HostGarageRequirements,
	.garage = HostGarage,
	.enterGarage = HostEnterGarage,
	.arriveGarage = HostArriveGarage,
	.bossWin = HostBossWin,
	.view = HostView,
	.enter = HostEnter,
	.arrival = HostArrival,
	.trophyWin = HostTrophyWin,
};

static const char *VerifyInstalledVenue(void)
{
	const bool found = ArchipelagoVenue_Resolve(NativeTrackLibrary_Current());
	int count;
	const int *missing = ArchipelagoVenue_Missing(&count);
	APSeedRequirements_Capture(missing, count);
	return found ? NULL : ArchipelagoVenue_Error();
}

int ArchipelagoSession_Connect(const char *uuid, const char *uri, const char *slot, const char *password, const char *cardDirectory)
{
	if (s_ap.attached || !uri || !*uri || !slot || !*slot || !uuid || !*uuid || !cardDirectory || !*cardDirectory)
	{
		return -1;
	}
	ctr_cfg_set_vanilla_cup_legs(data.advCupTrackIDs);
	snprintf(s_ap.uuid, sizeof(s_ap.uuid), "%s", uuid);
	if (ap_net_init(uuid, "Crash Team Racing", uri) != 0)
	{
		return -1;
	}
	ap_net_set_venue_verifier(VerifyInstalledVenue);
#if defined(CTR_AP_LAP_UPLOAD)
	APLaps_LeaveTrack();
#endif
	ap_net_set_save_card_directory(cardDirectory);
	ap_net_connect_slot(slot, password);
	s_ap.attached = true;
	AdventureSession_SetPadHost(&s_host);
	return 0;
}

// The same open slot on a new line, for a private server that came back on another
// port. The transport still refuses any other room.
void ArchipelagoSession_Redial(const char *uri, const char *slot, const char *password)
{
	if (!s_ap.attached) { return; }
#if defined(CTR_AP_LAP_UPLOAD)
	APLaps_Restart();
#endif
	ap_net_shutdown();
	if (ap_net_init(s_ap.uuid, "Crash Team Racing", uri) == 0) { ap_net_connect_slot(slot, password); }
}

void ArchipelagoSession_ServerDown(bool down) { s_ap.serverDown = down; }

void ArchipelagoSession_ExpectRoom(unsigned long long identity)
{
	if (s_ap.attached && !s_ap.ready)
	{
		ap_net_expect_room(identity);
	}
}

unsigned long long ArchipelagoSession_Room(void)
{
	return s_ap.ready ? ap_content_plan_room_identity() : 0;
}

unsigned long long ArchipelagoSession_OtherRoom(void)
{
	return s_ap.attached ? ap_net_other_room() : 0;
}

void ArchipelagoSession_HubStatus(char *status, int size, char *bank, int bankSize)
{
	bank[0] = 0;
	if (!s_ap.ready)
	{
		snprintf(status, size, "%s", s_ap.serverDown ? "SOLO SERVER STOPPED  REOPEN THE SLOT" :
		         ArchipelagoSession_Error() ? "AP DISCONNECTED  REOPEN SLOT" : "AP RECONNECTING");
		return;
	}
	if (s_ap.loadErrorFrames > 0)
	{
		snprintf(status, size, "AP  TRACK LOAD FAILED");
		return;
	}
	if (s_ap.challengeErrorFrames > 0)
	{
		snprintf(status, size, "%s", s_ap.challengeError);
		return;
	}
	if (ctr_cfg.goal_bosses > 0 && ap_net_boss_won_known())
	{
		snprintf(status, size, "%s %d/%d  BOSSES %d/%d", s_ap.goalSent ? "GOAL MET" : "AP",
		         ap_net_checked_count(), ap_net_location_count(), AP_BossWonCount(ap_net_boss_won_bits()), ctr_cfg.goal_bosses);
	}
	else
	{
		snprintf(status, size, "%s %d/%d", s_ap.goalSent ? "GOAL MET" : "AP", ap_net_checked_count(), ap_net_location_count());
	}
	if (AP_WumpaBankingActive(&ctr_wumpa_shop))
	{
		if (ap_net_wumpa_ready()) { AP_WumpaHubLine(bank, bankSize, ap_net_wumpa_balance(), ap_net_wumpa_lifetime()); }
		else { snprintf(bank, bankSize, "WUMPA ..."); }
	}
}

int ArchipelagoSession_FeedEnabled(void)
{
	return s_ap.options.feed != AP_SHOW_NONE;
}

static void HostFeedReset(void)
{
	free(s_ap.pendingSends.codes);
	memset(&s_ap.pendingSends, 0, sizeof(s_ap.pendingSends));
	AP_FeedLinesReset(&s_ap.feed);
	s_ap.feedNoticeID = 0;
	s_ap.feedNoticeMS = 0;
}

void ArchipelagoSession_SetFeedEnabled(int enabled)
{
	s_ap.options.feed = enabled ? AP_SHOW_ALL : AP_SHOW_NONE;
	if (!enabled) { HostFeedReset(); }
}

// A line of the game's own in the item feed.
void ArchipelagoSession_Notice(const char *text)
{
	if (s_ap.ready && ArchipelagoSession_FeedEnabled()) { AP_FeedLinesEnqueue(&s_ap.feed, text, AP_ITEM_CLASS_USEFUL, 0); }
}

struct APOptions ArchipelagoSession_Options(void) { return s_ap.options; }

int ArchipelagoSession_Difficulty(void)
{
	_Static_assert(AI_DIFF_COUNT == AP_DIFFICULTIES, "the options page lists every preset");
	return s_ap.attached ? s_aiDiffValues[s_ap.options.difficulty] : 0;
}
bool ArchipelagoSession_BossTheme(void) { return !s_ap.attached || !s_ap.options.trackMusic; }
bool ArchipelagoSession_SteadyMap(void) { return s_ap.attached && s_ap.options.steadyMap; }

static void HostRefillSends(long long shown);
void ArchipelagoSession_ApplyOptions(struct APOptions p)
{
	if (!APOptions_Valid(p)) { return; }
	if (p.feed == AP_SHOW_NONE) { HostFeedReset(); }
	else if (p.feed == AP_SHOW_IMPORTANT) { AP_FeedLinesFilterImportant(&s_ap.feed); }
	if (p.banners != s_ap.options.banners && !s_ap.noticeInHub) { s_ap.feedNoticeMS = 0; }
	s_ap.options = p;
	if (p.feed == AP_SHOW_IMPORTANT) { HostRefillSends(0); }
}

int ArchipelagoSession_RaceBank(char *line, int capacity)
{
	if (!s_ap.ready || s_ap.options.hideBank || !AP_WumpaBankingActive(&ctr_wumpa_shop)) { return 0; }
	if (!ap_net_wumpa_ready()) { return snprintf(line, capacity, "WUMPA ..."); }
	return AP_WumpaHubLine(line, capacity, ap_net_wumpa_balance(), ap_net_wumpa_lifetime());
}

static void HostSurfaceReceive(long long item)
{
	const long long surface = item - AP_ITEM_BASE - AP_SURFACE_ITEM_FIRST_INDEX;
	if (surface >= 0 && surface < AP_SURFACE_ITEM_COUNT && !s_ap.surfaces[surface])
	{
		s_ap.surfaces[surface] = 1;
#if defined(CTR_AP_LAP_UPLOAD)
		AP_NavRec_NotePhysicsEffect();
#endif
	}
}

// Only local locations have meaning in this room's tracker. Never name a
// hidden route, even when the item reached the feed before discovery did.
static void HostReceiptSource(AP_FeedLine *line, int64_t code)
{
	char source[64];
	if (line->copies > 1)
	{
		// The receipt store already rebuilt the count and item from baseText.
		snprintf(source, sizeof(source), "%d CHECKS", line->copies);
	}
	else
	{
		const char *title = ap_content_plan_check_title(code);
		if (!title) { return; }
		if (ap_content_plan_hidden()->present)
		{
			int count;
			const ctr_tracker_route *routes = ap_content_plan_routes(code, &count);
			int i = 0;
			while (i < count && (HostHiddenNode(routes[i].node) || HostHiddenLeg(routes[i].node, routes[i].leg))) { ++i; }
			if (i == count) { return; }
		}
		const char *action = strrchr(title, ':');
		if (!AP_RewardTextName(action ? action + 1 : title, source, sizeof(source) - 1) || AP_RewardTextIsUnknown(source)) { return; }
	}
	// The retail font has no parentheses. Keep the compact row readable.
	enum { DOCK_LIMIT = 40 };
	int used = (int)strlen(line->text);
	if (used + 3 + AP_REWARD_TEXT_MIN_PART > DOCK_LIMIT) { return; }
	memcpy(line->text + used, " - ", 3);
	used += 3;
	AP_RewardTextCopyCut(line->text, &used, source, DOCK_LIMIT - used);
	line->text[used] = '\0';
}

// "ITEM FROM PLAYER" or "ITEM TO PLAYER" in `glyphs`. Reserve a recognisable part of
// each name: the player keeps `share` glyphs, the item the rest.
static void HostNamesText(char *line, int glyphs, int share, char *item, const char *joint, const char *player, bool ctr)
{
	int used = 0;
	if (*player)
	{
		const int length = (int)strlen(player), between = (int)strlen(joint);
		const int available = glyphs - between - (length < share ? length : share);
		if (ctr) { AP_ItemAliasFit(item, available); }
		AP_RewardTextCopyCut(line, &used, item, available);
		memcpy(line + used, joint, (size_t)between);
		used += between;
		AP_RewardTextCopyCut(line, &used, player, glyphs - used);
	}
	else
	{
		if (ctr) { AP_ItemAliasFit(item, glyphs); }
		AP_RewardTextCopyCut(line, &used, item, glyphs);
	}
	line[used] = '\0';
}

// A feed row, short enough for narrow screens.
static void HostFeedText(char line[AP_FEED_TEXT_CAP], char *item, const char *joint, const char *player, bool ctr)
{
	enum { MAX_GLYPHS = 30, MAX_PLAYER = 10 };
	HostNamesText(line, MAX_GLYPHS, MAX_PLAYER, item, joint, player, ctr);
}

// True while the check still needs its first live row. Scouting can finish
// after the check was sent, especially on a same-room reconnect.
static bool HostQueueSend(long long code)
{
	long long id = 0;
	int player = -1;
	unsigned flags = 0;
	if (AP_FeedLinesFindSent(&s_ap.feed, code)) { return true; }
	if (!ap_net_scout_known(code, &id, &player, &flags)) { return true; }
	if (player == ap_net_self_slot()) { return false; }
	const AP_ItemClass type = AP_ItemFlagsClass(flags);
	if (s_ap.options.feed == AP_SHOW_IMPORTANT && type == AP_ITEM_CLASS_FILLER) { return false; }
	if (s_ap.feed.qcount >= AP_FEED_NORMAL_LIMIT) { return true; }
	// Keep the full 64-byte racer name plus the upgrade until HostFeedText fits both.
	char raw[128] = "", owner[128] = "", name[128], to[32], line[AP_FEED_TEXT_CAP];
	ap_net_scout_text(code, raw, sizeof(raw), owner, sizeof(owner));
	// Ids are only ours for a CTR player.
	const bool ctr = ap_net_player_is_ctr(player);
	if (ctr) { AP_ItemDisplayAliasNamed(id, raw, raw, sizeof(raw)); }
	AP_RewardTextName(raw, name, sizeof(name) - 1);
	if (AP_RewardTextIsUnknown(name)) { strcpy(name, "AP ITEM"); }
	AP_RewardTextName(owner, to, sizeof(to) - 1);
	if (AP_RewardTextIsUnknown(to)) { snprintf(to, sizeof(to), "P%d", player); }
	HostFeedText(line, name, " TO ", to, ctr);
	AP_FeedLine *sent = AP_FeedLinesEnqueue(&s_ap.feed, line, type, 0);
	sent->sentLocation = code;
	sent->unimportant = type == AP_ITEM_CLASS_FILLER;
	return true;
}

void ArchipelagoSession_CheckSent(long long code)
{
	if (!s_ap.attached || !ArchipelagoSession_FeedEnabled() || code <= 0) { return; }
	for (size_t i = 0; i < s_ap.pendingSends.count; ++i)
		if (s_ap.pendingSends.codes[i] == code) { return; }
	HostRefillSends(0); // earlier checks go first when a notice left the queue
	if (AP_FeedLinesFindSent(&s_ap.feed, code) || !HostQueueSend(code)) { return; }
	if (s_ap.pendingSends.count == s_ap.pendingSends.capacity)
	{
		const size_t capacity = s_ap.pendingSends.capacity ? 2 * s_ap.pendingSends.capacity : AP_FEED_NORMAL_LIMIT;
		if (capacity > SIZE_MAX / sizeof(long long)) { return; }
		long long *codes = realloc(s_ap.pendingSends.codes, capacity * sizeof(*codes));
		if (!codes) { return; }
		s_ap.pendingSends.codes = codes;
		s_ap.pendingSends.capacity = capacity;
	}
	s_ap.pendingSends.codes[s_ap.pendingSends.count++] = code;
}

// Only promotion counts as display. Results, reconnects and ordinary feed
// overflow must not consume an unseen send. Never resend a network check here.
static void HostRefillSends(long long shown)
{
	size_t kept = 0;
	for (size_t i = 0; i < s_ap.pendingSends.count; ++i)
	{
		const long long code = s_ap.pendingSends.codes[i];
		if (code != shown && HostQueueSend(code))
			s_ap.pendingSends.codes[kept++] = code;
	}
	s_ap.pendingSends.count = kept;
}

static void HostReceipt(long long item, int position)
{
	if (!ArchipelagoSession_FeedEnabled() || !s_ap.feedLive) { return; }
	const int64_t location = ap_net_recv_batch_location(position);
	// Live /send and !getitem use -1. Starting items (-2) have no live row.
	if (location <= 0 && location != -1) { return; }
	const int sender = ap_net_recv_batch_player(position);
	const AP_ItemClass type = AP_ItemFlagsClass(ap_net_recv_batch_flags(position));
	if (s_ap.options.feed == AP_SHOW_IMPORTANT && type == AP_ITEM_CLASS_FILLER) { return; }
	char raw[128] = "", player[128] = "", name[128], alias[128], from[32] = "";
	ap_net_item_text(item, sender, raw, sizeof(raw), player, sizeof(player));
	const char *display = ArchipelagoKart_CombinedText(item, alias, sizeof(alias)) || AP_ItemDisplayAliasNamed(item, raw, alias, sizeof(alias)) ? alias : raw;
	// The native sanitizer counts glyphs, excluding its trailing NUL.
	AP_RewardTextName(display, name, sizeof(name) - 1);
	if (AP_RewardTextIsUnknown(name)) { strcpy(name, "AP ITEM"); }
	if (sender > 0 && sender != ap_net_self_slot())
	{
		AP_RewardTextName(player, from, sizeof(from) - 1);
		if (AP_RewardTextIsUnknown(from)) { snprintf(from, sizeof(from), "P%d", sender); }
	}

	char line[AP_FEED_TEXT_CAP];
	HostFeedText(line, name, " FROM ", from, true);
	// Keep the AP class as the feed's palette index until presentation.
	AP_FeedLine *receipt = AP_FeedLinesReceipt(&s_ap.feed, item, sender, type == AP_ITEM_CLASS_FILLER, line, type);
	if (location > 0 && sender > 0 && sender == ap_net_self_slot()) { HostReceiptSource(receipt, location); }
}

int ArchipelagoSession_SentCount(void)
{
	return s_ap.attached ? s_ap.sent.count : 0;
}

int ArchipelagoSession_SentLine(int index, char *line, int size, int glyphs)
{
	static const char found[] = "YOU FOUND ", sent[] = "SENT ", to[] = " TO ";
	const int count = ArchipelagoSession_SentCount();
	if (!line || size <= 0) { return count; }
	line[0] = 0;
	if (size <= AP_RESULT_MIN_GLYPHS || (unsigned)index >= (unsigned)count) { return count; }
	glyphs = glyphs < AP_RESULT_MIN_GLYPHS ? AP_RESULT_MIN_GLYPHS : glyphs;
	if (glyphs >= size) { glyphs = size - 1; }
	const int64_t code = s_ap.sent.codes[index];
	AP_FeedLinesRetireVisibleSent(&s_ap.feed, code);
	char rawItem[128], rawOwner[80], item[128] = "", owner[80] = "";
	long long id = 0;
	int player = -1;
	const bool scouted = ap_net_scout_known(code, &id, &player, NULL) && ap_net_scout_text(code, rawItem, sizeof(rawItem), rawOwner, sizeof(rawOwner));
	// Ids are only ours for a CTR player. The font lacks part of what other games put in a name.
	const bool ctr = scouted && (player == ap_net_self_slot() || ap_net_player_is_ctr(player));
	if (scouted)
	{
		if (ctr) { AP_ItemDisplayAliasNamed(id, rawItem, rawItem, sizeof(rawItem)); }
		AP_RewardTextName(rawItem, item, sizeof(item));
		AP_RewardTextName(rawOwner, owner, sizeof(owner));
	}
	if (!*item || AP_RewardTextIsUnknown(item))
	{
		const char *check = ap_content_plan_check_title(code);
		snprintf(line, size, "CHECK SENT: %s", check ? check : "ARCHIPELAGO");
	}
	else if (player == ap_net_self_slot())
	{
		const int start = snprintf(line, size, "%s", found);
		HostNamesText(line + start, glyphs - start, 0, item, "", "", ctr);
	}
	else
	{
		// Half for the player at most, so neither name pushes the other out.
		const int start = snprintf(line, size, "%s", sent), names = glyphs - start;
		HostNamesText(line + start, names, (names - (int)strlen(to)) / 2, item, to, *owner ? owner : "ANOTHER PLAYER", ctr);
	}
	return s_ap.sent.count;
}

int ArchipelagoSession_FeedNoticeMS(int row)
{
	if (row < 0 || row >= s_ap.feed.vcount || s_ap.feed.vis[row].receiptID != s_ap.feedNoticeID ||
	    s_ap.feed.vis[row].sentLocation || s_ap.feed.vis[row].color == HOST_FEED_OPEN) { return 0; }
	return s_ap.feedNoticeMS;
}

static void HostFeedTick(const struct GameTracker *game)
{
	AP_FeedLines *feed = &s_ap.feed;
	const bool hub = game && (game->gameMode1 & ADVENTURE_ARENA);
	if (s_ap.feedNoticeMS > 0)
	{
		// Moving into a race docks an existing notice permanently.
		s_ap.feedNoticeMS = hub == s_ap.noticeInHub && game->elapsedTimeMS < s_ap.feedNoticeMS ? s_ap.feedNoticeMS - game->elapsedTimeMS : 0;
	}
	AP_FeedLinesReceiptTick(feed);
	AP_FeedLinesAge(feed);
	for (int i = 0; i < feed->vcount; ++i)
	{
		// Give the docked row its usual full dwell even at high frame rates.
		if (ArchipelagoSession_FeedNoticeMS(i)) { feed->vis[i].framesLeft = AP_FEED_LIFETIME_FRAMES; }
	}
	if (!feed->qcount && s_ap.pendingSends.count) { HostRefillSends(0); }
	if (!feed->qcount) { return; }
	const bool urgent = AP_FeedLinesPreferUrgent(feed);
	const int type = feed->queue[feed->qhead].color;
	// A banner is for what the player got. A sent item keeps to a row.
	const bool announce = !feed->queue[feed->qhead].sentLocation &&
	                      ((type == AP_ITEM_CLASS_PROGRESSION && (hub || s_ap.options.banners != AP_RACE_COMPACT)) ||
	                       (type == AP_ITEM_CLASS_USEFUL && (hub || s_ap.options.banners == AP_RACE_BOTH)));
	// Keep important bursts in FIFO order, with only one full-size title.
	if (announce && s_ap.feedNoticeMS && !feed->stagger) { return; }
	if (urgent) { AP_FeedLinesYieldSent(feed); }
	const int previousCount = feed->vcount;
	// Native AP's cue, the retail ten Wumpa Fruit sound. The hub stays quiet.
	const int cue = AP_FeedLinesPromote(feed);
	if (feed->vcount > previousCount && s_ap.pendingSends.count)
		HostRefillSends(feed->vis[previousCount].sentLocation);
	if (cue && game && !hub && !s_ap.options.muteCue) { OtherFX_Play(0x41, 1); }
	if (announce && feed->vcount > previousCount)
	{
		s_ap.noticeInHub = hub;
		s_ap.feedNoticeID = feed->vis[previousCount].receiptID;
		s_ap.feedNoticeMS = CHAOS_ACTIVATION_NOTICE_MS + CHAOS_ACTIVATION_DOCK_MS;
	}
}

const char *ArchipelagoSession_FeedLine(int row, int *color)
{
	static const int colors[] = {
		[AP_ITEM_CLASS_PROGRESSION] = N_GIN_PURPLE, [AP_ITEM_CLASS_USEFUL] = CRASH_BLUE,
		[AP_ITEM_CLASS_TRAP] = CORTEX_RED, [AP_ITEM_CLASS_FILLER] = POLAR_CYAN,
		[HOST_FEED_IGNORED] = ORANGE, [HOST_FEED_OPEN] = LIGHT_GREEN,
	};
	if (!s_ap.ready || !s_ap.feedLive || !ArchipelagoSession_FeedEnabled() || row < 0) { return NULL; }
	AP_FeedLines *feed = &s_ap.feed;
	if (row == 0 && s_ap.feedFrame != (u32)sdata->frameCounter)
	{
		s_ap.feedFrame = sdata->frameCounter;
		HostFeedTick(GAME_TRACKER);
	}
	if (row >= feed->vcount) { return NULL; }
	if (color) { *color = colors[feed->vis[row].color]; }
	const AP_FeedLine *line = &feed->vis[row];
	if (line->receiptID && ArchipelagoSession_FeedNoticeMS(row) > CHAOS_ACTIVATION_DOCK_MS) { return line->baseText; }
	return line->text;
}

int ArchipelagoSession_Terrain(const struct Driver *driver, int terrain, bool natural)
{
	const bool player = s_ap.attached && GAME_TRACKER && driver && driver == GAME_TRACKER->drivers[0];
	return AP_SurfaceResolveTerrainMud(terrain, natural, player, s_ap.surfaces, player && AP_TrapMudSeason(GAME_TRACKER->drivers[0]));
}

int ArchipelagoSession_Racer(void)
{
	return s_ap.ready ? ctr_cfg.starting_character : -1;
}

const char *ArchipelagoSession_Error(void)
{
	if (s_ap.attached && (ap_net_status() == AP_NET_STATUS_ERROR || ap_net_status() == AP_NET_STATUS_RETRY_STOPPED))
	{
		const char *message = ap_net_last_error();
		return message && *message ? message : "CONNECTION FAILED";
	}
	return NULL;
}

// As in native AP, a complete set behind a gate waits until the challenge
// opens. Initial inventory and same-room replays must not flood the feed.
static void HostLetterNotices(bool baseline)
{
	const ctr_content_checks *checks = ap_content_plan_checks();
	if (!checks || checks->lettersanity < 2) { return; }
	for (int i = 0; i < AP_UNLOCK_PAD_COUNT; i++)
	{
		const unsigned bit = 1u << i;
		if (s_ap.letterAnnounced & bit) { continue; }
		const ctr_content_pad *pad = ap_content_plan_pad(AP_UnlockSlotPad(i));
		if (!pad || !pad->occupied || ap_content_mode_slot(pad, AP_CONTENT_MODE_CTR) < 0 ||
		    !s_ap.letterItems[i]) { continue; }
		int required;
		if (HostLettersReady(pad, &required) < required) { continue; }
		bool replay = baseline;
		if (baseline && HostHiddenNode(pad->physical) && !ap_net_discoveries_ready() && !(s_ap.letterHeld & bit)) { s_ap.letterUnsure |= bit; }
		else if ((s_ap.letterUnsure & bit) && ap_net_discoveries_ready())
		{
			// Now it shows whether this was announced on an earlier day.
			s_ap.letterUnsure &= ~bit;
			if (!HostHiddenNode(pad->physical))
			{
				s_ap.letterHeld &= ~bit;
				replay = true;
			}
		}
		// A pad nobody has found yet cannot be named, so its notice waits as well.
		if (HostHiddenNode(pad->physical) || !ap_content_mode_open(pad, AP_CONTENT_MODE_CTR, s_ap.counts, HostChecked) ||
		    (pad->racer_lock >= 0 && !HostRacer(pad->racer_lock)))
		{
			s_ap.letterHeld |= bit;
			continue;
		}
		if ((!replay || (s_ap.letterHeld & bit)) && ArchipelagoSession_FeedEnabled())
		{
			enum { MAX_TITLE = 17 }; // 30 glyphs with the rest
			char title[64], line[AP_FEED_TEXT_CAP];
			int used = 0;
			AP_RewardTextName(*pad->room_title ? pad->room_title : pad->display_name, title, sizeof(title) - 1);
			AP_RewardTextCopyCut(line, &used, title, MAX_TITLE);
			snprintf(line + used, sizeof(line) - used, ": ALL LETTERS");
			// Announced once, so it is held until its first draw.
			AP_FeedLinesEnqueueNotice(&s_ap.feed, line, AP_ITEM_CLASS_USEFUL, 1, 1);
		}
		s_ap.letterHeld &= ~bit;
		s_ap.letterAnnounced |= bit;
	}
}

static void HostGoal(void);
static void HostOpensUpdate(bool received);
static void HostOpensFrame(bool baseline, bool received);
static void HostHelpersReplay(void);
static void HostKitReset(void);
static bool HostGauntletCup(const ap_xroute *route);
static int HostGauntletRacer(const ap_xroute *route);
static void HostHelpersReceive(long long item);
static void HostHelpersFrame(void);
static void HostTrapFrame(void);
static void HostTrapClose(void);
static void HostDeathReceive(long long item);
static void HostDeathConnected(void);
static void HostDeathFrame(void);
static void HostDeathClose(void);

void ArchipelagoSession_Frame(void)
{
	ArchipelagoSession_FrameTimed(NULL);
}

void ArchipelagoSession_FrameTimed(void (*pollTimer)(bool begin))
{
	if (!s_ap.attached)
	{
		return;
	}
	// Each race, retry and cup race starts with an empty list of sent checks, also while the line is down.
	if (GAME_TRACKER && (GAME_TRACKER->gameMode1 & (ADVENTURE_ARENA | START_OF_RACE))) { s_ap.sent.count = 0; }
	HostTrapFrame();
	if (pollTimer) { pollTimer(true); }
	ap_net_poll();
	if (pollTimer) { pollTimer(false); }
	HostFirstFrame();
	s_ap.ready = ap_net_is_connected() && ap_content_plan_active() && ap_content_plan_room_current();
	if (s_ap.ready && s_ap.chaosVisuals && !ap_content_plan_allow_chaos())
	{
		s_ap.chaosVisuals = false;
		sdata->chaosSettings.armed = false;
	}
	ArchipelagoShop_Frame();
	ArchipelagoKart_Frame();
	HostHelpersFrame();
	if (!s_ap.ready)
	{
		HostDeathFrame();
		APReserve_Frame(&s_ap.reserve, GAME_TRACKER, false);
		s_ap.goalSent = s_ap.goalArmed = s_ap.creditsPending = false;
		return;
	}
	bool reset = ap_net_take_recv_reset();
	if (reset)
	{
		HostVerifyReset();
		s_ap.goalSent = s_ap.goalArmed = s_ap.creditsPending = false;
		s_ap.feedLive = false;
		HostTrapClose(); // as in native AP, no trap outlives a reconnect
		AP_FeedLinesKeepUnseen(&s_ap.feed, AP_ITEM_CLASS_TRAP);
		s_ap.feedNoticeID = 0;
		s_ap.feedNoticeMS = 0;
		ArchipelagoShop_ReceiptsReset();
		HostHelpersReplay();
		HostDeathConnected();
		APWeapons_Replay();
		APReserve_Replay(&s_ap.reserve);
		s_ap.hit.sent = 0;
		memset(s_ap.hit.customSent, 0, sizeof(s_ap.hit.customSent));
		memset(s_ap.counts, 0, sizeof(s_ap.counts));
		memset(s_ap.surfaces, 0, sizeof(s_ap.surfaces));
		memset(s_ap.letterItems, 0, sizeof(s_ap.letterItems));
		ctr_cfg.relic_boxes.received = 0;
		s_ap.boxColors = false;
		s_ap.padPreview = false;
		s_ap.pickupColors = false;
		// Reset the receipt stream independently of the active race. The
		// transport refuses any other room until this AP slot is closed.
		if (!s_ap.session.session_id)
		{
			ap_xroute_session_init(&s_ap.session);
			ap_xcup_init(&s_ap.cup, &s_ap.session);
		}
	}
	// ap_net_drain_items retains sender, flags and index for 64 items per batch.
	long long items[64];
	int n = ap_net_drain_items(items, sizeof(items) / sizeof(items[0]));
	if (n && s_ap.feedLive) { HostOpensUpdate(false); }
	if (s_ap.loadErrorFrames > 0 && GAME_TRACKER && (GAME_TRACKER->gameMode1 & ADVENTURE_ARENA)) { s_ap.loadErrorFrames--; }
	if (s_ap.challengeErrorFrames > 0 && GAME_TRACKER && (GAME_TRACKER->gameMode1 & ADVENTURE_ARENA)) { s_ap.challengeErrorFrames--; }
	for (int i = 0; i < n; i++)
	{
		const long long index = ap_net_recv_batch_index(i);
		HostVerifyReceive(items[i], i);
		HostLetterReceive(items[i]);
		ArchipelagoShop_Receipt(items[i], index);
		APWeapons_Receive(items[i]);
		APReserve_Receive(&s_ap.reserve, items[i], index);
		if (index >= s_ap.lastReceipt)
		{
			ArchipelagoKart_Receive(items[i]);
			s_ap.lastReceipt = index + 1;
			HostReceipt(items[i], i);
		}
		HostSurfaceReceive(items[i]);
		HostCrateReceive(items[i]);
		HostDeathReceive(items[i]);
		HostHelpersReceive(items[i]);
		if (items[i] == AP_ITEM_BASE + AP_BOX_COLOURS_ITEM_INDEX) { s_ap.boxColors = true; }
		if (items[i] == AP_ITEM_BASE + AP_WARP_PAD_PREVIEW_ITEM_INDEX) { s_ap.padPreview = true; }
		if (items[i] == AP_ITEM_BASE + AP_PICKUP_COLOURS_ITEM_INDEX) { s_ap.pickupColors = true; }
		if (items[i] >= AP_ITEM_BASE && items[i] < AP_ITEM_BASE + AP_ITEM_INDEX_COUNT)
		{
			int index = (int)(items[i] - AP_ITEM_BASE);
			if (s_ap.counts[index] < INT_MAX)
			{
				s_ap.counts[index]++;
			}
		}
		if (s_ap.feedLive) { HostOpensUpdate(true); }
	}
	ArchipelagoShop_ReceiptsEnd();
	HostDeathFrame();
	APReserve_Frame(&s_ap.reserve, GAME_TRACKER, true);
	// The door barrier waits for server storage and an empty received queue.
	// Suppress the whole inventory replay, even across many drains.
	const bool baseline = !s_ap.feedLive;
	if (baseline && ap_net_doors_ready()) { s_ap.feedLive = true; }
	HostVerifyFrame();
	if (s_ap.feedLive && (baseline || n || s_ap.letterHeld)) { HostLetterNotices(baseline); }
	if (s_ap.feedLive) { HostOpensFrame(baseline, n > 0); }
	HostPodiumFrame(baseline);
	HostGoal();
}

static int HostRelicProgress(const char **name);
#include "ArchipelagoHub.c"
#include "ArchipelagoOxide.c"
#include "ArchipelagoHit.c"
#include "ArchipelagoBossKit.c"
#include "ArchipelagoLetters.c"
#include "ArchipelagoFill.c"
#include "ArchipelagoHelpers.c"
#include "ArchipelagoArena.c"
#include "ArchipelagoSeats.c"
#include "ArchipelagoBoxRoutes.c"
#include "ArchipelagoPad.c"
#include "ArchipelagoTraps.c"
#include "ArchipelagoDeathLink.c"
#include "ArchipelagoSanity.c"
#include "ArchipelagoOpens.c"
#include "ArchipelagoTracker.c"
#include "ArchipelagoReports.c"

void ArchipelagoSession_Close(void)
{
	if (s_ap.attached)
	{
#if defined(CTR_AP_LAP_UPLOAD)
		APLaps_LeaveTrack();
#endif
		if (s_ap.chaosVisuals) { sdata->chaosSettings.armed = false; }
		HostTrapClose();
		AdventureSession_SetPadHost(NULL);
		APHub_Reset();
		ArchipelagoKart_Return(); // a lent racer must not outlive the slot
		ArchipelagoKart_Reset();
		HostHelpersReplay();
		HostKitReset();
		ArchipelagoShop_Reset();
		ap_net_shutdown();
		ap_net_leave_save();
		HostDeathClose();
		ArchipelagoVenue_Reset();
		HostVerifyReset();
		HostFeedReset();
		memset(&s_ap, 0, sizeof(s_ap));
	}
}
