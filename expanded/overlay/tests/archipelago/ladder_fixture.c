// Progressive Boost with Blue Fire, Progressive Stats, starting fruit, the Turbo
// Grant and Tizi Helper, on items the server sends. ladder1 shares its ranks,
// ladder2 has them per racer and Itemsanity on top.
#include "../../game/adventure-rules/ArchipelagoHelpers.h"

static u16 s_flameVram[2][16];
static int s_flameUploads;
static u16 *flame_cells(const RECT16 *rect)
{
	REQUIRE(rect->w == 16 && rect->h == 1);
	REQUIRE((rect->x == 176 && rect->y == 256) || (rect->x == 464 && rect->y == 257));
	return s_flameVram[rect->y - 256];
}
int StoreImage(RECT16 *rect, u32 *p) { memcpy(p, flame_cells(rect), sizeof(s_flameVram[0])); return 0; }
int LoadImage(RECT16 *rect, void *p) { memcpy(flame_cells(rect), p, sizeof(s_flameVram[0])); s_flameUploads++; return 0; }

// The flame colours of the NTSC-U disc.
static const u32 s_retailFlames[2][8] = {
	{0x80DA809A, 0x805A80BA, 0x811A803A, 0x819A81DA, 0x813A817A, 0x829A821A, 0x835A839A, 0x82DA831A},
	{0x000083FF, 0x821B833E, 0x829D81B8, 0x80F6800D, 0x819A8054, 0x80D98011, 0x80078019, 0x84008015},
};

static bool flames_retail(void) { return !memcmp(s_flameVram, s_retailFlames, sizeof(s_flameVram)); }

static void ladder_flames(void)
{
	drivers[0].const_SacredFireSpeed = 0x500;
	drivers[0].fireSpeedCap = 0x2000;
	drivers[0].reserves = 100;
	// Another region's or a replaced palette stays as it is.
	s_flameUploads = 0;
	poll();
	REQUIRE(!s_flameUploads);
	drivers[0].reserves = 0;
	poll();
	memcpy(s_flameVram, s_retailFlames, sizeof(s_flameVram));
	poll();
	REQUIRE(!s_flameUploads && flames_retail());
	drivers[0].reserves = 100;
	poll();
	poll();
	REQUIRE(s_flameUploads == 2 && !flames_retail());
	drivers[0].reserves = 0;
	poll();
	REQUIRE(s_flameUploads == 4 && flames_retail());
	drivers[0].fireSpeedCap = 0;
}

// Four weapon crates behind the start line of Papu's Pyramid, and one later on.
static void ladder_tizi(bool mask)
{
	enum { CRATES = 5 };
	static struct CheckpointNode nodes[2] = {{.distToFinish = 6400}, {.pos = {.x = 5000}, .distToFinish = 3000}};
	static struct Level level = {.cnt_restart_points = 2, .ptr_restart_points = nodes};
	static struct Model model = {.id = PU_RANDOM_CRATE};
	static struct Instance crates[CRATES];
	static struct InstDef defs[CRATES];
	const int before = game.levelID;
	for (int i = 0; i < CRATES; ++i)
	{
		defs[i] = (struct InstDef){.model = &model, .ptrInstance = &crates[i], .pos = {.x = i < 4 ? i * 100 : 5000}};
	}
	game.levelID = PAPU_PYRAMID;
	game.level1 = &level;
	APHelpers_LevelInstances(defs, CRATES);
	for (int i = 0; i < CRATES; ++i)
	{
		APHelpers_WeaponBoxHit(&drivers[0], &crates[i]);
		REQUIRE(APHelpers_Roll(&drivers[0], HELD_ITEM_TNT) == (mask && i < 4 ? HELD_ITEM_MASK : HELD_ITEM_TNT));
		REQUIRE(APHelpers_Roll(&drivers[0], HELD_ITEM_TNT) == HELD_ITEM_TNT);
		APHelpers_WeaponBoxHit(&drivers[RIVAL], &crates[i]);
		REQUIRE(APHelpers_Roll(&drivers[RIVAL], HELD_ITEM_TNT) == HELD_ITEM_TNT);
	}
	APHelpers_LevelInstances(NULL, 0);
	game.levelID = before;
}

static void ladder_start(void)
{
	trophy_start();
	drivers[0].heldItemID = HELD_ITEM_NONE;
	poll();
}

static void run_ladder(char **args, unsigned long long room, bool perRacer)
{
	enum { HELD = 3, FRUIT = 4 };
	data.metaPhys[0].offset = SPEED_CLASS_STAT_OFFSET;
	for (int i = 0; i < 5; ++i) { data.metaPhys[0].value[i] = 100 + 10 * i; }
	wait_live();
	REQUIRE(ArchipelagoKart_Racer() == CRASH_BANDICOOT && ArchipelagoKart_Rule() == AP_KART_RANKS);
	REQUIRE(ArchipelagoKart_Boost(0) == 0 && ArchipelagoKart_Stat(0, 0) == 0);
	REQUIRE(ArchipelagoKart_Boost(1) == -1 && ArchipelagoKart_Stat(0, 1) == -1);
	puts("bare");
	for (int i = 0; i < 2500 && (ArchipelagoKart_Boost(0) < 3 || ArchipelagoKart_Stat(0, 0) < HELD); ++i) { poll(); }
	REQUIRE(ArchipelagoKart_Boost(0) == 3 && ArchipelagoKart_Stat(0, 0) == HELD && ArchipelagoKart_Stat(1, 0) == 0);
	struct ArchipelagoKartPreview other;
	ArchipelagoKart_Preview(NEO_CORTEX, &other);
	REQUIRE(other.boost == (perRacer ? 0 : 3) && other.ranks[0] == (perRacer ? 0 : HELD));
	REQUIRE(ArchipelagoKart_Stat(0, -1) == HELD - 1);

	REQUIRE(warp(N_SANITY_BEACH, 6) == 6);
	ladder_start();
	REQUIRE(s_speedWritten == 100 + 10 * (HELD - 1));
	check_race_setup(HELD - 1, 1);
	REQUIRE(drivers[0].numWumpas == FRUIT);
	ladder_flames();
	ladder_tizi(!perRacer);
	if (perRacer)
	{
		REQUIRE(drivers[0].heldItemID == HELD_ITEM_NONE);
		puts("unarmed");
		for (int i = 0; i < 2500 && drivers[0].heldItemID != HELD_ITEM_TURBO; ++i) { poll(); }
		ladder_tizi(true);
	}
	REQUIRE(drivers[0].heldItemID == HELD_ITEM_TURBO);
	drivers[0].heldItemID = HELD_ITEM_NONE;
	for (int i = 0; i < 10; ++i) { poll(); }
	REQUIRE(drivers[0].heldItemID == HELD_ITEM_NONE && drivers[0].numWumpas == FRUIT);
	REQUIRE(ArchipelagoSession_Restart());
	ladder_start();
	REQUIRE(drivers[0].heldItemID == HELD_ITEM_TURBO && drivers[0].numWumpas == FRUIT);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	return_to(N_SANITY_BEACH, 6, 6);
	puts("raced");

	// The room keeps the lowered rank for the next session.
	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	for (int i = 0; i < 2500 && (!ap_net_doors_ready() || ArchipelagoKart_Boost(0) != 3 || ArchipelagoKart_Stat(0, 0) != HELD - 1); ++i) { poll(); }
	REQUIRE(ArchipelagoKart_Boost(0) == 3 && ArchipelagoKart_Stat(0, 0) == HELD - 1);
	REQUIRE(ArchipelagoKart_Stat(0, 1) == HELD && ArchipelagoKart_Stat(0, 1) == -1);
	puts("restored");
}
