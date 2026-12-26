// A garage's drawn kit, N. Oxide's composed attack and the attacker of a Purple Gem
// Cup leg, driven by the real boss weapon loop around a lap.
#include <shared/ctr_test.h>
#include <common.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
struct OverlayDATA_231 D231;
NativeConfig g_config;
ctr_seed_config ctr_cfg;
AP_BossEncounters ctr_boss_encounters;
static struct GameTracker game;
static struct Level level;
static struct CheckpointNode nodes[256];
static struct Driver karts[8];
static struct Instance insts[8], maskInst, bubble;
static struct Thread threads[8], maskThread, bubbleThread;
static struct Shield shield;
static struct MaskHeadWeapon mask;
static struct MetaDataBOSS retailWeapons[5][8];
static ctr_content_pad purple = {.occupied = 1, .cup = 1, .gem_cup = 104};
static struct AdventureBoss boss;
static ctr_content_bosses bosses;
static int fired[64], firedBy[64], shots, engines;
static bool routeLive = true;

int ArchipelagoKart_EngineRacer(int racer) { return racer; }
int ap_content_plan_active(void) { return 1; }
const ctr_content_bosses *ap_content_plan_bosses(void) { return &bosses; }
const ctr_content_pad *ap_content_plan_pad(int physical) { return physical == 104 ? &purple : NULL; }
int ap_xroute_is_live(ap_xroute_session *session, const ap_xroute *route) { (void)session; return routeLive && route->attempt; }
const struct AdventureBoss *AdventureSession_Boss(int bossID) { (void)bossID; return &boss; }
int AdventureSession_BossHomeTrack(int weapons) { (void)weapons; return -1; }
int GAMEPROG_AdventureBossLosses(int losses) { return losses; }
int LOAD_AdventureBossDriverSlot(void) { return 1; }
s32 RngDeadCoed(struct RngDeadCoedState *state) { (void)state; return 0; }
s32 MixRNG_Scramble(void) { return 999; }
void Voiceline_RequestPlay(u32 voice, u32 a, u32 b) { (void)voice; (void)a; (void)b; }
void Voiceline_RequestPlayOwned(u32 voice, u32 a, u32 b, const struct Driver *d) { (void)voice; (void)a; (void)b; (void)d; }
int OtherFX_Play(u32 sound, int flags) { (void)sound; (void)flags; return 0; }
b32 VehPickupItem_MaskBoolGoodGuy(struct Driver *d) { (void)d; return 0; }
void VehFire_Increment(struct Driver *d, int reserves, u32 type, int level) { (void)type; (void)level; d->reserves = reserves; engines++; }
static unsigned wonBits;
int ap_net_boss_won_known(void) { return 1; }
unsigned ap_net_boss_won_bits(void) { return wonBits; }
void ap_net_boss_won_record(unsigned bit) { wonBits |= bit; }
void AP_LogLine(const char *msg) { (void)msg; }

// What the engine does with the items the rules hand it.
void VehPickupItem_ShootNow(struct Driver *d, s32 item, s32 flags)
{
	(void)flags;
	firedBy[shots % len(fired)] = d->driverID;
	fired[shots++ % len(fired)] = item == 2 ? d->heldItemID : item;
	if (item == HELD_ITEM_SHIELD) { d->instBubbleHold = &bubble; bubble.thread = &bubbleThread; bubbleThread.object = &shield; shield.flags = 0; }
	if (item == HELD_ITEM_MASK)
	{
		maskThread = (struct Thread){.modelIndex = STATIC_UKAUKA, .object = &mask, .inst = &maskInst};
		d->instSelf->thread->childThread = &maskThread;
	}
	if (item == HELD_ITEM_SUPER_ENGINE) { d->superEngineTimer = 0x1e00; }
}

static void Kit(AP_BossKitSegment *kit, int points, int a, int b, int c, int d, int e)
{
	const int weapon[] = {a, b, c, d, e};
	for (int i = 0; i < 5; i++)
	{
		int row = 0;
		while (AP_BOSS_KIT_CERTIFIED[row][0] != weapon[i]) { row++; }
		kit[i] = (AP_BossKitSegment){.checkpoint = i * (points - 1) / 5, .weapon = weapon[i], .throwFlag = AP_BOSS_KIT_CERTIFIED[row][1],
		                             .pathDisabled = AP_BOSS_KIT_CERTIFIED[row][2], .juice = AP_BOSS_KIT_CERTIFIED[row][3], .cooldown = AP_BOSS_KIT_COOLDOWN_MIN};
	}
}

static void Track(int track, int points)
{
	game.levelID = track;
	game.level1 = &level;
	level.cnt_restart_points = points;
	level.ptr_restart_points = nodes;
	// Eight units of driving per checkpoint. The first one is a whole lap away.
	for (int i = 0; i < points; i++) { nodes[i].distToFinish = (points - i) * 10; }
}

static void Race(int track, int points, int kind, int garage)
{
	memset(&game, 0, sizeof(game));
	memset(karts, 0, sizeof(karts));
	memset(insts, 0, sizeof(insts));
	memset(threads, 0, sizeof(threads));
	memset(fired, 0, sizeof(fired));
	shots = engines = 0;
	sdata->gGT = &game;
	Track(track, points);
	game.gameMode1 = ADVENTURE_MODE | (kind == AP_XROUTE_BOSS ? ADVENTURE_BOSS : ADVENTURE_CUP);
	game.bossID = garage;
	game.numLaps = 3;
	game.numPlyrCurrGame = 1;
	game.elapsedEventTime = 0x4b00;
	game.elapsedTimeMS = 32;
	const int count = s_ap.hit.rivals ? 1 + s_ap.hit.rivals : kind == AP_XROUTE_BOSS ? 2 : 5;
	game.numBotsNextGame = count - game.numPlyrCurrGame;
	for (int i = 0; i < count; i++)
	{
		game.drivers[i] = game.driversInRaceOrder[i] = &karts[i];
		insts[i].thread = &threads[i];
		karts[i].driverID = karts[i].driverRank = i;
		karts[i].instSelf = &insts[i];
		karts[i].actionsFlagSet = i ? ACTION_BOT : 0;
		karts[i].botData.aiPhysics.speedLinear = 0x4000;
	}
	const ap_xroute route = {.kind = kind, .attempt = 1, .host_level = track, .garage = garage, .physical = 104, .engine_cup = 4};
	s_ap.attached = true;
	s_ap.cup.armed = kind != AP_XROUTE_BOSS;
	s_ap.attempt = s_ap.cup.route = route;
	PickupBots_Init();
}

// One lap by the kart that attacks.
static void Lap(struct Driver *d, int lap)
{
	const int length = nodes[0].distToFinish << 3;
	d->lapIndex = lap;
	for (int left = length; left > 0; left -= 8)
	{
		d->distanceToFinish_curr = left;
		PickupBots_Update();
	}
}

static int Count(int item)
{
	int n = 0;
	for (int i = 0; i < shots && i < (int)len(fired); i++) { n += fired[i] == item; }
	return n;
}

static void TestGarage(void)
{
	const int points = AP_BOSS_VENUE_RESTART_POINTS[ROO_TUBES];
	ctr_boss_encounters = (AP_BossEncounters){.state = AP_BOSS_ENC_VALID, .version = AP_BOSS_ENCOUNTERS_VERSION_2, .opponent = {10, 9, 11, 8}};
	boss.weapons = ADV_BOSS_RIPPER_ROO;
	Race(ROO_TUBES, points, AP_XROUTE_BOSS, 0);
	CTR_TEST_CHECK(!APBossKit_Schedule() && sdata->bossWeaponMeta == retailWeapons[ADV_BOSS_RIPPER_ROO], "no kit keeps the retail weapons");
	CTR_TEST_CHECK_EQ(APBossKit_Losses(4), 4, "retail loss bonus");
	CTR_TEST_CHECK(!AP_BossMineExpiryNow(), "a retail race keeps its mines");
	const int far = 2 * points - 1;
	Race(NATIVE_TRACK_CUSTOM_ID_BASE, far, AP_XROUTE_BOSS, 0);
	const struct MetaDataBOSS *moved = APBossKit_Schedule();
	CTR_TEST_CHECK(moved && sdata->bossWeaponMeta == moved && AP_BossMineExpiryNow(), "retail weapons on another track");
	for (int i = 0; i < 5; ++i)
	{
		CTR_TEST_CHECK(moved[i].trackCheckpoint == 2 * retailWeapons[ADV_BOSS_RIPPER_ROO][i].trackCheckpoint &&
		               moved[i].weaponType == retailWeapons[ADV_BOSS_RIPPER_ROO][i].weaponType, "each at its place in the lap");
	}
	CTR_TEST_CHECK(!moved[5].throwFlag && APBossKit_Losses(4) == 4, "nothing else about them changes");
	Race(NATIVE_TRACK_CUSTOM_ID_BASE, 3, AP_XROUTE_BOSS, 0);
	CTR_TEST_CHECK(APBossKit_Schedule() && !APBossKit_Schedule()[1].throwFlag, "no room for them, no attacks");

	ctr_boss_encounters.composed[0] = 1;
	Kit(ctr_boss_encounters.schedule[0], points, HELD_ITEM_SHIELD, HELD_ITEM_MASK, HELD_ITEM_WARPBALL, HELD_ITEM_MISSILE_1X, HELD_ITEM_TNT);
	Race(ROO_TUBES, points, AP_XROUTE_BOSS, 0);
	CTR_TEST_CHECK(APBossKit_Schedule() && sdata->bossWeaponMeta == APBossKit_Schedule(), "the kit is armed");
	CTR_TEST_CHECK_EQ(APBossKit_Losses(4), 0, "the room turned easing off");
	CTR_TEST_CHECK(AP_BossMineExpiryNow(), "mines expire");
	Lap(&karts[1], 0);
	CTR_TEST_CHECK_EQ(Count(HELD_ITEM_SHIELD), 1, "one shield a lap");
	CTR_TEST_CHECK_EQ(Count(HELD_ITEM_MASK), 1, "one mask a lap");
	CTR_TEST_CHECK_EQ(Count(HELD_ITEM_WARPBALL), 1, "one warp orb at the leader");
	CTR_TEST_CHECK(Count(HELD_ITEM_MISSILE_1X) > 1 && Count(HELD_ITEM_TNT) > 1, "retail weapons repeat");
	CTR_TEST_CHECK_EQ(karts[1].heldItemID, HELD_ITEM_NONE, "nothing stays in hand");
	CTR_TEST_CHECK(karts[1].actionsFlagSet & ACTION_MASK_WEAPON, "the mask is worn");
	CTR_TEST_CHECK(APBossKit_Protects(&karts[1], &karts[0]) && karts[1].instBubbleHold, "the mask takes the hit first");
	maskThread.flags |= THREAD_FLAG_DEAD;
	PickupBots_Update();
	CTR_TEST_CHECK(!(karts[1].actionsFlagSet & ACTION_MASK_WEAPON), "the mask is gone");
	CTR_TEST_CHECK(APBossKit_Protects(&karts[1], &karts[0]) && !karts[1].instBubbleHold && (shield.flags & SHIELD_FLAG_POP_ON_DAMAGE), "the shield pops");
	CTR_TEST_CHECK(APBossKit_Protects(&karts[1], &karts[0]), "a moment without damage");
	for (int i = 0; i < 0x2a0 / 32; i++) { PickupBots_Update(); }
	CTR_TEST_CHECK(!APBossKit_Protects(&karts[1], &karts[0]) && !APBossKit_Protects(&karts[0], &karts[0]), "then hits land");
	shots = 0;
	Lap(&karts[1], 1);
	CTR_TEST_CHECK_EQ(Count(HELD_ITEM_SHIELD), 1, "a new shield on the next lap");
	game.gameMode1 |= END_OF_RACE;
	PickupBots_Update();
	CTR_TEST_CHECK(!karts[1].instBubbleHold && !mask.duration, "all of it ends with the race");

	// The same kit on another venue keeps its places in the lap, or attacks with nothing.
	Race(ROO_TUBES, points / 2, AP_XROUTE_BOSS, 0);
	CTR_TEST_CHECK(APBossKit_Schedule()[4].trackCheckpoint < points / 2 && APBossKit_Schedule()[4].weaponType == HELD_ITEM_TNT, "remapped");
	Race(ROO_TUBES, 3, AP_XROUTE_BOSS, 0);
	Lap(&karts[1], 0);
	CTR_TEST_CHECK(APBossKit_Schedule() && !shots, "a layout without room for it");
	routeLive = false;
	Race(ROO_TUBES, points, AP_XROUTE_BOSS, 0);
	CTR_TEST_CHECK(!APBossKit_Schedule(), "another room's race");
	routeLive = true;
}

static void TestTarget(void)
{
	Race(ROO_TUBES, AP_BOSS_VENUE_RESTART_POINTS[ROO_TUBES], AP_XROUTE_BOSS, 0);
	struct MetaDataBOSS missile = {.weaponType = HELD_ITEM_MISSILE_1X}, tnt = {.weaponType = HELD_ITEM_TNT};
	APBossKit_Shot(&karts[1], &missile);
	CTR_TEST_CHECK(APBossKit_Target(&karts[1]) == &karts[0] && !APBossKit_Target(&karts[2]), "an added missile finds the player");
	karts[0].invisibleTimer = 1;
	CTR_TEST_CHECK(!APBossKit_Target(&karts[1]), "not an invisible one");
	karts[0].invisibleTimer = 0;
	APBossKit_Shot(&karts[1], &tnt);
	CTR_TEST_CHECK(!APBossKit_Target(&karts[1]), "TNT has no target");
	APBossKit_Shot(NULL, NULL);
	CTR_TEST_CHECK(!APBossKit_Target(&karts[1]), "between shots");
	boss.weapons = ADV_BOSS_PINSTRIPE;
	struct MetaDataBOSS bomb = {.weaponType = HELD_ITEM_BOMB_1X};
	APBossKit_Shot(&karts[1], &bomb);
	CTR_TEST_CHECK(!APBossKit_Target(&karts[1]), "Pinstripe's own bombs keep the retail aim");
	APBossKit_Shot(NULL, NULL);
}

static void TestOxide(void)
{
	boss.weapons = ADV_BOSS_NITROS_OXIDE;
	ctr_boss_encounters.finalPresent = 1;
	ctr_boss_encounters.finalOpponent = NITROS_OXIDE;
	Race(OXIDE_STATION, 128, AP_XROUTE_BOSS, AP_XROUTE_OXIDE);
	CTR_TEST_CHECK(!APBossKit_Schedule() && !AP_BossMineExpiryNow(), "retail Oxide");
	Race(OXIDE_STATION, 128, AP_XROUTE_BOSS, AP_XROUTE_OXIDE);
	game.levelID = s_ap.attempt.host_level = 70;
	PickupBots_Init();
	CTR_TEST_CHECK(!APBossKit_Schedule() && AP_BossMineExpiryNow(), "Oxide on another track");
	ctr_boss_encounters.finalComposed = 1;
	for (int i = 0; i < AP_BOSS_FINAL_SEGMENTS; i++)
	{
		ctr_boss_encounters.finalSchedule[i] = (AP_BossKitSegment){.checkpoint = AP_BOSS_OXIDE_CHECKPOINTS[i], .weapon = HELD_ITEM_SUPER_ENGINE,
		                                                           .throwFlag = 3, .pathDisabled = 1, .cooldown = AP_BOSS_KIT_COOLDOWN_MIN};
	}
	Race(OXIDE_STATION, 200, AP_XROUTE_BOSS, AP_XROUTE_OXIDE);
	CTR_TEST_CHECK_EQ(APBossKit_Schedule()[12].trackCheckpoint, 0x7f, "Oxide Station keeps his own checkpoints");
	game.levelID = s_ap.attempt.host_level = 70;
	game.bossID = ADV_BOSS_ID_OXIDE_FINAL;
	PickupBots_Init();
	CTR_TEST_CHECK_EQ(APBossKit_Schedule()[12].trackCheckpoint, 199, "stretched over another track");
	Lap(&karts[1], 0);
	CTR_TEST_CHECK(shots >= 1 && Count(HELD_ITEM_SUPER_ENGINE) == shots && engines, "his super engine");
	CTR_TEST_CHECK_EQ(APBossKit_Losses(2), 2, "his loss bonus stays");
}

static void TestCupLeg(void)
{
	const int points = AP_BOSS_VENUE_RESTART_POINTS[TIGER_TEMPLE];
	ctr_boss_encounters.gauntletOn = ctr_boss_encounters.gauntletComposed[0] = 1;
	ctr_boss_encounters.gauntletTrack[0] = TIGER_TEMPLE;
	ctr_boss_encounters.gauntletAttacker[0] = PINSTRIPE;
	Kit(ctr_boss_encounters.gauntletSchedule[0], points, HELD_ITEM_POTION, HELD_ITEM_CLOCK, HELD_ITEM_POTION, HELD_ITEM_NONE, HELD_ITEM_POTION);
	data.characterIDs[0] = CRASH_BANDICOOT;
	data.characterIDs[3] = PINSTRIPE;
	Race(TIGER_TEMPLE, points, AP_XROUTE_CUP_LEG, -1);
	CTR_TEST_CHECK(APBossKit_Attacker() == &karts[3], "the drawn racer attacks");
	sdata->bossPathRequestTimer = 0;
	Lap(&karts[3], 0);
	CTR_TEST_CHECK(Count(HELD_ITEM_CLOCK) == 1 && Count(HELD_ITEM_POTION) >= 3, "like a boss");
	CTR_TEST_CHECK(!sdata->bossPathRequestTimer && !(karts[3].botData.botFlags & BOT_FLAG_BOSS_PATH_REQUESTED), "in its own lane");
	CTR_TEST_CHECK(karts[3].botData.weaponCooldown, "without its usual weapons");
	game.drivers[3] = game.drivers[4] = NULL;
	game.numBotsNextGame = 2;
	CTR_TEST_CHECK(!APBossKit_Attacker(), "an absent attacker does not lend a different bot its weapons");
	data.characterIDs[0] = PINSTRIPE;
	data.characterIDs[3] = CRASH_BANDICOOT;
	CTR_TEST_CHECK(APBossKit_Attacker() == &karts[1], "the player is the drawn racer");
	purple.gem_cup = 103;
	Race(TIGER_TEMPLE, points, AP_XROUTE_CUP_LEG, -1);
	CTR_TEST_CHECK(!APBossKit_Attacker(), "no other cup has attackers");
	purple.gem_cup = 104;
}

// Five rivals share one schedule. Every shot passes the turn on, a rival who cannot
// attack is skipped, and the player's own racer has a stand-in who never attacks.
static void TestRivals(void)
{
	static const int lineup[5] = {NITROS_OXIDE, RIPPER_ROO, PAPU_PAPU, KOMODO_JOE, PINSTRIPE};
	memcpy(ctr_cfg.oxide_final_venue.chaos_lineup, lineup, sizeof(lineup));
	boss.weapons = ADV_BOSS_NITROS_OXIDE;
	for (int i = 0; i < AP_BOSS_FINAL_SEGMENTS; i++)
	{
		ctr_boss_encounters.finalSchedule[i].weapon = HELD_ITEM_TNT;
		ctr_boss_encounters.finalSchedule[i].pathDisabled = 0;
	}
	for (int standIn = 0; standIn < 2; standIn++)
	{
		data.characterIDs[0] = standIn ? NITROS_OXIDE : CRASH_BANDICOOT;
		for (int i = 0; i < 5; i++) { data.characterIDs[i + 1] = lineup[i]; }
		if (standIn) { data.characterIDs[1] = CRASH_BANDICOOT; }
		s_ap.hit.rivals = 5;
		Race(OXIDE_STATION, 128, AP_XROUTE_BOSS, AP_XROUTE_OXIDE);
		game.bossID = ADV_BOSS_ID_OXIDE_FINAL;
		CTR_TEST_CHECK(APBossKit_FiveRivals() && APBossKit_Pace(&karts[3]) == &karts[1 + standIn], "one kart sets the pace");
		karts[4].clockReceive = 1;
		sdata->bossPathRequestTimer = 0;
		Lap(&karts[1 + standIn], 0);
		int by[6] = {0};
		for (int i = 0; i < shots && i < (int)len(fired); i++) { by[firedBy[i]]++; }
		CTR_TEST_CHECK(shots > 6 && by[2] && by[3] && by[5] && !by[4] && !by[0], "they take turns, the frozen one is skipped");
		CTR_TEST_CHECK(standIn ? !by[1] : by[1] > 0, "a stand-in never attacks");
		CTR_TEST_CHECK(abs(by[2] - by[3]) <= 2 && abs(by[3] - by[5]) <= 2, "fair turns");
		CTR_TEST_CHECK(!sdata->bossPathRequestTimer, "in their own lanes");

		// Model admission can succeed before a later bot fails to spawn.
		for (int live = 4; live >= 0; --live)
		{
			game.numBotsNextGame = live;
			game.drivers[live + 1] = NULL;
			PickupBots_Init();
			CTR_TEST_CHECK_EQ(APBossKit_Rivals(), live, "only spawned rivals take part");
			CTR_TEST_CHECK(!APBossKit_FiveRivals(), "the full field did not spawn");
			CTR_TEST_CHECK_EQ(AP_ChaosFinalNow(), live > 0, "survivors retain their shared schedule");
			CTR_TEST_CHECK(!APBossKit_Allies(&karts[1], &karts[2]), "a short shared field never becomes a pair");
			if (live == 2)
			{
				shots = 0;
				Lap(&karts[1 + standIn], 0);
				CTR_TEST_CHECK(shots > 0, "the remaining rivals still fire");
				for (int j = 0; j < shots && j < (int)len(firedBy); ++j)
				{
					CTR_TEST_CHECK(firedBy[j] >= 1 + standIn && firedBy[j] <= live, "only a live, drawn rival fires");
				}
			}
			int lineupNow[AP_ROSTER_CHAOS_RIVALS];
			if (AP_ChaosFinalLineup(lineupNow))
			{
				for (int i = live; i < AP_ROSTER_CHAOS_RIVALS; ++i)
				{
					CTR_TEST_CHECK_EQ(lineupNow[i], -1, "unspawned seats cannot pace or attack");
				}
			}
		}
		CTR_TEST_CHECK_EQ(s_ap.hit.rivals, 5, "a retry can spawn the original five");
	}
	s_ap.hit.rivals = 0;
	CTR_TEST_CHECK(!APBossKit_FiveRivals() && APBossKit_Pace(&karts[3]) == &karts[3], "one rival otherwise");
}

// Two rivals carry weapons of their own. The better placed one has the shot, they
// share one cooldown, spare each other and keep out of each other's lane.
static void TestPair(void)
{
	boss.weapons = ADV_BOSS_NITROS_OXIDE;
	for (int i = 0; i < AP_BOSS_FINAL_SEGMENTS; i++)
	{
		const AP_BossKitSegment row = {.checkpoint = AP_BOSS_OXIDE_CHECKPOINTS[i], .throwFlag = 3, .pathDisabled = 0, .cooldown = AP_BOSS_KIT_COOLDOWN_MIN};
		ctr_boss_encounters.finalKit[0][i] = ctr_boss_encounters.finalKit[1][i] = row;
		ctr_boss_encounters.finalKit[0][i].weapon = HELD_ITEM_TNT;
		ctr_boss_encounters.finalKit[1][i].weapon = i % 2 ? HELD_ITEM_MISSILE_1X : HELD_ITEM_TNT;
		ctr_boss_encounters.finalKit[1][i].pathDisabled = i % 2;
	}
	ctr_boss_encounters.finalKitOn[0] = ctr_boss_encounters.finalKitOn[1] = 1;
	for (int state = AP_BOSS_ENC_RETAIL; state <= AP_BOSS_ENC_VALID; state += AP_BOSS_ENC_VALID - AP_BOSS_ENC_RETAIL)
	{
		ctr_boss_encounters.state = state;
		data.characterIDs[1] = NITROS_OXIDE;
		data.characterIDs[2] = POLAR;
		s_ap.hit.rivals = 2;
		Race(OXIDE_STATION, 128, AP_XROUTE_BOSS, AP_XROUTE_OXIDE);
		game.bossID = ADV_BOSS_ID_OXIDE_FINAL;
		s_ap.attempt.route_code = AP_BOSS_VENUE_LOCATION_BASE + 5;
		PickupBots_Init();
		CTR_TEST_CHECK(APBossKit_Rivals() == 2 && !APBossKit_FiveRivals() && s_lanes[1].section, "a pair with two kits");
		const int length = nodes[0].distToFinish << 3;
		int by[3] = {0}, mines = 0, together = 0;
		karts[1].botData.botPath = 1;
		karts[2].botData.botPath = 2;
		for (int left = length - 400; left > 400; left -= 8)
		{
			// Half of the lap both lead, then both chase.
			const int side = left > length / 2 ? -1 : 1;
			game.drivers[0]->distanceToFinish_curr = left;
			karts[1].distanceToFinish_curr = left + side * 100;
			karts[2].distanceToFinish_curr = left + side * 200;
			const int before = shots;
			PickupBots_Update();
			for (int i = before; i < shots; i++)
			{
				by[firedBy[i % len(fired)]]++;
				mines += fired[i % len(fired)] == HELD_ITEM_TNT && side > 0;
			}
			if (shots > before + 1) { together++; }
			if (side < 0 && shots > before) { CTR_TEST_CHECK(!APBossKit_AimsAhead(&karts[1], &karts[0]), "from the front he shoots back"); }
			if (side > 0) { CTR_TEST_CHECK(APBossKit_AimsAhead(&karts[2], &karts[0]), "from behind he shoots ahead"); }
			for (int i = 1; i < 3; i++)
			{
				if (karts[i].botData.botFlags & BOT_FLAG_BOSS_PATH_REQUESTED)
				{
					CTR_TEST_CHECK(karts[i].botData.desiredPath_BossOnly != karts[3 - i].botData.botPath, "never into his ally's lane");
					karts[i].botData.botPath = karts[i].botData.desiredPath_BossOnly;
					karts[i].botData.botFlags &= ~BOT_FLAG_BOSS_PATH_REQUESTED;
				}
			}
		}
		CTR_TEST_CHECK(by[1] > 2 && by[2] > 2 && !by[0], "both attack");
		CTR_TEST_CHECK(!mines && !together, "no mine behind the player, one shot at a time");
		CTR_TEST_CHECK(s_lane == &s_lanes[0], "the lead's state is back");
		CTR_TEST_CHECK(APBossKit_Protects(&karts[2], &karts[1]) && APBossKit_Protects(&karts[1], &karts[2]), "allies spare each other");
		CTR_TEST_CHECK(!APBossKit_Protects(&karts[1], &karts[0]) && !APBossKit_Protects(&karts[2], NULL), "the player hits both");
		CTR_TEST_CHECK(APBossKit_Allies(&karts[1], &karts[2]) && !APBossKit_Allies(&karts[0], &karts[1]) && !APBossKit_Allies(&karts[1], &karts[1]), "allies");
		bosses.final.rival_count = 2;
		bosses.final.hidden[1] = 1;
		wonBits &= ~AP_BOSS_WON_FINAL_SEEN;
		game.numBotsNextGame = 1;
		game.drivers[2] = NULL;
		PickupBots_Init();
		CTR_TEST_CHECK(!(wonBits & AP_BOSS_WON_FINAL_SEEN), "a missing surprise rival stays hidden");
		CTR_TEST_CHECK_EQ(APBossKit_Rivals(), 1, "a failed second spawn leaves one opponent");
		CTR_TEST_CHECK(!s_lanes[1].section && !APBossKit_AimsAhead(&karts[2], &karts[0]), "no second attack schedule");
		game.drivers[2] = &karts[2];
		game.numBotsNextGame = 2;
		PickupBots_Init();
		CTR_TEST_CHECK(APBossKit_Rivals() == 2 && s_lanes[1].section, "both schedules return on retry");
		CTR_TEST_CHECK(wonBits & AP_BOSS_WON_FINAL_SEEN, "the surprise appears when the rival spawns");
		bosses.final = (ctr_content_final){0};
		wonBits &= ~AP_BOSS_WON_FINAL_SEEN;
	}
	s_ap.hit.rivals = 0;
	ctr_boss_encounters.finalKitOn[0] = ctr_boss_encounters.finalKitOn[1] = 0;
	const int ready[2] = {1, 1}, late[2] = {0, 1}, close[2] = {50, 200}, behind[2] = {-50, 200};
	const int mines[2] = {HELD_ITEM_TNT, HELD_ITEM_POTION}, none[2] = {BOSS_WEAPON_NONE, BOSS_WEAPON_NONE};
	CTR_TEST_CHECK(AP_FinalPairShooter(ready, close, mines) == 0 && AP_FinalPairShooter(late, close, mines) == 1, "the closest one who can");
	CTR_TEST_CHECK(AP_FinalPairShooter(ready, behind, mines) == 1 && AP_FinalPairShooter(ready, close, none) == -1, "a mine needs the lead");
}

// A mine half a lap behind its boss goes away. One dropped by anyone else stays.
static void TestMines(void)
{
	static struct WeaponSlot231 *slot = &D231.minePoolItem[3];
	struct MineWeapon mine = {.weaponSlot231 = slot, .instParent = &insts[1]};
	struct Instance inst = {0};
	const SVec3 backward = {.x = -4096};
	enum { LENGTH = 8000 };
	for (int shooter = 0; shooter < 2; shooter++)
	{
		Race(ROO_TUBES, AP_BOSS_VENUE_RESTART_POINTS[ROO_TUBES], AP_XROUTE_BOSS, 0);
		APBossMines_Reset();
		slot->mineWeapon = &mine;
		slot->item.next = NULL;
		D231.minePoolTaken.first = &slot->item;
		mine.weaponSlot231 = slot;
		mine.boolDestroyed = 0;
		int gone = -1;
		for (int at = 0; at < LENGTH && gone < 0; at += 100)
		{
			karts[1].posCurr.x = at << 8;
			APBossMines_Progress(&karts[1], (LENGTH - at) % LENGTH, LENGTH, at / 1000, &backward);
			if (at == 1000)
			{
				inst.matrix.t[0] = at;
				if (shooter) { APBossKit_Shot(&karts[1], &(struct MetaDataBOSS){.weaponType = HELD_ITEM_TNT}); }
				APBossMines_Dropped(&mine, &inst);
				APBossKit_Shot(NULL, NULL);
			}
			if (mine.boolDestroyed) { gone = at; }
		}
		CTR_TEST_CHECK_EQ(gone, shooter ? 5000 : -1, "distance");
	}
}

void RB_MinePool_Remove(struct MineWeapon *mine)
{
	APBossMines_Removed(mine);
	mine->boolDestroyed = 1;
	mine->weaponSlot231 = NULL;
	D231.minePoolTaken.first = NULL;
}

int main(void)
{
	for (int b = 0; b < 5; b++)
	{
		data.bossWeaponMetaPtr[b] = retailWeapons[b];
		for (int i = 0; i < 5; i++)
		{
			retailWeapons[b][i] = (struct MetaDataBOSS){.trackCheckpoint = i * 10, .throwFlag = 3, .weaponCooldown = 20,
			                                            .weaponType = b == ADV_BOSS_PINSTRIPE ? HELD_ITEM_BOMB_1X : HELD_ITEM_TNT};
		}
	}
	TestGarage();
	TestTarget();
	TestOxide();
	TestRivals();
	TestPair();
	TestCupLeg();
	TestMines();
	return CtrTest_Summary();
}
