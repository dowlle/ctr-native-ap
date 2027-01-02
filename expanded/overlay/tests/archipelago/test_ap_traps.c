// The native client's trap rules on Expanded's session, kart and world. The
// schedule itself is covered by tools/test-trap-scheduler.c in the AP checkout.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>
#include <game/231/chaos/RB_ChaosCamera.c>
#include <game/231/chaos/RB_ChaosTiltPanic.c>
#include <game/231/chaos/RB_ChaosDrift.c>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
ctr_seed_config ctr_cfg;
int g_dbg_wireframeMode;

enum { FRAME_MS = 32, TIER = AP_CAP_BOOST_USF };
static struct GameTracker game;
static struct Driver player, rival;
static struct Instance playerInst;
static struct Thread playerThread;
static int boost = TIER, hits, hitType, wumpaTaken;
static int slides, earned, released;
static bool allowChaos;
static bool ownHitDuringTrap, trapHit;

void AP_LogLine(const char *msg) { (void)msg; }
void AP_DeathLinkSuppressSelfInflicted(int on) { trapHit = on != 0; }
int ArchipelagoKart_Boost(int direction) { (void)direction; return boost; }
int ArchipelagoKart_SlideTurbo(int direction) { (void)direction; return slides; }
int ap_content_plan_allow_chaos(void) { return allowChaos; }
bool Chaos_IsRunning(const struct GameTracker *g) { (void)g; return false; }
bool Chaos_RulesApply(const struct GameTracker *g) { (void)g; return false; }
bool Chaos_IsHubViewActive(const struct GameTracker *g) { (void)g; return false; }
bool Chaos_IsOnGrid(const struct GameTracker *g) { (void)g; return false; }
const struct ChaosPlayerRuntime *Chaos_HumanPoolForDriver(const struct Driver *d) { (void)d; return NULL; }
bool AH_SaveObj_IsCameraActive(const struct Driver *d) { (void)d; return false; }
int Chaos_PlayerPoolCount(void) { return 0; }
bool Chaos_HasEffectForDriver(ChaosEffectId effect, const struct Driver *d) { (void)effect; (void)d; return false; }
bool Chaos_IsActiveForDriver(ChaosEffectId effect, const struct Driver *d) { (void)effect; (void)d; return false; }
bool Chaos_ActivationTargetsDriver(ChaosEffectId effect, int id, const struct Driver *d)
{
	(void)effect; (void)id; (void)d; return false;
}
int OtherFX_Play_LowLevel(u32 sound, u8 once, u32 flags) { (void)sound; (void)once; (void)flags; return 0; }
int MATH_Sin(u32 angle) { return angle ? FP(1.0) : 0; }
void VehFire_Increment(struct Driver *driver, int amount, u32 type, int level)
{
	(void)driver; (void)type;
	earned = amount;
	released = level;
}
int ap_net_location_exists(long long code) { (void)code; return 0; }
void RB_Player_ModifyWumpa(struct Driver *driver, int delta) { wumpaTaken -= delta; driver->numWumpas = (s8)(driver->numWumpas + delta); }
int VehPickState_NewState(struct Driver *victim, int type, struct Driver *attacker, int reason)
{
	(void)attacker; (void)reason;
	hits++;
	hitType = type;
	ownHitDuringTrap = trapHit;
	victim->squishTimer = 1;
	return 1;
}
int RB_Hazard_HurtDriver(struct Driver *victim, int type, struct Driver *attacker, int reason)
{
	return VehPickState_NewState(victim, type, attacker, reason);
}

int OtherFX_Play(u32 sound, int flags) { (void)sound; (void)flags; return 0; }
void RB_RainCloud_Init(struct Driver *driver) { (void)driver; }
void VehPickupItem_ShootNow(struct Driver *driver, int weapon, int flags) { (void)driver; (void)weapon; (void)flags; }

static void Frames(int ms)
{
	for (int t = 0; t < ms; t += FRAME_MS) { HostTrapFrame(); }
}

static void LoadMap(void)
{
	sdata->Loading.stage = LOAD_REQUESTED;
	HostTrapFrame();
	sdata->Loading.stage = LOAD_IDLE;
}

static void Begin(void)
{
	AP_Trap_ConnectReset();
	AP_DemoCam_ConnectReset();
	memset(&game, 0, sizeof(game));
	memset(&player, 0, sizeof(player));
	memset(&rival, 0, sizeof(rival));
	memset(&s_ap, 0, sizeof(s_ap));
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.drivers[0] = &player;
	game.drivers[1] = &rival;
	game.numPlyrCurrGame = 1;
	game.gameMode1 = ADVENTURE_MODE;
	game.levelID = TIGER_TEMPLE;
	game.elapsedTimeMS = FRAME_MS;
	game.trafficLightsTimer = -960;
	player.instSelf = &playerInst;
	playerInst.thread = &playerThread;
	player.heldItemID = HELD_ITEM_NONE;
	rival.actionsFlagSet = ACTION_BOT;
	player.speedApprox = 0x4000;
	player.speed = 0x4000;
	player.const_Speed_ClassStat = 0x4000;
	s_ap.attached = true;
	slides = 3;
	allowChaos = false;
	sdata->chaosSettings.armed = false;
	game.overlayIndex_Threads = OVERLAY_INDEX_RACING_OR_BATTLE;
	boost = TIER;
	hits = wumpaTaken = 0;
	LoadMap();
	HostTrapFrame();
}

static int Gravity(struct Driver *driver) { return AP_TrapGravity(driver, 256); }

// This package has no baked-in crates. Let the real loader place one pickup
// after the trap scheduler has already observed an empty level.
enum { FILL_TRACK = NATIVE_TRACK_CUSTOM_ID_BASE + 4 };
static ctr_content_package trapPackage;
static struct Instance addedCrate;
const ctr_content_package *ap_content_plan_package(int i) { return i == 0 ? &trapPackage : NULL; }
int ArchipelagoVenue_Level(int source) { return source == ap_xvenue_source(0, 0) ? FILL_TRACK : -1; }
struct Instance *INSTANCE_Birth3D(struct Model *model, const char *name, struct Thread *thread)
{
	(void)thread;
	addedCrate = (struct Instance){.model = model, .flags = DRAW_COLLISION_MASK};
	strncpy(addedCrate.name, name, sizeof addedCrate.name - 1);
	game.JitPools.instance.taken.first = (void *)&addedCrate;
	return &addedCrate;
}
void INSTANCE_Death(struct Instance *inst) { inst->model = NULL; }
void ConvertRotToMatrix(MATRIX *m, const SVec3 *rot) { (void)m; (void)rot; }

static void TestPublishedCrates(void)
{
	CTR_TEST_SECTION("Empty Crates only reads the table at publication");
	static struct Model model;
	static struct Instance crate;
	struct InstDef entry = {.model = &model, .ptrInstance = &crate};
	model.id = PU_RANDOM_CRATE;
	for (int enabled = 0; enabled <= 1; ++enabled)
	{
		Begin();
		crate.flags = enabled ? DRAW_COLLISION_MASK : 0;
		AP_TrapLevelInstances(&entry, 1);
		// The cup's storage can be reused before the next hub load request.
		crate.flags ^= DRAW_COLLISION_MASK;
		LoadMap();
		AP_TrapReceive(AP_TRAP_EMPTY_CRATES);
		Frames(8000);
		CTR_TEST_CHECK_EQ(AP_TrapSuppressCrateReward(&player), enabled, "use the post-filter result");
	}
	AP_TrapLevelInstances(NULL, 1);
}

static void TestAddedCrates(void)
{
	CTR_TEST_SECTION("Empty Crates on a custom course without level crates");
	static const ctr_content_fill_weapon weapon = {0};
	static const ctr_content_fill_crate time = {.type = 1};
	static struct Model model;
	const int kinds[] = {PU_RANDOM_CRATE, PU_FRUIT_CRATE, STATIC_TIME_CRATE_01};
	for (int i = 0; i < 3; ++i)
	{
		Begin();
		game.levelID = FILL_TRACK;
		AP_TrapLevelInstances(NULL, 0);
		s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .host_level = FILL_TRACK,
		                           .mode = i == 2 ? AP_CONTENT_MODE_RELIC : AP_CONTENT_MODE_TROPHY};
		if (i == 2) { game.gameMode1 |= RELIC_RACE; }
		trapPackage = (ctr_content_package){.fill_weapon_count = i == 0, .fill_weapons = &weapon,
		                                    .fill_fruit_count = i == 1, .fill_crate_count = 1, .fill_crates = &time};
		ArchipelagoSession_SpawnFill();
		CTR_TEST_CHECK(ArchipelagoSession_FillFailed(), "no model means no eligible pickup");
		LoadMap();
		AP_TrapReceive(AP_TRAP_EMPTY_CRATES);
		Frames(8000);
		CTR_TEST_CHECK(!AP_TrapSuppressCrateReward(&player), "waits while there are no crates");
		model.id = kinds[i];
		game.modelPtr[kinds[i]] = &model;
		ArchipelagoSession_SpawnFill();
		CTR_TEST_CHECK(!ArchipelagoSession_FillFailed() && addedCrate.model == &model, "the only crate is a room addition");
		Frames(8000);
		CTR_TEST_CHECK_EQ(AP_TrapSuppressCrateReward(&player), i != 2, "weapon or Wumpa starts the trap, Relic time does not");
		CTR_TEST_CHECK(!AP_TrapSuppressCrateReward(&rival), "CPU rewards remain available");
		LoadMap();
		HostTrapFrame();
		CTR_TEST_CHECK(!AP_TrapSuppressCrateReward(&player), "the next race has ordinary rewards");
	}
}

// The schedule may start with a warning of a few seconds.
static int WaitFor(int effect)
{
	int ms = 0;
	while (ms < 20000 && !(effect == AP_TRAP_LOWGRAV ? Gravity(&player) != 256 : AP_TrapNoDrift(&player)))
	{
		HostTrapFrame();
		ms += FRAME_MS;
	}
	return ms < 20000;
}

static void TestDuration(void)
{
	char line[64];
	static const int seconds[AP_TRAP_TIMES] = {15, 20, 25, 30, 45, 60, 90, 0, 10};
	CTR_TEST_SECTION("the player's Trap Duration sets how long an effect lasts");
	for (int i = 0; i < AP_TRAP_TIMES; ++i)
	{
		Begin();
		s_ap.options.trapTime = i;
		CTR_TEST_CHECK_EQ(AP_TrapHostDurationMs(), seconds[i] * 1000, "the option in milliseconds");
		AP_TrapReceive(AP_TRAP_LOWGRAV);
		CTR_TEST_CHECK(WaitFor(AP_TRAP_LOWGRAV), "it starts in a race");
		CTR_TEST_CHECK_EQ(Gravity(&rival), 256, "rivals keep their gravity");
		const int length = seconds[i] ? seconds[i] : 120;
		Frames(length * 1000 - 1000);
		CTR_TEST_CHECK(Gravity(&player) != 256, "it still runs just before the end");
		int cursor = 0;
		CTR_TEST_CHECK(APTraps_NextIndicator(&cursor, line, sizeof(line)) &&
		               !strcmp(line, seconds[i] ? "LOW GRAVITY  1S" : "LOW GRAVITY  FULL RACE"),
		               "the clock outlives receipt dwell and follows the selected duration");
		if (seconds[i])
		{
			Frames(2000);
			CTR_TEST_CHECK_EQ(Gravity(&player), 256, "and stops after it");
			cursor = 0;
			CTR_TEST_CHECK(!APTraps_NextIndicator(&cursor, line, sizeof(line)), "timer disappears when the effect expires");
			continue;
		}
		Frames(2000);
		CTR_TEST_CHECK(Gravity(&player) != 256, "FULL RACE has no time limit");
		LoadMap();
		HostTrapFrame();
		CTR_TEST_CHECK_EQ(Gravity(&player), 256, "but ends with the map");
		cursor = 0;
		CTR_TEST_CHECK(!APTraps_NextIndicator(&cursor, line, sizeof(line)), "full race marker ends with the map");
	}
}

static void TestBounds(void)
{
	CTR_TEST_SECTION("traps stay with the room and out of other modes");
	Begin();
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	LoadMap();
	AP_TrapReceive(AP_TRAP_NO_DRIFTING);
	Frames(8000);
	CTR_TEST_CHECK(!AP_TrapNoDrift(&player), "a race trap waits in the hub");
	game.gameMode1 = ADVENTURE_MODE;
	LoadMap();
	CTR_TEST_CHECK(WaitFor(AP_TRAP_NO_DRIFTING), "and starts in the next race");
	CTR_TEST_CHECK(!AP_TrapNoDrift(&rival), "only for the player");
	s_ap.ready = false;
	Frames(2000);
	CTR_TEST_CHECK(AP_TrapNoDrift(&player), "a lost connection does not end it");
	game.gameMode1 = ARCADE_MODE;
	CTR_TEST_CHECK(!AP_TrapNoDrift(&player), "Arcade is untouched");
	game.gameMode1 = ADVENTURE_MODE;
	HostTrapClose();
	CTR_TEST_CHECK(!AP_TrapNoDrift(&player), "closing the slot ends it");
	Frames(20000);
	CTR_TEST_CHECK(!AP_TrapNoDrift(&player), "and nothing comes back for the next slot");
	AP_TrapReceive(AP_TRAP_NO_DRIFTING);
	s_ap.attached = false;
	Frames(20000);
	CTR_TEST_CHECK(!AP_TrapNoDrift(&player), "local Adventure never runs one");
}

static void TestInput(void)
{
	CTR_TEST_SECTION("Reverse Steering turns every fresh copy of the pad");
	Begin();
	AP_TrapReceive(AP_TRAP_REVERSE_STEERING);
	int seen = 0;
	for (int t = 0; t < 10000; t += FRAME_MS)
	{
		HostTrapFrame();
		int left[2];
		for (int call = 0; call < 2; ++call)
		{
			struct GamepadBuffer pad = {.stickLX = 0x20, .stickLY = 0x80, .stickRY = 0x80};
			u32 b[4] = {0};
			AP_TrapDriveInput(&player, &pad, &b[0], &b[1], &b[2], &b[3]);
			left[call] = pad.stickLX;
		}
		CTR_TEST_CHECK_EQ(left[0], left[1], "both calls in a frame agree");
		seen += left[0] > 0x80;
	}
	CTR_TEST_CHECK(seen > 100, "left became right");
}

static void TestHit(void)
{
	CTR_TEST_SECTION("a hit from a trap is not the player's own death");
	Begin();
	AP_TrapReceive(AP_TRAP_FLATTEN);
	Frames(10000);
	CTR_TEST_CHECK(hits == 1 && hitType == 3, "Flatten squashes the kart once");
	CTR_TEST_CHECK(ownHitDuringTrap && !trapHit, "the hit is marked while it lands, and only then");
	Begin();
	AP_TrapReceive(AP_TRAP_WUMPA_WIPEOUT);
	player.numWumpas = 5;
	Frames(8000);
	CTR_TEST_CHECK_EQ(player.numWumpas, 5, "Wumpa Wipeout waits for ten fruit");
	player.numWumpas = 10;
	Frames(8000);
	CTR_TEST_CHECK(player.numWumpas == 0 && wumpaTaken == 10, "then takes them through the normal path");
}

static void TestSurface(void)
{
	CTR_TEST_SECTION("Mud Season and Ignore Dirt");
	Begin();
	AP_TrapReceive(AP_TRAP_MUD_SEASON);
	Frames(8000);
	CTR_TEST_CHECK_EQ(ArchipelagoSession_Terrain(&player, TERRAIN_GRASS, true), TERRAIN_DIRT, "natural ground is dirt");
	CTR_TEST_CHECK_EQ(ArchipelagoSession_Terrain(&player, TERRAIN_ICE, false), TERRAIN_ICE, "a weapon's ice stays");
	CTR_TEST_CHECK_EQ(ArchipelagoSession_Terrain(&rival, TERRAIN_GRASS, true), TERRAIN_GRASS, "rivals keep the ground");
}

static void TestReroll(void)
{
	CTR_TEST_SECTION("Item Reroll gives another weapon");
	Begin();
	AP_TrapReceive(AP_TRAP_ITEM_REROLL);
	player.heldItemID = HELD_ITEM_MASK;
	for (int t = 0; t < 10000 && AP_TrapRerollExcludedItem() < 0; t += FRAME_MS) { HostTrapFrame(); }
	CTR_TEST_CHECK_EQ(AP_TrapRerollExcludedItem(), HELD_ITEM_MASK, "the held weapon is thrown away");
	for (unsigned rng = 0; rng < 64; ++rng)
	{
		CTR_TEST_CHECK(APTraps_Reroll(&player, HELD_ITEM_MASK, rng) != HELD_ITEM_MASK, "never the same one");
	}
	CTR_TEST_CHECK_EQ(APTraps_Reroll(&player, HELD_ITEM_CLOCK, 1), HELD_ITEM_CLOCK, "another roll stands");
	CTR_TEST_CHECK_EQ(APTraps_Reroll(&rival, HELD_ITEM_MASK, 1), HELD_ITEM_MASK, "rivals keep theirs");
	s_ap.weapons.enabled = true;
	s_ap.weapons.owned[AP_ItemsanityWeaponIndex(HELD_ITEM_MASK)] = 1;
	CTR_TEST_CHECK_EQ(APTraps_Reroll(&player, HELD_ITEM_MASK, 1), HELD_ITEM_MASK, "the only owned weapon may repeat");
}

static void TestFeed(void)
{
	CTR_TEST_SECTION("the item feed names a trap");
	Begin();
	AP_FeedTrapLine(AP_TRAP_ICY, 0, 1, AP_FEED_TRAP_ARMED, "Icy Road armed", 0);
	CTR_TEST_CHECK(s_ap.feed.qcount == 1 && !strcmp(s_ap.feed.queue[s_ap.feed.qhead].text, "ICY ROAD ARMED"), "one line in the font's letters");
	s_ap.options.feed = AP_SHOW_NONE;
	HostFeedReset();
	AP_FeedTrapLine(AP_TRAP_ICY, 0, 2, AP_FEED_TRAP_ARMED, "Icy Road armed", 0);
	CTR_TEST_CHECK_EQ(s_ap.feed.qcount, 0, "a hidden feed stays empty");
	Begin();
	AP_TrapReceive(AP_TRAP_NO_DRIFTING);
	HostTrapFrame();
	AP_FeedLinesPromote(&s_ap.feed);
	CTR_TEST_CHECK(s_ap.feed.vcount == 1, "incoming warning promoted");
	CTR_TEST_CHECK(WaitFor(AP_TRAP_NO_DRIFTING), "no drifting started");
	Frames(10000);
	AP_TrapReceive(AP_TRAP_NO_DRIFTING);
	HostTrapFrame();
	char line[64];
	int cursor = 0;
	CTR_TEST_CHECK(!s_ap.feed.qcount && !s_ap.feed.vcount, "live indicator replaces the grouped warning");
	CTR_TEST_CHECK(APTraps_NextIndicator(&cursor, line, sizeof(line)) && strstr(line, "15S") &&
	               !APTraps_NextIndicator(&cursor, line, sizeof(line)), "duplicate refreshes one live row");
	HostTrapClose();
	cursor = 0;
	CTR_TEST_CHECK(!APTraps_NextIndicator(&cursor, line, sizeof(line)), "slot close clears the indicator");
}

static void TestChaosPermission(void)
{
	CTR_TEST_SECTION("the visual-only Chaos pool requires host and local permission");
	Begin();
	s_ap.ready = true;
	game.gameMode1 |= ADVENTURE_ARENA;
	ArchipelagoSession_ChaosVisuals(true);
	CTR_TEST_CHECK(!sdata->chaosSettings.armed, "host denial cannot be overridden");
	allowChaos = true;
	CTR_TEST_CHECK(!strcmp(ArchipelagoSession_ChaosVisuals(false), "OFF"), "room permission does not opt in");
	ArchipelagoSession_ChaosVisuals(true);
	const struct ChaosSettings *pool = &sdata->chaosSettings;
	CTR_TEST_CHECK(pool->armed && pool->enabledCount == 2 && pool->effects[CHAOS_EFFECT_X_RAY_VISION] &&
	               pool->effects[CHAOS_EFFECT_OUT_OF_BUDGET], "only two visual effects are armed");
	for (int i = 0; i < CHAOS_EFFECT_COUNT; ++i)
	{
		if (i != CHAOS_EFFECT_X_RAY_VISION && i != CHAOS_EFFECT_OUT_OF_BUDGET)
		{
			CTR_TEST_CHECK(!pool->effects[i], "no gameplay or audio effect");
		}
	}
	game.gameMode1 = ADVENTURE_MODE;
	ArchipelagoSession_ChaosVisuals(true);
	CTR_TEST_CHECK(pool->armed, "a race cannot change the active set");
	game.gameMode1 |= ADVENTURE_ARENA;
	ArchipelagoSession_ChaosVisuals(true);
	CTR_TEST_CHECK(!pool->armed, "can opt out again");
}

static void TestChaosCamera(void)
{
	CTR_TEST_SECTION("AP drives the Expanded camera and tilt without arming random effects");
	Begin();
	struct PushBuffer view = {0};
	struct CameraDC *camera = &game.cameraDC[0];
	camera->pushBuffer = &view;
	camera->driverToFollow = &player;
	AP_TrapReceive(AP_TRAP_CLASSIC_GTA);
	Frames(5000);
	CTR_TEST_CHECK(Chaos_ApplyCameraRules(camera) && view.rot.x == CHAOS_TOP_DOWN_PITCH,
	               "Classic GTA puts the camera above the kart");
	CTR_TEST_CHECK(AP_TrapOwnsCamera(), "the demo camera cannot take over Classic GTA");
	CTR_TEST_CHECK(!APTraps_TopDown(&rival), "CPU drivers remain unchanged");
	game.gameMode1 |= PAUSE_1;
	Frames(20000);
	CTR_TEST_CHECK(!Chaos_ApplyCameraRules(camera), "pause suppresses the overhead camera");
	game.gameMode1 &= ~PAUSE_1;
	HostTrapFrame();
	CTR_TEST_CHECK(Chaos_ApplyCameraRules(camera), "unpause resumes the trap with time left");
	AP_TrapReceive(AP_TRAP_TILT_PANIC);
	Frames(5000);
	CTR_TEST_CHECK(!APTraps_TiltPanic(&player), "Tilt Panic waits while Classic GTA owns the view");
	Frames(11000);
	CTR_TEST_CHECK(!Chaos_ApplyCameraRules(camera) && view.rot.z != 0, "Tilt Panic rolls a normal view");
	CTR_TEST_CHECK(AP_TrapOwnsCamera(), "the demo camera respects Tilt Panic in the last effect bit");
	Chaos_PushDriver(&player);
	CTR_TEST_CHECK(player.velocity.x != 0, "Tilt Panic pushes the airborne driver");
	Chaos_ReleaseDriver(&player);
	CTR_TEST_CHECK(!player.velocity.x, "the push cannot accumulate across frames");
	game.gameMode1 |= PAUSE_1;
	const int phase = s_ap.tilt.elapsedMS;
	Frames(16000);
	CTR_TEST_CHECK(!APTraps_TiltPanic(&player) && phase == s_ap.tilt.elapsedMS, "pause freezes sway and suppresses tilt");
	game.gameMode1 &= ~PAUSE_1;
	HostTrapFrame();
	CTR_TEST_CHECK(APTraps_TiltPanic(&player) && !APTraps_TiltPanic(&rival), "only the local kart resumes");
	AP_TrapReceive(AP_TRAP_TILT_PANIC);
	HostTrapFrame();
	CTR_TEST_CHECK(s_ap.tilt.elapsedMS > phase && s_ap.tilt.remainingMS >= 14900, "a refresh extends the timer without restarting sway");
	LoadMap();
	CTR_TEST_CHECK(!APTraps_TiltPanic(&player) && !AP_TrapOwnsCamera(), "no tilt across loads");
	Begin();
	s_ap.options.trapTime = 7;
	s_ap.options.feed = AP_SHOW_NONE;
	AP_TrapReceive(AP_TRAP_TILT_PANIC);
	Frames(100000);
	CTR_TEST_CHECK(APTraps_TiltPanic(&player) && s_ap.tilt.remainingMS == INT32_MAX,
	               "full race sway continues with the item feed off");
	HostTrapClose();
	CTR_TEST_CHECK(!APTraps_TiltPanic(&player) && !s_ap.tilt.elapsedMS && !AP_TrapOwnsCamera(), "close releases the camera and phase");
}

static void TestChaosDrift(void)
{
	CTR_TEST_SECTION("Wrong Kart Game respects slide upgrades");
	for (int limit = 1; limit <= 5; ++limit)
	{
		Begin();
		slides = 0;
		AP_TrapReceive(AP_TRAP_WRONG_KART_GAME);
		Frames(5000);
		CTR_TEST_CHECK(!AP_TrapExpandedActive(AP_TRAP_WRONG_KART_GAME), "waits for the first slide");
		slides = limit;
		player.kartState = KS_DRIFTING;
		player.const_turboFullBarReserveGain = 10;
		Frames(5000);
		CTR_TEST_CHECK(Chaos_ChargeDrift(&player) && !Chaos_ChargeDrift(&rival), "only the player auto-charges");
		for (int i = 0; i < 128; ++i) { HostTrapFrame(); Chaos_ChargeDrift(&player); }
		earned = released = -1;
		Chaos_ReleaseDrift(&player, 0);
		const int cap = limit < 3 ? limit : 3;
		CTR_TEST_CHECK(earned == cap * 320 && released == (cap - 1) * 64, "charge is capped by the room and by three");
		player.KartStates.Drifting.numBoostsAttempted = limit;
		CTR_TEST_CHECK(!Chaos_ChargeDrift(&player), "manual attempts count toward the same slide limit");
		player.KartStates.Drifting.numBoostsAttempted = 0;
		Chaos_ChargeDrift(&player);
		const int charge = sdata->chaosRuntime.driftChargeMS[0];
		game.gameMode1 |= PAUSE_1;
		Frames(2000);
		CTR_TEST_CHECK(!Chaos_ChargeDrift(&player) && charge && sdata->chaosRuntime.driftChargeMS[0] == charge,
		               "pause preserves the charge and cannot build more");
		game.gameMode1 &= ~PAUSE_1;
		Frames(16000);
		CTR_TEST_CHECK(!Chaos_ChargeDrift(&player) && !sdata->chaosRuntime.driftChargeMS[0] &&
		               !player.KartStates.Drifting.numBoostsSuccess, "expiry restores manual drift with no stale charge");
	}
}

static void TestPartialDrift(void)
{
	CTR_TEST_SECTION("a timed charge shares the current slide and leaves other players alone");
	Begin();
	player.kartState = KS_DRIFTING;
	player.KartStates.Drifting.numBoostsAttempted = 2;
	player.KartStates.Drifting.numBoostsSuccess = 1;
	player.const_turboFullBarReserveGain = 10;
	AP_TrapReceive(AP_TRAP_WRONG_KART_GAME);
	Frames(5000);
	for (int i = 0; i < 128; ++i)
	{
		HostTrapFrame();
		Chaos_ChargeDrift(&player);
	}
	earned = released = -1;
	Chaos_ReleaseDrift(&player, 0);
	CTR_TEST_CHECK(earned == 320 && released == 0, "two manual attempts leave one charge level");
	CTR_TEST_CHECK(player.KartStates.Drifting.numBoostsSuccess == 1, "manual successes survive");
	Chaos_ChargeDrift(&player);
	player.kartState = KS_NORMAL;
	HostTrapFrame();
	CTR_TEST_CHECK_EQ(sdata->chaosRuntime.driftChargeMS[0], 0, "leaving the slide discards an unreleased charge");
	player.kartState = KS_DRIFTING;
	CTR_TEST_CHECK(Chaos_ChargeDrift(&player) && sdata->chaosRuntime.driftChargeMS[0] == FRAME_MS,
	               "a new drift starts from zero");
	sdata->chaosRuntime.driftChargeMS[1] = 123;
	game.gameMode1 |= PAUSE_1;
	HostTrapClose();
	CTR_TEST_CHECK_EQ(sdata->chaosRuntime.driftChargeMS[0], 0, "closing while paused clears the player's charge");
	CTR_TEST_CHECK_EQ(sdata->chaosRuntime.driftChargeMS[1], 123, "other players keep their charge");
	sdata->chaosRuntime.driftChargeMS[1] = 0;
}

int main(void)
{
	TestPublishedCrates();
	TestAddedCrates();
	TestChaosPermission();
	TestChaosCamera();
	TestChaosDrift();
	TestPartialDrift();
	TestDuration();
	TestBounds();
	TestInput();
	TestHit();
	TestSurface();
	TestReroll();
	TestFeed();
	return CtrTest_Summary();
}
