// All seven arenas of one room: entry from the pad, every crystal check, a lost
// attempt, a retry, the completion check and a replay that pays nothing.
// The pickup itself without the camera projection of its HUD effect.
#define RB_PICKUP_H
union RBPickupScreen { u32 packed; s16 coords[2]; };
static void RB_Pickup_Project(struct Driver *driver, SVec4 *pos, union RBPickupScreen *screen) { screen->packed = 0; }
#include <game/231/RB_Crystal.c>
#include <ap_arena_content.h>
#include <ap_crystal_checks.h>

static struct Instance *s_crystals[20];
static struct InstDef s_arenaDefs[80];
static struct Level s_arenaLevel;

void RB_Default_LInB(struct Instance *inst) {}
void PlaySound3D(u32 id, struct Instance *inst) {}
bool Chaos_OnPickup(struct Driver *driver) { return false; }

// The hub fixture owns the pools. Its own cleanup only knows warp pads.
static int s_padThreads, s_crystalCount;
static void arena_clear(void)
{
	for (int i = 0; i < s_crystalCount; ++i) { INSTANCE_Death(s_crystals[i]); }
	if (s_crystalCount) { s_threadCount = s_padThreads; }
	s_crystalCount = 0;
}

static int arena_enter(const ctr_content_pad *pad, bool walk)
{
	struct APHubRow row;
	const int hub = pad->hub - GEM_STONE_VALLEY;
	pad_world_reset(pad->hub, 0);
	sdata->queueReady = 1;
	struct Thread *portal = pad_birth(pad->physical, 0, 1);
	for (int i = 0; i < 2500 && (!APHub_Row(hub, pad->physical, 0, &row) || !row.launch); ++i) { poll(); }
	AH_WarpPad_FollowView(portal);
	REQUIRE(portal);
	REQUIRE(row.supported && row.launch && row.activities == 1 && !strcmp(row.activity, "CRYSTAL CHALLENGE"));
	REQUIRE(row.destination == pad->retail_id && !strcmp(APHub_PadTitle(pad->physical), AP_ArenaName(pad->retail_id)));
	if (walk) { pad_set_far(portal, 0); }
	else { pick_event(hub, pad->physical); APHub_Tick(); }
	const int level = pad_tick(portal, 61);
	REQUIRE(level == pad->retail_id && s_gt.originalEventTime == pad->time_limit_ticks);
	REQUIRE((GAME_ADD_CONFIG_0 & CRYSTAL_CHALLENGE) && (GAME_REMOVE_CONFIG_0 & ADVENTURE_ARENA));
	return level;
}

// What a level load does: count or place the crystals.
static void arena_start(int hub, int level)
{
	static struct Model crystal = {.id = STATIC_CRYSTAL};
	const int arena = AP_CrystalArenaIndex(level);
	arena_clear();
	pad_world_reset(hub, 0);
	s_padThreads = s_threadCount;
	StartRace(CRYSTAL_CHALLENGE, 1);
	game.levelID = level;
	game.level1 = &s_arenaLevel;
	game.modelPtr[STATIC_CRYSTAL] = &crystal;
	sdata->Loading.stage = LOAD_IDLE;
	REQUIRE(!ArchipelagoSession_RaceLaps(level, 0, 1));
	s_arenaLevel = (struct Level){.numInstances = len(s_arenaDefs), .ptrInstDefs = s_arenaDefs};
	game.numCrystalsInLEV = arena < 0 ? 0 : 20;
	for (int i = 0; arena >= 0 && i < 20; ++i)
	{
		struct Instance *inst = INSTANCE_Birth3D(&crystal, "crystal", NULL);
		inst->instDef = &s_arenaDefs[AP_CrystalInstanceBase(arena, 1) + i];
		inst->scale = (SVec3){0x1000, 0x1000, 0x1000};
		RB_Crystal_LInB(inst);
	}
	ArchipelagoSession_SpawnCrystals();
	for (int i = 0; i < POOL; ++i)
	{
		if (s_used[i] && s_inst[i].model == &crystal) { REQUIRE(s_crystalCount < 20 && s_inst[i].thread); s_crystals[s_crystalCount++] = &s_inst[i]; }
	}
	REQUIRE(s_crystalCount == 20 && game.numCrystalsInLEV == 20 && !ArchipelagoSession_ChallengeError());
}

static void arena_take(int level, int i)
{
	struct Driver *d = &drivers[0];
	if (AP_CrystalArenaIndex(level) >= 0)
	{
		// The level's own hit box reports the touch.
		struct ScratchpadStruct touch = {0};
		touch.Input1.modelID = DYNAMIC_PLAYER;
		RB_Crystal_LInC(s_crystals[i], d->instSelf->thread, &touch);
	}
	else
	{
		const short *at = ap_arcade_anchors[AP_ArcadeArenaIndex(level)][i];
		d->posPrev = (Vec3){(at[0] + 300) * 256, at[1] * 256, at[2] * 256};
		d->posCurr = (Vec3){(at[0] - 300) * 256, at[1] * 256, at[2] * 256};
		for (int k = 0; k < 20; ++k)
		{
			struct Thread *t = s_crystals[k]->thread;
			if (t) { ((void (*)(struct Thread *))t->funcThTick)(t); }
		}
	}
	REQUIRE(d->PickupWumpaHUD.numCollected == 1 && !s_crystals[i]->scale.x);
	d->PickupWumpaHUD.numCollected = 0;
	d->numCrystals++;
}

static void run_arena(void)
{
	wait_live();
	puts("ready"); // the room now grants what the pads ask for
	int arenas = 0;
	for (int id = 0; id <= 104; ++id)
	{
		const ctr_content_pad *pad = ap_content_plan_pad(id);
		if (!pad || !pad->crystal) { continue; }
		const int level = arena_enter(pad, arenas & 1);
		const int done = AP_ArenaCompletionCode(level);
		struct APPadDisplay display;
		APHub_PadDisplay(id, false, &display);
		REQUIRE(display.count == 3 && display.challengePending && !display.trophyPending);

		arena_start(pad->hub, level);
		for (int i = 0; i < 3; ++i) { arena_take(level, i); }
		for (int i = 0; i < 3; ++i) { wait_for(AP_ArenaPickupCode(level, i)); }
		REQUIRE(!ap_net_location_checked(AP_ArenaPickupCode(level, 3)));
		MainGameEnd_Initialize(); // time ran out
		REQUIRE(!ArchipelagoSession_ArenaAwarded() && ArchipelagoSession_Restart());

		arena_start(pad->hub, level);
		for (int i = 19; i >= 0; --i) { arena_take(level, i); }
		REQUIRE(!ap_net_location_checked(done));
		MainGameEnd_Initialize();
		REQUIRE(ArchipelagoSession_ArenaAwarded());
		wait_for(done);
		for (int i = 0; i < 20; ++i) { REQUIRE(ap_net_location_checked(AP_ArenaPickupCode(level, i))); }

		const int sent = ap_net_send_attempts();
		REQUIRE(ArchipelagoSession_Restart());
		arena_start(pad->hub, level);
		for (int i = 0; i < 20; ++i) { arena_take(level, i); }
		MainGameEnd_Initialize();
		REQUIRE(!ArchipelagoSession_ArenaAwarded() && ap_net_send_attempts() == sent);
		arena_clear();
		return_to(pad->hub, id, level);
		REQUIRE(ap_content_plan_pad(id) == pad);
		APHub_PadDisplay(id, true, &display);
		REQUIRE(!display.count);
		printf("arena-%d\n", level);
		arenas++;
	}
	REQUIRE(arenas == 7);
}
