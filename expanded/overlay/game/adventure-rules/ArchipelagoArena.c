// Included by ArchipelagoSession.c. Crystal Challenges on a warp pad: the four
// retail arenas with their own crystals, and the three arcade arenas with the
// twenty authored crystals of native AP. Expanded runs the challenge itself.
#include <ap_arena_content.h>
#include <ap_crystal_checks.h>

void RB_Crystal_ThTick(struct Thread *t);

enum { ARENA_CRYSTALS = AP_CRYSTALS_PER_ARENA };

static struct
{
	struct InstDef crystals[ARENA_CRYSTALS]; // authored set of an arcade arena
	bool authored, failed;
	bool finished, awarded;
	int prize;
} s_arena;

// The pickup box of a retail crystal, bob included.
static const struct BoundingBox s_crystalBox = {.min = {-46, -86, -46}, .max = {46, 178, 46}};

static void HostArenaReset(void)
{
	s_arena.finished = s_arena.awarded = false;
	s_arena.prize = ADV_REWARD_KIND_NONE;
}

static const ctr_content_pad *HostArena(void)
{
	const ap_xroute *route = &s_ap.attempt;
	if (!s_ap.attached || !route->attempt || route->kind != AP_XROUTE_ARENA || !ap_content_plan_active() ||
	    route->plan_epoch != ap_content_plan_epoch()) { return NULL; }
	const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
	return pad && pad->crystal ? pad : NULL;
}

int ArchipelagoSession_ArenaTicks(void)
{
	const ctr_content_pad *pad = HostArena();
	return pad ? pad->time_limit_ticks : 0;
}

static const ctr_content_pad *HostArenaRunning(void)
{
	const struct GameTracker *g = GAME_TRACKER;
	const u32 mode = ADVENTURE_MODE | CRYSTAL_CHALLENGE;
	const u32 excluded = ARCADE_MODE | ADVENTURE_CUP | ADVENTURE_BOSS | ADVENTURE_ARENA | RELIC_RACE |
	                     TIME_TRIAL | BATTLE_MODE | MAIN_MENU | LOADING;
	if (!g || g->numPlyrCurrGame != 1 || !g->drivers[0] || (g->gameMode1 & mode) != mode ||
	    (g->gameMode1 & excluded) || (g->gameMode2 & TOKEN_RACE) || g->levelID != s_ap.attempt.host_level) { return NULL; }
	return HostArena();
}

// A crystal's number is its place in the level's own list, or in the authored set.
static int HostCrystalOrdinal(const struct Instance *inst)
{
	const struct GameTracker *g = GAME_TRACKER;
	if (!inst || !inst->instDef) { return -1; }
	for (int i = 0; s_arena.authored && i < ARENA_CRYSTALS; ++i)
	{
		if (inst->instDef == &s_arena.crystals[i]) { return i; }
	}
	const int base = AP_CrystalInstanceBase(AP_CrystalArenaIndex(g->levelID), g->numPlyrCurrGame);
	if (s_arena.authored || base < 0 || !g->level1) { return -1; }
	for (int i = 0; i < ARENA_CRYSTALS && base + i < (int)g->level1->numInstances; ++i)
	{
		if (inst->instDef == &g->level1->ptrInstDefs[base + i]) { return i; }
	}
	return -1;
}

void ArchipelagoSession_CrystalPickup(const struct Instance *inst, const struct Driver *driver)
{
	ap_xroute_award award;
	if (driver != GAME_TRACKER->drivers[0] || !HostArenaRunning()) { return; }
	if (ap_xroute_crystal(&s_ap.session, &s_io, &s_ap.attempt, HostCrystalOrdinal(inst), &award) == AP_XROUTE_OK) { HostSend(&award); }
}

static void HostCrystalTick(struct Thread *t)
{
	if (t->flags & THREAD_FLAG_DEAD) { return; }
	RB_Crystal_ThTick(t);
	struct Driver *d = HostDriving();
	const SVec3 at = t->inst->instDef->pos;
	if (!d || !HostDroveThrough(d, (int[]){at.x, at.y, at.z}, &s_crystalBox)) { return; }
	struct ScratchpadStruct touch = {0};
	touch.Input1.modelID = DYNAMIC_PLAYER;
	RB_Crystal_LInC(t->inst, d->instSelf->thread, &touch);
}

void ArchipelagoSession_SpawnCrystals(void)
{
	struct GameTracker *g = GAME_TRACKER;
	s_arena.authored = s_arena.failed = false;
	if (!HostArenaRunning()) { return; }
	const int arena = AP_ArcadeArenaIndex(g->levelID);
	if (arena < 0)
	{
		s_arena.failed = g->numCrystalsInLEV != ARENA_CRYSTALS;
		if (s_arena.failed) { HostChallengeRefused("AP CRYSTALS UNAVAILABLE", AP_XROUTE_E_PLACEMENTS); }
		return;
	}
	// Never let a missing crystal turn into an automatic win.
	g->numCrystalsInLEV = ARENA_CRYSTALS;
	s_arena.authored = true;
	memset(s_arena.crystals, 0, sizeof(s_arena.crystals));
	for (int i = 0; i < ARENA_CRYSTALS; ++i)
	{
		struct InstDef *def = &s_arena.crystals[i];
		const short *at = ap_arcade_anchors[arena][i];
		struct Model *model = g->modelPtr[STATIC_CRYSTAL];
		struct Instance *inst = model ? INSTANCE_Birth3D(model, "ap-crystal", NULL) : NULL;
		if (inst)
		{
			def->model = model;
			def->pos = (SVec3){at[0], at[1], at[2]};
			def->scale = (SVec3){0x1000, 0x1000, 0x1000};
			def->ptrInstance = inst;
			inst->instDef = def;
			inst->scale = def->scale;
			for (int axis = 0; axis < 3; ++axis) { inst->matrix.t[axis] = at[axis]; }
			RB_Crystal_LInB(inst);
		}
		if (!inst || !inst->thread)
		{
			s_arena.failed = true;
			HostChallengeRefused("AP CRYSTALS UNAVAILABLE", AP_XROUTE_E_PLACEMENTS);
			return;
		}
		inst->thread->funcThTick = HostCrystalTick;
	}
}

// Reports as soon as the last crystal is in, so closing the game on the results
// screen cannot lose the win. Too few crystals keep the route for a retry.
void ArchipelagoSession_ArenaFinish(int collected)
{
	const ctr_content_pad *pad = HostArenaRunning();
	ap_xroute_award award;
	if (!pad || s_arena.finished || s_arena.failed || GAME_TRACKER->numCrystalsInLEV != pad->target || collected < pad->target) { return; }
	const int status = ap_xroute_finish_arena(&s_ap.session, &s_io, &s_ap.attempt, collected, &award);
	char line[164];
	snprintf(line, sizeof(line), "[AP TRACE] arena finish level=%d collected=%d target=%d location=%lld status=%d awards=%d\n",
	         GAME_TRACKER->levelID, collected, pad->target, (long long)pad->trophy_location, status,
	         status == AP_XROUTE_OK ? award.count : 0);
	AP_LogLine(line);
	if (status != AP_XROUTE_OK)
	{
		HostChallengeRefused("AP RESULT REFUSED", status);
		return;
	}
	s_arena.finished = true;
	s_arena.awarded = award.count > 0;
	s_arena.prize = HostPrize(&award, award.crystal);
	HostSend(&award);
}

int ArchipelagoSession_ArenaAwarded(void)
{
	return HostArena() && s_arena.awarded;
}

int ArchipelagoSession_ArenaPrize(void)
{
	return HostArena() ? s_arena.prize : ADV_REWARD_KIND_NONE;
}

// A lost challenge still owns its route. A won one needs a fresh entry.
static int HostArenaRestart(void)
{
	const ap_xroute last = s_ap.attempt;
	ap_xroute next;
	int status = AP_XROUTE_E_STALE;
	if (last.session_id == s_ap.session.session_id && last.room_identity == ap_content_plan_room_identity() && HostArena())
	{
		status = s_arena.finished && !s_ap.session.active ? ap_xroute_enter(&s_ap.session, &s_io, last.physical, -1, &next)
		                                                  : ap_xroute_restart(&s_ap.session, &next);
	}
	if (status != AP_XROUTE_OK) { return HostChallengeRefused("AP RETRY BLOCKED", status); }
	s_ap.attempt = next;
	HostArenaReset();
	s_ap.challengeError = NULL;
	s_ap.challengeErrorFrames = 0;
	return 1;
}
