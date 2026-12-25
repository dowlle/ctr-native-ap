// Part of ArchipelagoSession.c. The host's side of the native boss weapon rules.
#include "ArchipelagoBossKit.h"
#define AP_AppendLog AP_LogLine
#include <ap_boss_schedule.h>
#include <ap_boss_kit_target_logic.h>

static void HostFinalShown(void);
static bool HostFinalLine(char *line, size_t size);
static const char *HostFinalTitle(void);

// Decided once per level start and read by every hook until the next one.
static struct
{
	bool lossEasing, minesExpire;
	int attacker; // the racer of a gauntlet leg
	struct Driver *shooter; // while a shot is born
} s_kit;

static AP_BossAdapterState s_apBossAdapter;
static struct Driver *s_apBossAdapterDriver;

// The weapons of one attacker. Every race has the first. Of two rivals each has
// his own, and HostLane puts the running one's state where the boss code keeps it.
static struct HostLane
{
	enum { AP_KIT_NONE, AP_KIT_INHERITED, AP_KIT_GARAGE, AP_KIT_OXIDE, AP_KIT_GAUNTLET } kind;
	struct MetaDataBOSS schedule[AP_BOSS_FINAL_SEGMENTS + 1];
	struct MetaDataBOSS *section;
	s16 juice, pathTimer, pathPhase;
	AP_BossAdapterState adapter;
	struct Driver *armed;
} s_lanes[2], *s_lane = s_lanes;

static void HostLane(int next)
{
	if (s_lane == &s_lanes[next]) { return; }
	s_lane->section = sdata->bossWeaponMeta;
	s_lane->juice = sdata->bossJuiceCounter;
	s_lane->pathTimer = sdata->bossPathRequestTimer;
	s_lane->pathPhase = sdata->bossPathRequestPhase;
	s_lane->adapter = s_apBossAdapter;
	s_lane->armed = s_apBossAdapterDriver;
	s_lane = &s_lanes[next];
	sdata->bossWeaponMeta = s_lane->section;
	sdata->bossJuiceCounter = s_lane->juice;
	sdata->bossPathRequestTimer = s_lane->pathTimer;
	sdata->bossPathRequestPhase = s_lane->pathPhase;
	s_apBossAdapter = s_lane->adapter;
	s_apBossAdapterDriver = s_lane->armed;
}
static void (*s_turnAttack)(struct Driver *rival);

// The loader's plan survives retries. Expanded counts successful bot births
// separately, including when a model or a thread is unavailable.
int APBossKit_Rivals(void)
{
	const struct GameTracker *g = GAME_TRACKER;
	if (!IS_BOSS_RACE(g->gameMode1)) { return 0; }
	return g->numBotsNextGame < s_ap.hit.rivals ? g->numBotsNextGame : s_ap.hit.rivals;
}

// Losing seats must not turn a shared schedule into the two-boss variant.
static bool HostPair(void) { return s_ap.hit.rivals == 2 && APBossKit_Rivals() == 2; }
int AP_ChaosFinalNow(void) { return s_ap.hit.rivals == AP_ROSTER_CHAOS_RIVALS && APBossKit_Rivals() > 0; }
int AP_ChaosFinalLineup(int out[AP_ROSTER_CHAOS_RIVALS])
{
	if (!AP_ChaosFinalNow()) { return 0; }
	const int live = APBossKit_Rivals();
	// The attack rules compare this with the characters on the grid. A custom
	// racer has the character of his model there.
	for (int i = 0; i < AP_ROSTER_CHAOS_RIVALS; i++)
	{
		if (i >= live) { out[i] = -1; continue; }
		out[i] = ctr_cfg.oxide_final_venue.chaos_lineup[i];
		if (out[i] >= AP_CUSTOM_RACER_FIRST && s_ap.hit.grid[i] == out[i]) { out[i] = data.characterIDs[i + 1]; }
	}
	return 1;
}
static struct MetaDataBOSS *PickupBots_GetInitialBossMeta(void) { return s_lane->schedule; }
int AP_BossFinalComposedNow(void) { return s_lane->kind == AP_KIT_OXIDE; }
int AP_BossMineExpiryNow(void) { return s_kit.minesExpire; }

enum { PICKUPBOTS_ITEM_NONE = HELD_ITEM_NONE, MINE_DESTROYED_EXPIRED = 2 };
#include <ap_boss_chaos.c>
#include <ap_boss_attack.c>
#include <ap_boss_mines.c>

// A garage's retail weapons on another track, each at the same place in the lap.
static void HostKitInherited(int garage, int points)
{
	s_lane->kind = AP_KIT_INHERITED;
	if (!AP_BossVenueScheduleFits(garage, points))
	{
		AP_LogLine("[AP BOSS] retail attack does not fit the loaded track: no attacks\n");
		AP_BossInertSchedule(s_lane->schedule, len(s_lane->schedule));
		return;
	}
	const struct MetaDataBOSS *own = data.bossWeaponMetaPtr[garage + 1];
	const int homeLast = AP_BOSS_VENUE_RESTART_POINTS[AP_BOSS_VENUE_GARAGE[garage].homeLevel] - 1;
	for (int i = 0; i + 1 < (int)len(s_lane->schedule) && own[i].throwFlag; ++i)
	{
		s_lane->schedule[i] = own[i];
		s_lane->schedule[i].trackCheckpoint = (u8)AP_BossVenueCheckpoint(own[i].trackCheckpoint, homeLast, points - 1);
	}
}

static void HostKitGarage(const ap_xroute *route, int points)
{
	const AP_BossEncounters *plan = &ctr_boss_encounters;
	const int garage = route->garage;
	s_kit.minesExpire = route->host_level != AP_BOSS_VENUE_GARAGE[garage].homeLevel || plan->composed[garage];
	if (!plan->composed[garage])
	{
		if (route->host_level != AP_BOSS_VENUE_GARAGE[garage].homeLevel) { HostKitInherited(garage, points); }
		return;
	}
	s_lane->kind = AP_KIT_GARAGE;
	s_kit.lossEasing = plan->lossEasing;
	// A cup's kit keeps the home track's places and is mapped onto each leg.
	const int written = route->kind == AP_XROUTE_CUP_LEG ? AP_BOSS_VENUE_RESTART_POINTS[AP_BOSS_VENUE_GARAGE[garage].homeLevel] :
	                    plan->custom[garage] ? plan->points[garage] : AP_BOSS_VENUE_RESTART_POINTS[route->host_level];
	if (!AP_BossFitKit(s_lane->schedule, plan->schedule[garage], written, points, "composed kit"))
	{
		AP_LogLine("[AP BOSS] composed kit does not fit the loaded track: no attacks\n");
		AP_BossInertSchedule(s_lane->schedule, len(s_lane->schedule));
	}
}

static void HostKitOxide(const ap_xroute *route, int points)
{
	const AP_BossEncounters *plan = &ctr_boss_encounters;
	const bool final = route->route_code == AP_BOSS_VENUE_LOCATION_BASE + 5;
	const AP_BossKitSegment *kit = final && plan->finalKitOn[0] ? plan->finalKit[0] :
	                               plan->state == AP_BOSS_ENC_VALID && plan->finalPresent && plan->finalComposed ? plan->finalSchedule : NULL;
	const bool composed = kit != NULL, remap = route->host_level != OXIDE_STATION || points <= 0x7f;
	s_kit.minesExpire = route->host_level != OXIDE_STATION || composed;
	if (final && HostPair() && plan->finalKitOn[1])
	{
		s_lanes[1].kind = AP_KIT_OXIDE;
		AP_BossFitFinal(s_lanes[1].schedule, plan->finalKit[1], points, remap);
		s_lanes[1].section = s_lanes[1].schedule;
	}
	if (!composed) { return; }
	s_lane->kind = AP_KIT_OXIDE;
	// Any other track, or a layout Oxide Station's scale does not fit, keeps each attack's place in the lap.
	AP_BossFitFinal(s_lane->schedule, kit, points, remap);
}

static bool HostGauntletCup(const ap_xroute *route)
{
	if (!route || route->kind != AP_XROUTE_CUP_LEG || ctr_boss_encounters.state != AP_BOSS_ENC_VALID || !ctr_boss_encounters.gauntletOn) { return false; }
	const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
	return pad && pad->gem_cup == 104;
}

// The racer that attacks on this Purple Gem Cup leg, or -1.
static int HostGauntletRacer(const ap_xroute *route)
{
	const AP_BossEncounters *plan = &ctr_boss_encounters;
	if (!HostGauntletCup(route) || (unsigned)route->leg >= AP_BOSS_GAUNTLET_LEGS || !plan->gauntletComposed[route->leg] ||
	    plan->gauntletTrack[route->leg] != route->host_level || !AP_BossVenueTrackKnown(route->host_level)) { return -1; }
	return plan->gauntletAttacker[route->leg];
}

static void HostKitGauntlet(const ap_xroute *route, int points)
{
	const int racer = HostGauntletRacer(route);
	if (racer < 0 || !AP_BossFitKit(s_lane->schedule, ctr_boss_encounters.gauntletSchedule[route->leg],
	                                AP_BOSS_VENUE_RESTART_POINTS[route->host_level], points, "gauntlet leg")) { return; }
	s_lane->kind = AP_KIT_GAUNTLET;
	s_kit.attacker = racer;
	sdata->bossWeaponCooldown = s_lane->schedule[0].weaponCooldown + 0x3c;
	sdata->bossJuiceCounter = 0;
}

static void HostKitReset(void)
{
	memset(&s_kit, 0, sizeof(s_kit));
	memset(s_lanes, 0, sizeof(s_lanes));
	s_lane = s_lanes;
	for (int i = 0; i < (int)len(s_lanes); i++) { AP_BossAdapterReset(&s_lanes[i].adapter); }
	s_kit.lossEasing = true;
	s_kit.attacker = -1;
	AP_BossAdapterReset(&s_apBossAdapter);
	s_apBossAdapterDriver = NULL;
	s_apChaosCursor = s_apChaosFired = 0;
}

struct MetaDataBOSS *APBossKit_Start(void)
{
	const struct GameTracker *g = GAME_TRACKER;
	HostKitReset();
	if (!s_ap.attached || !g->level1 || !ap_content_plan_active()) { return NULL; }
	const int points = g->level1->cnt_restart_points;
	const ap_xroute *boss = HostBossRoute(g);
	if (boss && boss->route_code == AP_BOSS_VENUE_LOCATION_BASE + 5) { HostFinalShown(); }
	const bool own = boss && boss->garage == AP_XROUTE_OXIDE && (ctr_boss_encounters.finalKitOn[0] || ctr_boss_encounters.finalKitOn[1]);
	if (ctr_boss_encounters.state != AP_BOSS_ENC_VALID && !own) { return NULL; }
	if (!boss) { HostKitGauntlet(HostHitRoute(g), points); }
	else if (boss->garage == AP_XROUTE_OXIDE) { HostKitOxide(boss, points); }
	else { HostKitGarage(boss, points); }
	return APBossKit_Schedule();
}

struct MetaDataBOSS *APBossKit_Schedule(void)
{
	return s_lane->kind != AP_KIT_NONE ? s_lane->schedule : NULL;
}

int APBossKit_Losses(int losses)
{
	return s_kit.lossEasing || s_lane->kind == AP_KIT_NONE ? losses : 0;
}

static void PickupBots_UpdateBoss(struct Driver *boss) { s_turnAttack(boss); }

// How far ahead of the player a rival drives, in the units of the lap.
static int HostAhead(const struct Driver *rival, const struct Driver *player)
{
	const int lap = GAME_TRACKER->level1->ptr_restart_points[0].distToFinish << 3;
	return (rival->lapIndex - player->lapIndex) * lap + (int)player->distanceToFinish_curr - (int)rival->distanceToFinish_curr;
}

bool APBossKit_Allies(const struct Driver *a, const struct Driver *b)
{
	const struct GameTracker *g = GAME_TRACKER;
	return HostPair() && a && b && ((a == g->drivers[1] && b == g->drivers[2]) || (a == g->drivers[2] && b == g->drivers[1]));
}

bool APBossKit_AimsAhead(const struct Driver *boss, const struct Driver *player)
{
	return HostPair() && HostAhead(boss, player) < 0;
}

// Two rivals against the player. The one better placed for his own next weapon
// has the shot; the cooldown between shots is shared.
static void HostPairTurns(void)
{
	struct GameTracker *g = GAME_TRACKER;
	int ready[2], ahead[2], weapon[2];
	for (int i = 0; i < 2; i++)
	{
		const struct Driver *d = g->drivers[1 + i];
		const struct MetaDataBOSS *section = &s_lanes[i] == s_lane ? sdata->bossWeaponMeta : s_lanes[i].section;
		ready[i] = d && section && (d->actionsFlagSet & ACTION_BOT) && !(d->botData.botFlags & BOT_FLAG_DAMAGE_ACTIVE) &&
		           !(d->actionsFlagSet & ACTION_RACE_FINISHED) && !d->instTntRecv && !d->clockReceive && d->botData.aiPhysics.speedLinear >= 0x1f41;
		ahead[i] = d ? HostAhead(d, g->drivers[0]) : 0;
		weapon[i] = section ? section->weaponType : BOSS_WEAPON_NONE;
	}
	const int shooter = AP_FinalPairShooter(ready, ahead, weapon);
	const int cooldown = sdata->bossWeaponCooldown;
	for (int i = 0; i < 2; i++)
	{
		struct Driver *d = g->drivers[1 + i];
		const struct Driver *ally = g->drivers[2 - i];
		if (!d || !s_lanes[i].section) { continue; }
		HostLane(i);
		// The other one only follows his schedule and his way.
		const int shared = sdata->bossWeaponCooldown;
		if (i != shooter) { sdata->bossWeaponCooldown = 2; }
		const u32 asked = d->botData.botFlags & BOT_FLAG_BOSS_PATH_REQUESTED;
		s_turnAttack(d);
		if (i != shooter) { sdata->bossWeaponCooldown = shared; }
		// Where the road forks they take different ways.
		if (!asked && ally && (d->botData.botFlags & BOT_FLAG_BOSS_PATH_REQUESTED) &&
		    (d->botData.desiredPath_BossOnly == ally->botData.botPath ||
		     ((ally->botData.botFlags & BOT_FLAG_BOSS_PATH_REQUESTED) && d->botData.desiredPath_BossOnly == ally->botData.desiredPath_BossOnly)))
		{
			d->botData.botFlags &= ~BOT_FLAG_BOSS_PATH_REQUESTED;
		}
	}
	HostLane(0);
	if (shooter < 0 && cooldown > 0) { sdata->bossWeaponCooldown = cooldown - 1; }
}

bool APBossKit_Turns(void (*attack)(struct Driver *rival))
{
	s_turnAttack = attack;
	if (HostPair())
	{
		s_lanes[0].section = sdata->bossWeaponMeta;
		HostPairTurns();
		return true;
	}
	if (!AP_ChaosFinalNow()) { return false; }
	PickupBots_UpdateChaos();
	return true;
}

struct Driver *APBossKit_Pace(struct Driver *boss) { return AP_ChaosFinalNow() ? PickupBots_ChaosPace() : boss; }

struct Driver *APBossKit_Attacker(void)
{
	const struct GameTracker *g = GAME_TRACKER;
	if (s_lane->kind != AP_KIT_GAUNTLET || (g->gameMode1 & END_OF_RACE)) { return NULL; }
	for (int i = 1; i <= g->numBotsNextGame && i < (int)len(g->drivers); i++)
	{
		struct Driver *d = g->drivers[i];
		if (d && (d->actionsFlagSet & ACTION_BOT) &&
		    (s_kit.attacker < AP_CUSTOM_RACER_FIRST ? data.characterIDs[d->driverID] : s_ap.hit.grid[i - 1]) == s_kit.attacker) { return d; }
	}
	// Only the player's seat can force a stand-in. A failed spawn cannot.
	if (!g->numBotsNextGame || data.characterIDs[0] != ArchipelagoKart_EngineRacer(s_kit.attacker)) { return NULL; }
	return g->drivers[1] && (g->drivers[1]->actionsFlagSet & ACTION_BOT) ? g->drivers[1] : NULL;
}

bool APBossKit_Fire(struct Driver *boss, struct Driver *player, struct MetaDataBOSS *section)
{
	if (s_lane->kind == AP_KIT_NONE || !AP_BossAdapterIsAdvanced(section->weaponType)) { return false; }
	PickupBots_FireAdvanced(boss, player, section);
	return true;
}

void APBossKit_Shot(struct Driver *boss, const struct MetaDataBOSS *section)
{
	s_kit.shooter = NULL;
	RB_MinePool_BossShot(boss);
	if (boss) { s_apChaosFired = 1; }
	if (!boss || (s_lane->kind != AP_KIT_GARAGE && s_lane->kind != AP_KIT_OXIDE)) { return; }
	const struct MetaDataBOSS *retail = data.bossWeaponMetaPtr[AdventureSession_Boss(GAME_TRACKER->bossID)->weapons];
	unsigned char types[16];
	int rows = 0;
	while (rows < (int)len(types) && retail[rows].throwFlag) { types[rows] = retail[rows].weaponType; rows++; }
	if (AP_BossKitTarget_Qualifies(1, section->weaponType, types, rows)) { s_kit.shooter = boss; }
}

struct Driver *APBossKit_Target(const struct Driver *shooter)
{
	struct Driver *player = GAME_TRACKER->drivers[0];
	return shooter == s_kit.shooter && AP_BossKitTarget_UsePlayer(0, 1, player != NULL, player == shooter,
	                                  player && player->invisibleTimer, player && player->kartState == KS_MASK_GRABBED) ? player : NULL;
}

void APBossKit_Tick(void)
{
	PickupBots_AdapterTick();
	if (!HostPair()) { return; }
	HostLane(1);
	PickupBots_AdapterTick();
	HostLane(0);
}

bool APBossKit_Protects(struct Driver *victim, const struct Driver *attacker)
{
	if (!HostPair()) { return PickupBots_AdapterProtect(victim); }
	if (APBossKit_Allies(victim, attacker)) { return true; }
	HostLane(victim == GAME_TRACKER->drivers[2]);
	const bool safe = PickupBots_AdapterProtect(victim);
	HostLane(0);
	return safe;
}

void APBossMines_Reset(void) { RB_MinePool_ResetBossProgress(); }
void APBossMines_Dropped(struct MineWeapon *mine, struct Instance *inst) { RB_MinePool_BossMine(mine, inst); }

void APBossMines_Removed(struct MineWeapon *mine)
{
	struct BossMine *record = &s_bossMineState.mines[mine->weaponSlot231 - D231.minePoolItem];
	if (!record->owner) { return; }
	memset(record, 0, sizeof(*record));
	// A mine inside a crate held it back. Let the crate return.
	struct Instance *crate = mine->crateInst;
	if (crate && crate->model && (crate->model->id == PU_FRUIT_CRATE || crate->model->id == PU_RANDOM_CRATE) &&
	    crate->thread && crate->thread->object) { ((struct Crate *)crate->thread->object)->boolPauseCooldown = 0; }
	mine->crateInst = NULL;
}

void APBossMines_Progress(struct Driver *driver, int remaining, int length, int checkpoint, const SVec3 *backward)
{
	RB_MinePool_BossProgress(driver, remaining, length, checkpoint, backward);
}

bool APHub_GarageSecret(void)
{
	const int garage = HostGarageIndex(GAME_TRACKER->levelID);
	return s_ap.ready && garage != AP_XROUTE_OXIDE && HostHiddenNode(AP_CONTENT_GARAGE_CUP_PAD + garage);
}

const char *APHub_GarageTitle(void)
{
	const int garage = HostGarageIndex(GAME_TRACKER->levelID);
	if (garage == AP_XROUTE_OXIDE) { return HostFinalTitle(); }
	if (APHub_GarageSecret()) { return HOST_HIDDEN_TITLE; }
	return s_ap.ready && ap_content_plan_active() && (unsigned)garage < AP_BOSS_VENUE_GARAGES && ap_content_plan_bosses()->cup[garage]
	           ? HostBossCupTitle(garage, "Boss Cup") : NULL;
}

const char *APHub_GarageLine(bool open)
{
	const int garage = HostGarageIndex(GAME_TRACKER->levelID);
	if (garage == AP_XROUTE_OXIDE)
	{
		const char *locked = open ? NULL : APHub_OxideLocked();
		if (!s_ap.ready || !ap_content_plan_active()) { return locked; }
		static char line[320];
		char field[160];
		if (!HostFinalLine(field, sizeof(field))) { return locked; }
		snprintf(line, sizeof(line), "%s%s%s", field, locked ? "   " : "", locked ? locked : "");
		return line;
	}
	if (!s_ap.ready || (unsigned)garage >= AP_BOSS_VENUE_GARAGES || HostHiddenNode(AP_CONTENT_GARAGE_CUP_PAD + garage)) { return NULL; }
	const bool cup = APHub_GarageTitle() != NULL;
	const bool kit = ctr_boss_encounters.state == AP_BOSS_ENC_VALID && ctr_boss_encounters.composed[garage];
	// One line for two facts, so a cup with a kit takes turns every three seconds.
	if (cup && (!kit || GAME_TRACKER->timer / (3 * 30) % 2 == 0)) { return "BOSS CUP: FOUR RACES, WON ON POINTS"; }
	if (!kit) { return NULL; }
	static char line[96];
	AP_BossKitText(ctr_boss_encounters.schedule[garage], line, sizeof(line));
	for (char *c = line; *c; c++) { if (*c >= 'a' && *c <= 'z') { *c -= 'a' - 'A'; } }
	return line;
}
