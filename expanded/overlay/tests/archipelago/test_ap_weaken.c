// Weakened Kart: one rank off speed, acceleration and turning while it lasts,
// and back to the exact values afterwards. Progressive Stats: the received ranks
// drive the kart, the player can go lower, and the room remembers that.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoKart.c>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
ctr_seed_config ctr_cfg;
static struct GameTracker game;
static struct Driver player;
static bool trap;
static int writes, speed, jump;
static unsigned long long room = 7;
static int stored[AP_NET_STATS_MAX], stores, storedCount;
static unsigned storedRevision;
static struct MetaPhys rows[2] = {
	{.offset = SPEED_CLASS_STAT_OFFSET, .value = {100, 110, 120, 130, 140}},
	{.offset = 0x7000, .value = {5, 5, 5, 5, 5}},
};

int AP_TrapWeakenedActive(struct Driver *driver) { return trap && driver == &player; }
int AP_TrapWeakenBoostTier(int tier) { return tier; }
bool AdventureSession_HasPadHost(void) { return true; }
unsigned long long ArchipelagoSession_Room(void) { return room; }
void VehBirth_SetConstsForClass(struct Driver *driver, int class)
{
	(void)class;
	CTR_TEST_CHECK(driver == &player, "driver == &player");
	writes++;
	speed = ArchipelagoKart_Physics(0, &rows[0], 120);
	jump = ArchipelagoKart_Physics(0, &rows[1], 5);
}

int ap_net_doors_ready(void) { return 1; }
void ap_net_statselect_subscribe(void) {}
unsigned ap_net_statselect_revision(void) { return storedRevision; }
int ap_net_statselect_known(int *out, int n)
{
	memcpy(out, stored, n * sizeof(*out));
	return storedRevision != 0;
}
void ap_net_statselect_set(const int *values, int n)
{
	memcpy(stored, values, n * sizeof(*values));
	storedCount = n;
	stores++;
}

// Only a connected room reaches these.
void ap_net_character_subscribe(int racer) { (void)racer; abort(); }
unsigned ap_net_character_revision(void) { abort(); }
int ap_net_character_known(int *racer) { (void)racer; abort(); }
void ap_net_character_set(int racer) { (void)racer; abort(); }
void ap_net_editstats_subscribe(void) { abort(); }
unsigned ap_net_editstats_revision(void) { abort(); }
int ap_net_editstats_known(int *out, int n) { (void)out; (void)n; abort(); }
void ap_net_editstats_set(const int *values, int n) { (void)values; (void)n; abort(); }
void NativeCharacterLibrary_PrepareActive(int (*resolveBase)(const char *)) { (void)resolveBase; abort(); }
const char *LANG_GetString(s32 id) { (void)id; return "RACER"; }

// Without a connected room, so nothing binds or reloads.
static void Frame(void)
{
	const bool live = s_kart.live;
	room = 0;
	ArchipelagoKart_Frame();
	room = 7;
	s_kart.live = live;
}

static void Receive(int index, int copies)
{
	while (copies--) { ArchipelagoKart_Receive(AP_ITEM_BASE + index); }
}

static void NewRoom(void)
{
	ArchipelagoKart_Reset();
	s_kart.room = room;
	s_kart.roster.count = AP_ROSTER_RETAIL + ctr_cfg.custom_racer_count;
	for (int i = 0; i < KartStatValues(); ++i) { *KartWireLimit(i) = AP_SS_FOLLOW; }
	for (int i = 0; i < (int)len(s_kart.limits); ++i) { s_kart.limits[i].slides = AP_SS_FOLLOW; }
}

static void TestRanks(void)
{
	const int shared = AP_CAPABILITY_ITEM_FIRST_INDEX;
	trap = false;
	Frame();
	NewRoom();
	s_kart.live = true;
	s_kart.statSource = AP_KART_STATS_PROGRESSIVE;
	s_kart.statsMode = AP_CAP_MODE_SHARED_GLOBAL;
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Rule(), AP_KART_RANKS, "rule");

	// Nothing received: rank 0, and nothing to choose.
	Frame();
	CTR_TEST_CHECK_EQ(speed, 100, "speed at rank 0");
	CTR_TEST_CHECK_EQ(jump, 5, "jump has no chain");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 1), -1, "no rank to raise");
	CTR_TEST_CHECK_EQ(stores, 0, "stores");
	writes = 0;

	// An upgrade in the middle of a race works at once, and only once.
	Receive(shared + AP_CAP_CHAIN_TOP_SPEED, 2);
	Frame();
	Frame();
	CTR_TEST_CHECK_EQ(writes, 1, "writes");
	CTR_TEST_CHECK_EQ(speed, 120, "speed at rank 2");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 0), 2, "top speed row");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(1, 0), 0, "acceleration row");
	Receive(shared + AP_CAP_CHAIN_ACCEL, 1);
	Receive(shared + AP_CAP_CHAIN_TURNING, 9);
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(1, 0), 1, "acceleration row");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(2, 0), AP_CAP_STAT_COPIES, "turning stops at the top");

	// The trap takes one rank from what the kart drives, never below 0.
	trap = true;
	Frame();
	CTR_TEST_CHECK_EQ(speed, 110, "weakened");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 0), 2, "menu keeps the rank");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, -1), 1, "lower");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, -1), 0, "lower");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, -1), -1, "lowest");
	Frame();
	CTR_TEST_CHECK_EQ(speed, 100, "weakened at 0");
	trap = false;

	// A choice stays when upgrades arrive; back at the limit it follows them.
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 1), 1, "raise");
	Receive(shared + AP_CAP_CHAIN_TOP_SPEED, 1);
	Frame();
	CTR_TEST_CHECK_EQ(speed, 110, "keeps the choice");
	CTR_TEST_CHECK_EQ(stores, 3, "stores");
	CTR_TEST_CHECK_EQ(stored[AP_CAP_CHAIN_TOP_SPEED], 1, "stored in the shared row");
	ArchipelagoKart_Stat(0, 1);
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 1), 3, "raise to the limit");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 1), -1, "received limit");
	Receive(shared + AP_CAP_CHAIN_TOP_SPEED, 1);
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 0), 4, "follows upgrades");

	// Per racer: items and stored rows use item order, not the racer's own ID.
	s_kart.statsMode = AP_CAP_MODE_PER_CHARACTER;
	for (int slot = 0; slot < AP_CHARACTER_ITEM_COUNT; ++slot)
	{
		s_kart.racer = s_roster[slot];
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(1, 0), 0, "shared items do not count");
		Receive(AP_CAPABILITY_PC_ITEM_FIRST_INDEX + slot * AP_CAP_CHAIN_COUNT + AP_CAP_CHAIN_ACCEL, 2);
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(1, 0), 2, "own items");
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(1, -1), 1, "own choice");
		CTR_TEST_CHECK_EQ(stored[(1 + slot) * AP_CAP_CHAIN_COUNT + AP_CAP_CHAIN_ACCEL], 1, "own stored cell");
	}

	// A new connection reads the stored choices once per revision.
	NewRoom();
	s_kart.statsMode = AP_CAP_MODE_PER_CHARACTER;
	Receive(AP_CAPABILITY_PC_ITEM_FIRST_INDEX + 5 * AP_CAP_CHAIN_COUNT + AP_CAP_CHAIN_ACCEL, 4);
	KartRestoreLimits();
	s_kart.racer = s_roster[5];
	CTR_TEST_CHECK_EQ(s_kart.limits[1 + s_roster[5]].selected[AP_CAP_CHAIN_ACCEL], AP_SS_FOLLOW, "not known yet");
	storedRevision = 1;
	KartRestoreLimits();
	CTR_TEST_CHECK_EQ(KartRankFor(s_roster[5], AP_CAP_CHAIN_ACCEL, 0), 1, "restored");
}

// The room's own racers: their items and stored rows follow the retail ones,
// and nobody else's items count for them.
static void TestCustomRacers(void)
{
	static const struct ctr_custom_racer customs[] = {
		{.key = "one", .id = "x:one", .name = "One", .base = NITROS_OXIDE, .klass = 2},
		{.key = "two", .id = "x:two", .name = "Two", .base = CRASH_BANDICOOT, .klass = 1},
	};
	const long first[] = {AP_CUSTOM_RACER_ITEM_BASE, AP_CUSTOM_RACER_ITEM_BASE + 2500 * AP_CUSTOM_RACER_ITEM_STRIDE};
	ctr_cfg.custom_racer_count = 2;
	memcpy(ctr_cfg.custom_racer_item, first, sizeof(first));
	NewRoom();
	s_kart.live = true;
	s_kart.needsUnlock = true;
	s_kart.starter = CRASH_BANDICOOT;
	s_kart.customs = customs;
	s_kart.statSource = AP_KART_STATS_PROGRESSIVE;
	s_kart.boostMode = s_kart.statsMode = AP_CAP_MODE_PER_CHARACTER;
	for (int i = 0; i < 2; ++i)
	{
		const int racer = AP_CUSTOM_RACER_FIRST + i;
		s_kart.racer = racer;
		CTR_TEST_CHECK_EQ(ArchipelagoKart_RacerState(racer), AP_RACER_LOCKED, "locked");
		ArchipelagoKart_Receive(first[i] + AP_CUSTOM_RACER_ITEM_UNLOCK);
		CTR_TEST_CHECK_EQ(ArchipelagoKart_RacerState(racer), AP_RACER_AVAILABLE, "unlocked");
		CTR_TEST_CHECK_EQ(ArchipelagoKart_RacerState(customs[i].base), i ? AP_RACER_AVAILABLE : AP_RACER_LOCKED, "its base is another racer");
		for (int item = 0; item < AP_CUSTOM_RACER_ITEM_STRIDE; ++item) { if (item > AP_CUSTOM_RACER_ITEM_COMBINED) { ArchipelagoKart_Receive(first[i] + item); } }
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), 1, "one Boost");
		for (int row = 0; row < 3; ++row) { CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(row, 0), 1, "one of each rank"); }
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(2, -1), 0, "own choice");
		CTR_TEST_CHECK_EQ(storedCount, AP_NET_STATSELECT_COUNT + 2 * AP_CAP_CHAIN_COUNT, "a row for every racer");
		CTR_TEST_CHECK_EQ(stored[AP_NET_STATSELECT_COUNT + i * AP_CAP_CHAIN_COUNT + AP_CAP_CHAIN_TURNING], 0, "own stored cell");
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Class(racer), customs[i].klass, "own class");
	}
	CTR_TEST_CHECK_EQ(ArchipelagoKart_RacerState(AP_CUSTOM_RACER_FIRST + 2), AP_RACER_INVALID, "no third one");
	ctr_cfg.custom_racer_count = 0;
}

// A team's starting ranks and classes, and one item line per racer.
static void TestTeamStats(void)
{
	ctr_cfg.custom_racer_count = 1;
	ctr_cfg.custom_racer_item[0] = AP_CUSTOM_RACER_ITEM_BASE;
	static const struct ctr_custom_racer velo = {.key = "one", .id = "x:one", .name = "One", .base = NITROS_OXIDE, .klass = 2};
	const int start = ctr_cfg.starting_character;
	ctr_cfg.starting_character = POLAR;
	NewRoom();
	s_kart.live = true;
	s_kart.needsUnlock = true;
	s_kart.starter = POLAR;
	s_kart.customs = &velo;
	s_kart.statSource = AP_KART_STATS_PROGRESSIVE;
	s_kart.boostMode = AP_CAP_MODE_PER_CHARACTER;
	s_kart.statsMode = AP_CAP_MODE_SHARED_GLOBAL;
	ctr_cfg.start_rank[POLAR][2] = 2;
	ctr_cfg.start_rank[AP_CUSTOM_RACER_FIRST][0] = 3;
	Receive(AP_CAPABILITY_ITEM_FIRST_INDEX + AP_CAP_CHAIN_TOP_SPEED, 2);
	s_kart.racer = POLAR;
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 0), 2, "shared items from the bottom");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(2, 0), 2, "own starting rank");
	bool perRacer;
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Received(2, &perRacer), 2, "the tracker counts it");
	s_kart.racer = AP_CUSTOM_RACER_FIRST;
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(0, 0), AP_CAP_STAT_COPIES, "never above the top");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Stat(1, 0), 0, "no other stat");

	char text[80];
	const long own = AP_CUSTOM_RACER_ITEM_BASE + AP_CUSTOM_RACER_ITEM_COMBINED;
	static const char *const gains[] = {"One UNLOCKED", "One GETS BOOST", "One GETS USF"};
	for (int copy = 0; copy < 3; ++copy)
	{
		ArchipelagoKart_Receive(own);
		CTR_TEST_CHECK_EQ(ArchipelagoKart_RacerState(AP_CUSTOM_RACER_FIRST), AP_RACER_AVAILABLE, "the first copy unlocks");
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), copy, "then the Boosts follow");
		CTR_TEST_CHECK(ArchipelagoKart_CombinedText(own, text, sizeof(text)) && !strcmp(text, gains[copy]), "and the message says which");
	}
	s_kart.racer = POLAR;
	ArchipelagoKart_Receive(AP_COMBINED_RACER_ITEM_FIRST + 2); // Polar in the roster order
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), 1, "the starting racer needs no unlock");
	CTR_TEST_CHECK(!ArchipelagoKart_CombinedText(own + 1, text, sizeof(text)), "another item");

	s_kart.statSource = 0;
	s_kart.forcedClass = 3;
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Class(POLAR), 2, "the general starting class");
	ctr_cfg.team_class[POLAR] = ctr_cfg.team_class[AP_CUSTOM_RACER_FIRST] = 2;
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Class(POLAR), 1, "a teammate's class goes first");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Class(AP_CUSTOM_RACER_FIRST), 1, "also for a custom racer");
	memset(ctr_cfg.team_class, 0, sizeof(ctr_cfg.team_class));
	memset(ctr_cfg.start_rank, 0, sizeof(ctr_cfg.start_rank));
	ctr_cfg.custom_racer_count = 0;
	ctr_cfg.starting_character = start;
}

// Blue Fire: any pad pays its speed, later boosts keep it, and a U-turn keeps
// the reserves. One tier lower, or a rival, drives as before.
static void TestBlueFire(void)
{
	struct Driver rival = {0};
	const unsigned pad = TURBO_PAD | FREEZE_RESERVES_ON_TURBO_PAD;
	NewRoom();
	s_kart.live = true;
	s_kart.racer = CRASH_BANDICOOT;
	s_kart.boostMode = AP_CAP_MODE_SHARED_GLOBAL;
	player.const_SacredFireSpeed = rival.const_SacredFireSpeed = 0x500;
	player.fireSpeedCap = rival.fireSpeedCap = 0x2000;
	for (int tier = 0; tier <= 3; ++tier)
	{
		s_kart.blueFire = tier == 3;
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), tier, "received tier");
		const bool blue = tier == 3;
		int reserves = 0x3c0, level = 0x100;
		CTR_TEST_CHECK(ArchipelagoKart_FireGrant(&player, &reserves, pad, &level), "pads always pay");
		CTR_TEST_CHECK_EQ(reserves, blue ? 960 : 0x3c0, "pad reserves");
		CTR_TEST_CHECK_EQ(level, blue ? 0x800 : 0x100, "pad fire");
		reserves = 0x100;
		level = 0x80;
		CTR_TEST_CHECK_EQ(ArchipelagoKart_FireGrant(&player, &reserves, TURBO_PAD | SUPER_ENGINE, &level), tier > 0, "Super Engine");
		CTR_TEST_CHECK_EQ(level, 0x80, "Super Engine keeps its fire");
		CTR_TEST_CHECK_EQ(ArchipelagoKart_KeepsFireCap(&player), blue, "keeps the speed");
		CTR_TEST_CHECK_EQ(ArchipelagoKart_KeepsReserves(&player, BTN_DOWN), blue, "U-turn keeps reserves");
		CTR_TEST_CHECK(!ArchipelagoKart_KeepsReserves(&player, 0), "plain braking does not");
		CTR_TEST_CHECK_EQ(ArchipelagoKart_UTurn(&player, BTN_DOWN, true, false), blue, "U-turn lets go of the accelerator");
		CTR_TEST_CHECK(!ArchipelagoKart_UTurn(&player, BTN_DOWN, true, true), "unless Cross is held");
		CTR_TEST_CHECK(!ArchipelagoKart_KeepsFireCap(&rival) && !ArchipelagoKart_KeepsReserves(&rival, BTN_DOWN), "rivals");
		s_kart.blueFire = true;
		Receive(AP_CAPABILITY_ITEM_FIRST_INDEX + AP_CAP_CHAIN_BOOST, 1);
	}
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), 3, "a fourth copy adds nothing");
	player.fireSpeedCap = 0x500;
	CTR_TEST_CHECK(!ArchipelagoKart_KeepsFireCap(&player), "ordinary fire is not kept");
	player.jump_LandingBoost = 1;
	CTR_TEST_CHECK(ArchipelagoKart_KeepsReserves(&player, 0), "a landing boost counts as a U-turn");

	// Reserves never pass what the kart can store.
	player.reserves = 0x7f00;
	int reserves = 0x960, level = 0x80;
	CTR_TEST_CHECK(ArchipelagoKart_FireGrant(&player, &reserves, 0, &level), "slide boost");
	CTR_TEST_CHECK_EQ(reserves, 0xff, "clamped");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(-1), 2, "the player can go back to USF");
	CTR_TEST_CHECK(!ArchipelagoKart_KeepsReserves(&player, BTN_DOWN), "and drives USF");
}

// Slide boosts and Blue Fire with items of their own, and in the Boost line.
static void TestBoostTree(void)
{
	const unsigned pad = TURBO_PAD | FREEZE_RESERVES_ON_TURBO_PAD;
	const int polar = 2; // his place in the roster order
	char name[64], text[64];
	bool held;
	NewRoom();
	s_kart.live = true;
	s_kart.racer = POLAR;
	s_kart.boostMode = AP_CAP_MODE_SHARED_GLOBAL;
	s_kart.blueFire = true;
	s_kart.tree = (AP_BoostTree){.max_slides = 5, .slides = AP_BT_PER_RACER, .blue_fire = AP_BT_STAGES, .fire_tree = AP_BT_SHARED};
	ArchipelagoKart_Receive(AP_SLIDE_ITEM_FIRST + polar);
	ArchipelagoKart_Receive(AP_SLIDE_ITEM_SHARED); // not in such a room, and counts for nobody
	ArchipelagoKart_Receive(AP_FIRE_ITEM_SHARED);
	CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideLimit(&player), 0, "no slide boost before Boost");
	CTR_TEST_CHECK(ArchipelagoKart_TreeRow(0, name, sizeof(name), text, sizeof(text), &held) && held &&
	               !strcmp(name, "SLIDE BOOSTS (THIS RACER)") && !strcmp(text, "1, NEEDS BOOST"), "it waits");
	CTR_TEST_CHECK(ArchipelagoKart_TreeRow(1, name, sizeof(name), text, sizeof(text), &held) &&
	               !strcmp(name, "BLUE FIRE") && !strcmp(text, "1, NEEDS USF"), "and so does Blue Fire");
	Receive(AP_CAPABILITY_ITEM_FIRST_INDEX + AP_CAP_CHAIN_BOOST, 1);
	CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideLimit(&player), 1, "then it works");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), 1, "without Blue Fire");
	for (int i = 0; i < 5; ++i) { ArchipelagoKart_Receive(AP_SLIDE_ITEM_FIRST + polar); }
	CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideLimit(&player), 5, "five at most");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideTurbo(-1), 4, "the player may use fewer");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideTurbo(1), 5, "and go back");
	CTR_TEST_CHECK(ArchipelagoKart_TreeRow(0, name, sizeof(name), text, sizeof(text), &held) && !strcmp(text, "5 OF 5"), "all of them");
	s_kart.racer = CRASH_BANDICOOT;
	CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideLimit(&player), 0, "another racer has his own");

	// Stage one: a super pad starts it, and a normal pad only keeps it going.
	Receive(AP_CAPABILITY_ITEM_FIRST_INDEX + AP_CAP_CHAIN_BOOST, 1);
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), 3, "first stage");
	player.const_SacredFireSpeed = 0x500;
	const struct { int cap, reserves; u32 step; bool one; } pads[] = {
		{0x500, 0, 0, false}, {0x500, 400, 0, false}, {0x2000, 0, 0, false}, {0x2000, 400, 0, true}, {0x500, 0, COLL_STEP_TRIGGER_SUPER_TURBO_PAD, true}};
	for (int stage = 1; stage <= 2; ++stage)
	{
		for (int i = 0; i < (int)len(pads); ++i)
		{
			int reserves = 0x3c, level = 0x100;
			player.fireSpeedCap = pads[i].cap;
			player.reserves = pads[i].reserves;
			player.stepFlagSet = pads[i].step;
			CTR_TEST_CHECK(ArchipelagoKart_FireGrant(&player, &reserves, pad, &level), "pads always pay");
			CTR_TEST_CHECK_EQ(level, stage == 2 || pads[i].one ? 0x800 : 0x100, "Blue Fire from this pad");
		}
		player.fireSpeedCap = 0x2000;
		CTR_TEST_CHECK(ArchipelagoKart_KeepsFireCap(&player), "both stages keep it");
		ArchipelagoKart_Receive(AP_FIRE_ITEM_SHARED);
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), 4, "second stage, and no third");
	}
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(-1), 3, "the player can go back a stage");
	CTR_TEST_CHECK(ArchipelagoKart_ReportTier(4) == 3 && ArchipelagoKart_ReportTier(3) == 2 && ArchipelagoKart_ReportTier(-1) == -1, "as reports know them");
	player.stepFlagSet = 0;
	player.reserves = player.fireSpeedCap = 0;

	// Everything in the line of one item, and its messages.
	static const char *const gains[] = {"POLAR UNLOCKED", "POLAR GETS BOOST", "POLAR GETS SLIDE BOOST 2", "POLAR GETS USF", "POLAR GETS SLIDE BOOST 3",
	                                    "POLAR GETS SLIDE BOOST 4", "POLAR GETS SUPER PAD FIRE", "POLAR GETS ALL PAD FIRE", "POLAR GETS ALL PAD FIRE"};
	static const int slides[] = {0, 1, 2, 2, 3, 4, 4, 4, 4}, tiers[] = {0, 1, 1, 2, 2, 2, 3, 4, 4};
	NewRoom();
	s_kart.live = true;
	s_kart.needsUnlock = true;
	s_kart.starter = CRASH_BANDICOOT;
	s_kart.racer = POLAR;
	s_kart.boostMode = AP_CAP_MODE_PER_CHARACTER;
	s_kart.blueFire = true;
	s_kart.tree = (AP_BoostTree){.max_slides = 4, .slides = AP_BT_WITH_BOOST, .blue_fire = AP_BT_STAGES};
	for (int copy = 0; copy < (int)len(gains); ++copy)
	{
		ArchipelagoKart_Receive(AP_COMBINED_RACER_ITEM_FIRST + polar);
		CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), tiers[copy], "tier");
		CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideLimit(&player), slides[copy], "slide boosts");
		CTR_TEST_CHECK(ArchipelagoKart_CombinedText(AP_COMBINED_RACER_ITEM_FIRST + polar, text, sizeof(text)) &&
		               !strcmp(text, gains[copy]), gains[copy]);
		// The feed knows every message, so none loses its gain beside a sender.
		for (int room = 14; room <= 21; ++room)
		{
			char fit[64];
			snprintf(fit, sizeof(fit), "%s", text);
			AP_ItemAliasFit(fit, room);
			CTR_TEST_CHECK((int)strlen(fit) <= room && !strncmp(fit, "POL", 3) && fit[strlen(fit) - 1] == text[strlen(text) - 1], "the gain fits");
		}
	}
	CTR_TEST_CHECK(ArchipelagoKart_TreeRow(0, name, sizeof(name), text, sizeof(text), &held) && !strcmp(text, "4 OF 4") &&
	               !ArchipelagoKart_TreeRow(1, name, sizeof(name), text, sizeof(text), &held), "one row, for the slides");

	// Progressive Boost off: slide items count at once.
	s_kart.boostMode = AP_CAP_MODE_OFF;
	s_kart.blueFire = false;
	s_kart.tree = (AP_BoostTree){.max_slides = 1, .slides = AP_BT_SHARED};
	CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideLimit(&player), 0, "none yet");
	ArchipelagoKart_Receive(AP_SLIDE_ITEM_SHARED);
	CTR_TEST_CHECK_EQ(ArchipelagoKart_SlideLimit(&player), 1, "one at most");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Boost(0), 2, "USF for everybody");
	s_kart.tree = (AP_BoostTree){0};
}

// What each Blue Fire setting pays on the two kinds of pad, with the engine's own
// grants. Cold is without a flame, burning has reserves above Sacred speed, and
// out is what a wall leaves behind: the speed cap stays, the reserves are gone.
static void TestFirePads(void)
{
	enum { COLD, BURNING, OUT };
	const unsigned pad = TURBO_PAD | FREEZE_RESERVES_ON_TURBO_PAD;
	static const struct { bool fire; int tree; const char *names[3]; } rooms[] = {
		{false, 0, {"USF", "USF", "USF"}},
		{true, AP_BT_SUPER_PADS, {"USF", "SUPER PAD FIRE", "SUPER PAD FIRE"}},
		{true, 0, {"USF", "BLUE FIRE", "BLUE FIRE"}},
		{true, AP_BT_STAGES, {"USF", "SUPER PAD FIRE", "ALL PAD FIRE"}},
	};
	for (int i = 0; i < (int)len(rooms); ++i)
	{
		NewRoom();
		s_kart.live = true;
		s_kart.racer = CRASH_BANDICOOT;
		s_kart.boostMode = AP_CAP_MODE_SHARED_GLOBAL;
		s_kart.blueFire = rooms[i].fire;
		s_kart.tree = (AP_BoostTree){.blue_fire = rooms[i].tree};
		player.const_SacredFireSpeed = 0x1000;
		player.turbo_outsideTimer = 0;
		Receive(AP_CAPABILITY_ITEM_FIRST_INDEX + AP_CAP_CHAIN_BOOST, 1);
		for (int copies = 2; copies <= 4; ++copies)
		{
			Receive(AP_CAPABILITY_ITEM_FIRST_INDEX + AP_CAP_CHAIN_BOOST, 1);
			const bool fire = rooms[i].fire && copies > 2;
			const bool every = fire && (!rooms[i].tree || (rooms[i].tree == AP_BT_STAGES && copies == 4));
			CTR_TEST_CHECK(!strcmp(ArchipelagoKart_BoostName(ArchipelagoKart_Boost(0)), rooms[i].names[copies - 2]), rooms[i].names[copies - 2]);
			for (int state = COLD; state <= OUT; ++state)
			{
				player.fireSpeedCap = state == COLD ? 0x1000 : 0x4800;
				player.reserves = state == BURNING ? 400 : 0;
				CTR_TEST_CHECK_EQ(ArchipelagoKart_KeepsFireCap(&player), fire && state != COLD, "a slide boost keeps the speed");

				int reserves = VEH_PHYS_FORCE_TURBO_PAD_RESERVES, level = VEH_PHYS_FORCE_TURBO_PAD_FIRE_LEVEL;
				const bool blue = every || (fire && state == BURNING);
				player.stepFlagSet = COLL_STEP_TRIGGER_TURBO_PAD;
				CTR_TEST_CHECK(ArchipelagoKart_FireGrant(&player, &reserves, pad, &level), "a normal pad pays");
				CTR_TEST_CHECK_EQ(reserves, 960, "normal pad reserves");
				CTR_TEST_CHECK_EQ(level, blue ? 0x800 : 0x100, "normal pad fire");

				reserves = VEH_PHYS_FORCE_SUPER_TURBO_PAD_RESERVES;
				level = VEH_PHYS_FORCE_SUPER_TURBO_PAD_FIRE_LEVEL;
				player.stepFlagSet = COLL_STEP_TRIGGER_SUPER_TURBO_PAD;
				CTR_TEST_CHECK(ArchipelagoKart_FireGrant(&player, &reserves, pad, &level), "a super pad pays");
				CTR_TEST_CHECK_EQ(reserves, fire ? 960 : 120, "super pad reserves");
				CTR_TEST_CHECK_EQ(level, 0x800, "super pad fire");
			}
		}
	}
	s_kart.boostMode = AP_CAP_MODE_OFF;
	s_kart.blueFire = false;
	s_kart.tree = (AP_BoostTree){0};
	player.stepFlagSet = 0;
	player.reserves = player.fireSpeedCap = 0;
}

int main(void)
{
	sdata->gGT = &game;
	game.gameMode1 = ADVENTURE_MODE;
	game.drivers[0] = &player;
	sdata->Loading.stage = LOAD_IDLE;
	s_kart.room = room;
	s_kart.roster.count = AP_ROSTER_RETAIL;

	Frame();
	CTR_TEST_CHECK_EQ(writes, 0, "writes");
	trap = true;
	Frame();
	Frame();
	CTR_TEST_CHECK_EQ(writes, 1, "writes");
	CTR_TEST_CHECK(speed < 120, "speed < 120");
	CTR_TEST_CHECK_EQ(jump, 5, "jump");
	CTR_TEST_CHECK_EQ(ArchipelagoKart_Physics(1, &rows[0], 120), 120, "rivals keep their speed");
	trap = false;
	Frame();
	Frame();
	CTR_TEST_CHECK_EQ(writes, 2, "writes");
	CTR_TEST_CHECK_EQ(speed, 120, "speed");

	// The kart leaves with the map. A new one is made with the right values.
	trap = true;
	Frame();
	game.drivers[0] = NULL;
	Frame();
	game.drivers[0] = &player;
	Frame();
	CTR_TEST_CHECK_EQ(writes, 4, "writes");
	TestRanks();
	TestCustomRacers();
	TestTeamStats();
	TestBlueFire();
	TestBoostTree();
	TestFirePads();
	return CtrTest_Summary();
}
