// Standalone hosted bridge test. The protocol case also runs against real AP.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>
#include "kart_library_fixture.c"

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
AP_WinLogic ctr_win_logic;
AP_BossEncounters ctr_boss_encounters;
static struct GameTracker game;
static struct Driver human, rival;
static struct Thread thread;
static struct Instance instance;
static ctr_content_pad pad;
static bool current = true;
static long long sentCode, confirmed;
static unsigned customChecked;
static unsigned locationsRevision;
static ctr_content_hidden hidden;
static int64_t routed[4];
static bool trackWon, garageWon;
static int sends;

const ctr_hit_encounters *ap_seedcfg_hit_encounters(void) { return ctr_cfg.hit.enabled ? &ctr_cfg.hit : NULL; }
unsigned ap_net_boss_won_bits(void) { return 0; }
unsigned ap_net_locations_revision(void) { return locationsRevision; }
int ap_net_is_connected(void) { return 1; }
int ap_net_doors_ready(void) { return 1; }
int ap_net_discovered(int id) { (void)id; return 0; }
const ctr_content_hidden *ap_content_plan_hidden(void) { return &hidden; }
int ap_content_plan_active(void) { return 1; }
uint64_t ap_content_plan_epoch(void) { return 1; }
const int64_t *ap_content_plan_tracker_locations(int node, int *count)
{
	*count = node == 3 ? len(routed) : 0;
	return *count ? routed : NULL;
}
const char *ap_content_plan_check_title(int64_t id)
{
	return id == routed[1] ? "Hit Reserved Racer" : "Hit Crash Bandicoot";
}
const ctr_tracker_route *ap_content_plan_routes(int64_t code, int *count)
{
	(void)code;
	*count = 0;
	return NULL;
}
static ctr_content_bosses bosses;
const ctr_content_bosses *ap_content_plan_bosses(void) { return &bosses; }
const ctr_content_pad *ap_content_plan_pad(int physical) { return physical == 3 ? &pad : NULL; }
int ap_xroute_is_live(ap_xroute_session *session, const ap_xroute *route)
{
	return current && session == &s_ap.session && route->attempt == 1;
}
int ap_net_location_checked(long long code)
{
	return (trackWon && code == 35011003) || (garageWon && code == 35011101) || code == confirmed ||
	       (code >= 35150000 && ((customChecked >> ((code - 35150000) / 16)) & 1));
}
int ap_net_location_exists(long long code) { return (code >= 35025000 && code < 35025016) || (code >= 35150000 && code < 35150000 + 16 * 5); }

// Five racers of the room: three playable, two only rivals. Two have N. Oxide's base.
static const int customBase[] = {NITROS_OXIDE, POLAR, TINY_TIGER, NITROS_OXIDE, RIPPER_ROO};
enum { CUSTOMS = 5 };
static unsigned joined;
static int playerRacer = -1;
static struct ctr_custom_racer customRacers[CUSTOMS];
int ArchipelagoKart_Racer(void) { return playerRacer < 0 ? data.characterIDs[0] : playerRacer; }
const char *ArchipelagoKart_RacerName(int racer) { return racer == AP_CUSTOM_RACER_FIRST + 3 ? "CUSTOM RIVAL" : "OTHER"; }
const struct ctr_custom_racer *ArchipelagoKart_Custom(int racer)
{
	const int index = racer - AP_CUSTOM_RACER_FIRST;
	return (unsigned)index < CUSTOMS ? &customRacers[index] : NULL;
}
int ArchipelagoKart_EngineRacer(int racer) { return racer < AP_CUSTOM_RACER_FIRST ? racer : customBase[racer - AP_CUSTOM_RACER_FIRST]; }
bool ArchipelagoKart_RivalJoined(int racer) { return (joined >> (racer - AP_CUSTOM_RACER_FIRST)) & 1; }
static int SeatedRacer(int driver)
{
	if (!CustomCharacter_IsSelected(driver)) { return 0; }
	for (int i = 0; i < CUSTOMS; ++i)
	{
		if (!strcmp(sdata->customCharacters[driver].identity, customRacers[i].id)) { return AP_CUSTOM_RACER_FIRST + i; }
	}
	return -1;
}
void ap_net_send_location(long long code) { sentCode = code; sends++; }
// No scout here, so a sent check has no recipient to announce.
int ap_net_self_slot(void) { return 1; }
int ap_net_player_is_ctr(int player) { (void)player; return 0; }
int ap_net_scout_text(long long code, char *item, int n, char *owner, int m) { (void)code; (void)item; (void)n; (void)owner; (void)m; return 0; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags) { (void)code; (void)item; (void)player; (void)flags; return 0; }

static void Setup(void)
{
	data.MetaDataCharacters[NITROS_OXIDE].name_Debug = "oxide";
	data.MetaDataCharacters[POLAR].name_Debug = "polar";
	data.MetaDataCharacters[TINY_TIGER].name_Debug = "tiny";
	data.MetaDataCharacters[RIPPER_ROO].name_Debug = "roo";
	s_apSkinCount = CUSTOMS;
	for (int i = 0; i < CUSTOMS; ++i)
	{
		customRacers[i].base = customBase[i];
		snprintf(customRacers[i].id, sizeof(customRacers[i].id), "rival-%d", i);
		snprintf(s_apSkins[i].identity, sizeof(s_apSkins[i].identity), "rival-%d", i);
		strcpy(s_apSkins[i].base, CustomCharacter_RetailName(customBase[i]));
	}
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.levelID = 5;
	game.numPlyrCurrGame = 1;
	game.gameMode1 = ADVENTURE_MODE;
	game.drivers[0] = &human;
	game.drivers[1] = &rival;
	rival.driverID = 1;
	rival.actionsFlagSet = ACTION_BOT;
	rival.instSelf = &instance;
	instance.thread = &thread;
	thread.modelIndex = DYNAMIC_PLAYER;
	s_ap.attached = s_ap.ready = true;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_TROPHY,
	                           .host_level = 5, .physical = 3, .garage = -1};
	pad.occupied = 1;
	pad.retail_id = 5;
	ctr_hit_encounters *hit = &ctr_cfg.hit;
	hit->enabled = hit->valid = true;
	for (int i = 0; i < CTR_CFG_HIT_CHARACTER_COUNT; i++)
	{
		hit->tracks[5].ids[i] = i;
		hit->cups[4].ids[i] = i;
		hit->locations[i] = 35025000 + i;
	}
	memcpy(hit->boss_identity, AP_HIT_BOSS_RETAIL_IDENTITY, sizeof(hit->boss_identity));
	hit->boss_identity[1] = PURA;
}

// A new field. Returns the room's racers in it and checks the seating rules.
#include <game/LOAD/LOAD_AdventureRoster.h>

int AdventureSession_Opponents(struct CharacterReference *out, int capacity)
{
	return HostOpponents(out, capacity);
}

static int LoadTestGrid(void)
{
	const int count = LOAD_AdventureRoster(game.numPlyrCurrGame);
	// The loader also preserves the garage's boss slot on unmanaged fields.
	const int keep = game.numPlyrCurrGame + ((game.gameMode1 & ADVENTURE_BOSS) != 0);
	LOAD_RosterFinalize(keep, count);
	game.numBotsNextGame = count ? count - game.numPlyrCurrGame : keep - game.numPlyrCurrGame;
	return count;
}

static unsigned DrawCustoms(int karts, int most)
{
	s_ap.hit.field.count = 0;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), karts, "a full field with custom racers");
	unsigned bases = 1u << ArchipelagoKart_EngineRacer(ArchipelagoKart_Racer()), customs = 0;
	int count = 0;
	for (int i = 1; i < karts; i++)
	{
		const unsigned bit = 1u << data.characterIDs[i];
		CTR_TEST_CHECK(!(bases & bit), "one racer per base");
		bases |= bit;
		if (!SeatedRacer(i)) { continue; }
		customs |= 1u << (SeatedRacer(i) - AP_CUSTOM_RACER_FIRST);
		count++;
	}
	CTR_TEST_CHECK(count <= most, "original racers keep most seats");
	return customs;
}

static long long HitSlot(int slot)
{
	rival.driverID = slot;
	if ((unsigned)slot < len(game.drivers)) { game.drivers[slot] = &rival; }
	sentCode = 0;
	ArchipelagoSession_Hit(&rival, 2, &human, 0);
	return sentCode;
}

// A larger grid keeps the usual field and appends racers who have joined.
static void TestLargeGrid(void)
{
	static const int turns[] = {9, 12, 16};
	memset(&ctr_boss_encounters, 0, sizeof(ctr_boss_encounters));
	memset(&s_ap.cup, 0, sizeof(s_ap.cup));
	memcpy(ctr_cfg.hit.boss_identity, AP_HIT_BOSS_RETAIL_IDENTITY, sizeof(ctr_cfg.hit.boss_identity));
	game.gameMode1 = ADVENTURE_MODE;
	game.bossID = 0;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_TROPHY,
	                           .host_level = game.levelID, .physical = 3, .garage = -1};
	pad.cup = pad.gem_cup = 0;
	data.characterIDs[0] = CRASH_BANDICOOT;
	playerRacer = -1;
	ctr_cfg.custom_racer_count = ctr_cfg.custom_rival_count = 0;
	ctr_cfg.surprise_racers = 0;
	joined = customChecked = 0;
	confirmed = 0;
	ctr_hit_trigger triggers[CTR_CFG_HIT_TRIGGER_COUNT];
	memcpy(triggers, ctr_cfg.hit.triggers, sizeof(triggers));
	for (int i = 0; i < CTR_CFG_HIT_TRIGGER_COUNT; i++) { ctr_cfg.hit.triggers[i] = (ctr_hit_trigger){.count = 1, .any_of = {35011003}}; }
	for (int hits = 0; hits < 2; hits++)
	{
		ctr_cfg.hit.enabled = hits;
		for (int won = 0; won < 2; won++)
		{
			trackWon = garageWon = won;
			for (int turn = 0; turn < (int)len(turns); turn++)
			{
				ap_hit_cursors before[len(s_ap.hit.cursors)];
				memcpy(before, s_ap.hit.cursors, sizeof(before));
				pad.karts = 0;
				s_ap.hit.field.count = 0;
				const int usual = LoadTestGrid();
				s16 first[8];
				memcpy(first, data.characterIDs, sizeof(first));
				memcpy(s_ap.hit.cursors, before, sizeof(before));
				pad.karts = turns[turn];
				s_ap.hit.field.count = 0;
				const int karts = LoadTestGrid();
				CTR_TEST_CHECK(karts > 0 && karts <= pad.karts, "no more karts than the room says");
				if (usual) { CTR_TEST_CHECK(karts >= usual && !memcmp(first, data.characterIDs, sizeof(first)), "the usual field stays"); }
				unsigned seen = 0;
				for (int i = 0; i < karts; i++)
				{
					CTR_TEST_CHECK(!(seen & (1u << data.characterIDs[i])), "nobody twice");
					seen |= 1u << data.characterIDs[i];
				}
				if (!won) { CTR_TEST_CHECK(!(seen & 1u << RIPPER_ROO), "a boss waits for his garage race"); }
				s16 kept[RACE_FIELD_CONFIG_MAX_RACERS];
				memcpy(kept, data.characterIDs, sizeof(kept));
				CTR_TEST_CHECK(LoadTestGrid() == karts && !memcmp(kept, data.characterIDs, sizeof(kept)), "a retry keeps the grid");
				if (hits && karts > 8)
				{
					s_ap.hit.sent = 0;
					CTR_TEST_CHECK_EQ(HitSlot(karts - 1), 35025000 + data.characterIDs[karts - 1], "the last kart pays its Hit check");
					CTR_TEST_CHECK_EQ(HitSlot(karts), 0, "nobody behind it");
				}
			}
		}
	}
	memcpy(ctr_cfg.hit.triggers, triggers, sizeof(triggers));
	// With everybody joined the largest grid is full, and custom racers take at most half.
	trackWon = garageWon = true;
	pad.karts = 9;
	s_ap.hit.field.count = 0;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 9, "nine karts");
	ctr_cfg.custom_racer_count = 3;
	ctr_cfg.custom_rival_count = 2;
	for (int i = 0; i < CUSTOMS; i++)
	{
		ctr_cfg.custom_racer_item[i] = 35150000 + 16 * i;
		ctr_cfg.custom_racer_base[i] = customBase[i];
	}
	joined = 31;
	memset(s_ap.hit.customSent, 0, sizeof(s_ap.hit.customSent));
	pad.karts = 16;
	unsigned met = 0;
	for (int draw = 0; draw < CUSTOMS; draw++)
	{
		s_ap.hit.field.count = 0;
		const int karts = LoadTestGrid();
		CTR_TEST_CHECK(karts >= 14 && karts <= 16, "a large grid");
		unsigned bases = 0;
		for (int i = 0; i < karts; i++)
		{
			CTR_TEST_CHECK(!(bases & (1u << data.characterIDs[i])), "one racer per base");
			bases |= 1u << data.characterIDs[i];
			if (i && SeatedRacer(i)) { met |= 1u << (SeatedRacer(i) - AP_CUSTOM_RACER_FIRST); }
		}
		s_ap.hit.sent = 0;
		for (int i = 1; i < karts; i++)
		{
			if (!SeatedRacer(i)) { continue; }
			s_ap.hit.customSent[SeatedRacer(i) - AP_CUSTOM_RACER_FIRST] = false;
			CTR_TEST_CHECK_EQ(HitSlot(i), ctr_cfg.custom_racer_item[SeatedRacer(i) - AP_CUSTOM_RACER_FIRST], "a custom racer pays his own");
		}
	}
	CTR_TEST_CHECK_EQ(met, 31, "every custom racer comes up");
	pad.karts = 0;
	game.drivers[1] = &rival;
	rival.driverID = 1;
}

static void TestHitList(void)
{
	const ctr_tracker_route routes[] = {{.node = 3}, {.node = 101, .leg = 1}, {.node = 101, .leg = 3}, {.node = 1001}};
	CTR_TEST_CHECK(TrackerRouteIndex(routes, len(routes), 101, 0) == 1, "a cup opens at its first eligible leg");
	CTR_TEST_CHECK(TrackerRouteIndex(routes, len(routes), 101, 1) == 2, "Right visits the next eligible leg");
	CTR_TEST_CHECK(TrackerRouteIndex(routes, len(routes), 101, -1) == 0, "Left reaches the preceding pad");
	CTR_TEST_CHECK(TrackerRouteIndex(routes, len(routes), 1001, 1) == 0, "a garage cycles back to the first pad");
	CTR_TEST_CHECK(TrackerRouteIndex(routes, len(routes), -1, 0) == 0, "non-Hit lists retain their original route order");
	pad.hub = N_SANITY_BEACH;
	routed[0] = 35011003;
	routed[1] = ctr_cfg.custom_racer_item[3];
	routed[2] = AP_ItemsanityLocationCode(0, 0);
	routed[3] = ctr_cfg.hit.locations[0];
	customRacers[3].rival_only = true;
	CTR_TEST_CHECK(APHub_LocalIndex(1, 3, 0) == 0 && APHub_LocalIndex(1, 3, 1) == -1, "both shared families leave the local list");
	CTR_TEST_CHECK(APHub_HitIndex(1, 3, 0) == 1 && APHub_HitIndex(1, 3, 1) == 3 && APHub_HitIndex(1, 3, 2) == -1,
	               "the submenu uses only this pad's routed Hit locations in plan order");
	CTR_TEST_CHECK(!APHub_HitLabel(1, 3, 2) && !APHub_HitLabel(1, 3, 4), "weapon and invalid rows are not Hit targets");
	CTR_TEST_CHECK(!strcmp(APHub_HitLabel(1, 3, 1), "HIT RIVAL 1"), "the locked rival is numbered without revealing its name");
	CTR_TEST_CHECK(!strcmp(APHub_HitLabel(1, 3, 3), "Hit Crash Bandicoot"), "retail uses the original check name");
	hidden.pad[3] = 1;
	CTR_TEST_CHECK(!strcmp(APHub_HitLabel(1, 3, 3), "HIDDEN CHECK"), "a hidden route keeps its mask");
	hidden.pad[3] = 0;
	customChecked = 1u << 3;
	++locationsRevision;
	CTR_TEST_CHECK(APHub_HitIndex(1, 3, 0) == 3 && APHub_HitIndex(1, 3, 1) == 1, "confirmed hits move behind unfinished hits");
	customChecked = 0;
	++locationsRevision;
	CTR_TEST_CHECK(APHub_HitIndex(1, 3, 0) == 1, "a revision refreshes ordering");
}

static void TestCustoms(void)
{
	memset(&ctr_boss_encounters, 0, sizeof(ctr_boss_encounters));
	memset(&s_ap.cup, 0, sizeof(s_ap.cup));
	memcpy(ctr_cfg.hit.boss_identity, AP_HIT_BOSS_RETAIL_IDENTITY, sizeof(ctr_cfg.hit.boss_identity));
	game.gameMode1 = ADVENTURE_MODE;
	game.bossID = 0;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_TROPHY,
	                           .host_level = game.levelID, .physical = 3, .garage = -1};
	pad.cup = pad.gem_cup = 0;
	confirmed = 0;
	s_ap.hit.sent = 0;
	data.characterIDs[0] = CRASH_BANDICOOT;
	ctr_cfg.custom_racer_count = 3;
	ctr_cfg.custom_rival_count = 2;
	for (int i = 0; i < CUSTOMS; i++)
	{
		ctr_cfg.custom_racer_item[i] = 35150000 + 16 * i;
		ctr_cfg.custom_racer_base[i] = customBase[i];
	}
	CTR_TEST_CHECK_EQ(DrawCustoms(8, 0), 0, "nobody races before he has joined");
	TestHitList();
	char name[48], status[32], detail[96];
	const int id = AP_CUSTOM_RACER_FIRST + 3;
	TrackerRivalRow(id, 0, name, sizeof(name), status, sizeof(status), detail, sizeof(detail));
	CTR_TEST_CHECK(!strcmp(name, "RIVAL 1") && !strcmp(status, "LOCKED") && !strstr(detail, "HIT:"), "a locked rival stays anonymous");
	joined = 1u << 3;
	CTR_TEST_CHECK(!strcmp(APHub_HitLabel(1, 3, 1), "Hit Reserved Racer"), "after joining, an available rival is named");
	TrackerRivalRow(id, 0, name, sizeof(name), status, sizeof(status), detail, sizeof(detail));
	CTR_TEST_CHECK(!strcmp(name, "CUSTOM RIVAL") && !strcmp(status, "JOINED") && !strncmp(detail, "HIT:", 4) &&
	               !strstr(detail, "DONE"), "a visible rival shows the open hit check independently of joining");
	CTR_TEST_CHECK_EQ(DrawCustoms(8, 1), 1u << 3, "a rival with an open check is in every race");
	int slot = 1;
	while (slot < 8 && !SeatedRacer(slot)) { slot++; }
	if (slot == 8) { CtrTest_Bail("the roster is missing its custom rival"); }
	const int retail = slot == 1 ? 2 : 1;
	sdata->loadedRaceFieldSize = slot;
	CTR_TEST_CHECK(!HitSlot(slot), "a model cut from the grid cannot pay a Hit check");
	sdata->loadedRaceFieldSize = 8;
	game.numBotsNextGame = slot - 1;
	CTR_TEST_CHECK(!HitSlot(slot), "a loaded rival that did not spawn cannot pay a Hit check");
	s_ap.hit.customSent[3] = false;
	game.numBotsNextGame = 7;
	data.characterIDs[slot] = TINY_TIGER;
	CTR_TEST_CHECK(!HitSlot(slot), "a different driver cannot pay the intended rival's check");
	data.characterIDs[slot] = NITROS_OXIDE;
	CustomCharacter_Select(slot, &s_apSkins[0]);
	CTR_TEST_CHECK(!HitSlot(slot), "another rival with the same base cannot pay this check");
	CustomCharacter_Select(slot, &s_apSkins[3]);
	CustomCharacter_Select(retail, &s_apSkins[3]);
	sdata->customCharacters[retail].baseID = data.characterIDs[retail];
	CTR_TEST_CHECK(CustomCharacter_IsSelected(retail), "the substitute shares the original racer's base");
	CTR_TEST_CHECK(!HitSlot(retail), "a substituted custom cannot pay the retail check");
	CustomCharacter_Select(retail, NULL);
	sdata->loadedRaceFieldSize = 0;
	CTR_TEST_CHECK(!HitSlot(slot), "a stale seat in an empty hosted field cannot pay a Hit check");
	sdata->loadedRaceFieldSize = 8;
	CTR_TEST_CHECK_EQ(HitSlot(slot), 35150000 + 16 * 3, "he pays his own Hit check");
	CTR_TEST_CHECK_EQ(HitSlot(slot), 0, "only once");
	s_ap.hit.customSent[3] = false;
	s_apSkinCount = 0;
	CTR_TEST_CHECK(LoadTestGrid() == 8 && !CustomCharacter_IsSelected(slot) &&
	               data.characterIDs[slot] == NITROS_OXIDE, "missing art keeps the rival in its seat with the retail base");
	CTR_TEST_CHECK_EQ(HitSlot(slot), 35150000 + 16 * 3, "the fallback still pays the room rival's check");
	s_apSkinCount = CUSTOMS;
	CTR_TEST_CHECK_EQ(HitSlot(retail), 35025000 + data.characterIDs[retail], "an original racer pays his own");
	const s16 before = data.characterIDs[slot];
	CTR_TEST_CHECK(LoadTestGrid() == 8 && data.characterIDs[slot] == before && SeatedRacer(slot) == 19, "a retry keeps the field");
	customChecked = 1u << 3;
	TrackerRivalRow(id, 0, NULL, 0, NULL, 0, detail, sizeof(detail));
	CTR_TEST_CHECK(!strcmp(detail, "HIT: DONE   RACE OPPONENTS ONLY"), "a confirmed rival hit appears in the tracker");
	ctr_cfg.hit.enabled = false;
	TrackerRivalRow(id, 0, NULL, 0, NULL, 0, detail, sizeof(detail));
	CTR_TEST_CHECK(!strcmp(detail, "RACE OPPONENTS ONLY"), "an ordinary room keeps the opponent explanation");
	ctr_cfg.hit.enabled = true;
	trackWon = garageWon = true;
	CTR_TEST_CHECK_EQ(DrawCustoms(8, 3), 0, "afterwards he makes room for his base's open check");
	confirmed = 35025000 + NITROS_OXIDE;
	CTR_TEST_CHECK_EQ(DrawCustoms(8, 3), 1u << 3, "and comes back when that one is done");

	// Everybody joined: each open check comes up, also the two that share a base.
	joined = 31;
	customChecked = 0;
	memset(s_ap.hit.customSent, 0, sizeof(s_ap.hit.customSent));
	unsigned met = 0;
	for (int draw = 0; draw < CUSTOMS; draw++) { met |= DrawCustoms(8, 3); }
	CTR_TEST_CHECK_EQ(met, 31, "one round shows every racer of the room");
	playerRacer = AP_CUSTOM_RACER_FIRST;
	data.characterIDs[0] = NITROS_OXIDE;
	met = 0;
	for (int draw = 0; draw < CUSTOMS; draw++) { met |= DrawCustoms(8, 3); }
	CTR_TEST_CHECK_EQ(met, 2 | 4 | 16, "a player on the same base meets neither");
	CTR_TEST_CHECK(!AP_HitCustomPending(NITROS_OXIDE, 3) && AP_HitCustomPending(NITROS_OXIDE, 1), "the pad says the same");
	playerRacer = -1;
	data.characterIDs[0] = CRASH_BANDICOOT;

	// The Purple Gem Cup keeps its racers, and an attacker replaces the one on his base.
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_CUP;
	s_ap.cup.armed = s_ap.cup.started = true;
	s_ap.cup.route = (ap_xroute){.kind = AP_XROUTE_CUP_LEG, .attempt = 1, .host_level = game.levelID, .physical = 3, .engine_cup = 4, .garage = -1};
	game.cup.trackIndex = 0;
	pad.cup = 1;
	pad.gem_cup = 104;
	joined = 1u << 4;
	CTR_TEST_CHECK_EQ(DrawCustoms(5, 2), 1u << 4, "a rival in the cup");
	ctr_boss_encounters = (AP_BossEncounters){.state = AP_BOSS_ENC_VALID, .version = AP_BOSS_ENCOUNTERS_VERSION_2, .gauntletOn = 1,
	                                          .opponent = {10, 9, 11, 8}, .gauntletTrack = {5, 5, 5, 5}, .gauntletComposed = {0, 1, 0, 0},
	                                          .gauntletAttacker = {0, RIPPER_ROO, 0, 0}};
	s_ap.cup.route.leg = game.cup.trackIndex = 1;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 5, "the attacker's leg");
	int ripper = 0;
	for (int i = 1; i < 5; i++) { if (data.characterIDs[i] == RIPPER_ROO) { CTR_TEST_CHECK(!SeatedRacer(i), "the attacker himself"); ripper = i; } }
	CTR_TEST_CHECK_EQ(HitSlot(ripper), 35025000 + RIPPER_ROO, "and his own check");
	s_ap.cup.route.leg = game.cup.trackIndex = 2;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 5, "the leg after");
	CTR_TEST_CHECK(SeatedRacer(1) == 20, "the rival is back");

	// A custom attacker takes the seat of the racer he is based on, or the last one.
	for (int own = 0; own < 2; own++)
	{
		joined = own ? 1u << 4 : 0;
		s_ap.cup.route.leg = game.cup.trackIndex = 0;
		DrawCustoms(5, 2);
		ctr_boss_encounters.gauntletAttacker[1] = 20;
		s_ap.cup.route.leg = game.cup.trackIndex = 1;
		CTR_TEST_CHECK_EQ(LoadTestGrid(), 5, "a custom attacker's leg");
		int seats = 0, bases = 0;
		for (int i = 1; i < 5; i++)
		{
			if (SeatedRacer(i) == 20) { seats++; slot = i; }
			bases += data.characterIDs[i] == RIPPER_ROO;
		}
		CTR_TEST_CHECK(seats == 1 && bases == 1, "he sits in once");
		s_ap.hit.customSent[4] = false;
		CTR_TEST_CHECK_EQ(HitSlot(slot), 35150000 + 16 * 4, "and pays his own check");
	}
	s_ap.cup.armed = false;
	pad.cup = pad.gem_cup = 0;

	// Drawn as a boss he waits in his garage, and pays his check there.
	memset(&ctr_boss_encounters, 0, sizeof(ctr_boss_encounters));
	garageWon = false;
	joined = 1u << 4;
	s_ap.hit.customSent[4] = false;
	ctr_cfg.hit.boss_identity[1] = 20;
	TrackerRivalRow(20, 1, name, sizeof(name), status, sizeof(status), detail, sizeof(detail));
	CTR_TEST_CHECK(!strcmp(name, "RIVAL 2") && !strcmp(status, "JOINED") && !strstr(detail, "HIT:"),
	               "a reserved garage opponent keeps its joined status but no name or hit status");
	game.gameMode1 = ADVENTURE_MODE;
	CTR_TEST_CHECK_EQ(DrawCustoms(8, 0), 0, "a boss waits in his garage");
	CTR_TEST_CHECK(!AP_HitCustomPending(CRASH_BANDICOOT, 4), "no pad shows his check yet");
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_BOSS;
	game.bossID = 1;
	s_ap.attempt.kind = AP_XROUTE_BOSS;
	s_ap.attempt.garage = 1;
	data.characterIDs[1] = RIPPER_ROO;
	CTR_TEST_CHECK(!LoadTestGrid(), "his garage seats him");
	CTR_TEST_CHECK_EQ(HitSlot(1), 35150000 + 16 * 4, "his garage pays his check");
	game.bossID = ADV_BOSS_ID_OXIDE_FINAL;
	s_ap.attempt.garage = AP_XROUTE_OXIDE;
	const int lineup[5] = {NITROS_OXIDE, 10, 20, 19, 8};
	bosses.final_opponent = NITROS_OXIDE;
	bosses.final.rival_count = 5;
	memcpy(bosses.final.rivals, lineup, sizeof(lineup));
	memcpy(ctr_cfg.oxide_final_venue.chaos_lineup, lineup, sizeof(lineup));
	s_ap.hit.customSent[4] = false;
	CTR_TEST_CHECK(LoadTestGrid() == 6 && SeatedRacer(3) == 20 && SeatedRacer(4) == 19 && data.characterIDs[1] == NITROS_OXIDE,
	               "custom bosses in the five-rival final");
	int line[5];
	CTR_TEST_CHECK(AP_ChaosFinalLineup(line) && line[2] == data.characterIDs[3] && line[3] == data.characterIDs[4], "they take their turns");
	CTR_TEST_CHECK_EQ(HitSlot(3), 35150000 + 16 * 4, "each pays his own check");
	playerRacer = 19;
	data.characterIDs[0] = NITROS_OXIDE;
	CTR_TEST_CHECK(LoadTestGrid() == 6 && !SeatedRacer(4) && data.characterIDs[4] == CRASH_BANDICOOT &&
	               data.characterIDs[1] == NITROS_OXIDE, "only the player's own racer gets a stand-in");
	CTR_TEST_CHECK(AP_ChaosFinalLineup(line) && line[3] != data.characterIDs[4], "who does not attack");
	ctr_cfg.racer_team = AP_RACER_TEAM_ON | 1u << CRASH_BANDICOOT | 1u << NEO_CORTEX | 1u << NITROS_OXIDE;
	CTR_TEST_CHECK(LoadTestGrid() == 6 && data.characterIDs[4] == TINY_TIGER, "a stand-in from outside the team");
	ctr_cfg.racer_team = 0;
	playerRacer = -1;
	data.characterIDs[0] = CRASH_BANDICOOT;
	bosses.final.rival_count = 1;
	s_ap.attempt.kind = AP_XROUTE_STANDALONE;
	s_ap.attempt.garage = -1;
	s_ap.hit.rivals = 0;
	garageWon = true;
	game.gameMode1 = ADVENTURE_MODE;
	CTR_TEST_CHECK_EQ(DrawCustoms(8, 3), 1u << 4, "a beaten boss joins the races");
	memcpy(ctr_cfg.hit.boss_identity, AP_HIT_BOSS_RETAIL_IDENTITY, sizeof(ctr_cfg.hit.boss_identity));

	// A racer kept for the final races nowhere else, with and without Hit Character.
	pad.cup = 0;
	for (int hits = 0; hits < 2; hits++)
	{
		const bool enabled = ctr_cfg.hit.enabled;
		ctr_cfg.hit.enabled = hits;
		ctr_cfg.surprise_racers = 1u << NEO_CORTEX | 1u << COCO_BANDICOOT;
		s_ap.hit.field.count = 0;
		const int karts = LoadTestGrid();
		CTR_TEST_CHECK(karts > 2, "a drawn field");
		for (int i = 1; i < karts; i++) { CTR_TEST_CHECK(data.characterIDs[i] != NEO_CORTEX && data.characterIDs[i] != COCO_BANDICOOT, "without the surprise finalists"); }
		ctr_cfg.surprise_racers = 0;
		s_ap.hit.field.count = 0;
		ctr_cfg.hit.enabled = enabled;
	}

	// Teammates never race as opponents, and openers complete every field of eight.
	for (int hits = 0; hits < 2; hits++)
	{
		const bool enabled = ctr_cfg.hit.enabled;
		const unsigned team = 1u << CRASH_BANDICOOT | 1u << COCO_BANDICOOT | 1u << POLAR | 1u << PURA;
		const unsigned openers = 1u << N_TROPY | 1u << PENTA_PENGUIN | 1u << FAKE_CRASH;
		const int player = data.characterIDs[0];
		ctr_cfg.hit.enabled = hits;
		ctr_cfg.racer_team = AP_RACER_TEAM_ON | team;
		ctr_cfg.opener_racers = openers;
		data.characterIDs[0] = POLAR;
		s_ap.hit.field.count = 0;
		garageWon = trackWon = false;
		const unsigned before = joined;
		joined = 0;
		ctr_hit_trigger triggers[CTR_CFG_HIT_TRIGGER_COUNT];
		memcpy(triggers, ctr_cfg.hit.triggers, sizeof(triggers));
		for (int i = 0; i < CTR_CFG_HIT_TRIGGER_COUNT; i++) { ctr_cfg.hit.triggers[i] = (ctr_hit_trigger){.count = 1, .any_of = {35011003}}; }
		CTR_TEST_CHECK_EQ(LoadTestGrid(), 8, "a team races in a full field from the start");
		unsigned field = 0;
		for (int i = 1; i < 8; i++) { field |= 1u << data.characterIDs[i]; }
		CTR_TEST_CHECK(!(field & team) && (field & openers) == openers, "with the openers and without the team");
		memcpy(ctr_cfg.hit.triggers, triggers, sizeof(triggers));
		joined = before;
		trackWon = true;
		data.characterIDs[0] = player;
		ctr_cfg.racer_team = ctr_cfg.opener_racers = 0;
		s_ap.hit.field.count = 0;
		ctr_cfg.hit.enabled = enabled;
	}
	garageWon = true;

	// Without Hit Character the racers still race, and no check goes out.
	memset(&ctr_boss_encounters, 0, sizeof(ctr_boss_encounters));
	s_ap.cup.armed = false;
	game.gameMode1 = ADVENTURE_MODE;
	pad.cup = pad.gem_cup = 0;
	ctr_cfg.hit.enabled = false;
	CTR_TEST_CHECK_EQ(DrawCustoms(8, 3), 1u << 4, "a rival without Hit Character");
	CTR_TEST_CHECK_EQ(HitSlot(1), 0, "no Hit check");
	joined = 0;
	s_ap.hit.field.count = 0;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 0, "nobody joined keeps Expanded's field");
}

int main(void)
{
	Setup();
	CTR_TEST_CHECK(!HostHitGuest(&ctr_cfg.hit, PURA, 0) && HostHitGuest(&ctr_cfg.hit, PURA, 2),
	               "a default racer moved to the second garage joins after its win");
	ctr_cfg.hit.triggers[6] = (ctr_hit_trigger){.count = 1, .any_of = {35011003}, .fallback_keys = 2};
	CTR_TEST_CHECK(!HostHitGuest(&ctr_cfg.hit, 14, 0), "uncleared guest is held");
	s_ap.counts[AP_IDX_KEY] = 2;
	CTR_TEST_CHECK(HostHitGuest(&ctr_cfg.hit, 14, 0), "received keys satisfy fallback");
	s_ap.counts[AP_IDX_KEY] = 0;
	trackWon = true;
	CTR_TEST_CHECK(HostHitGuest(&ctr_cfg.hit, 14, 0), "track win satisfies the trigger without keys");
	garageWon = true;
	CTR_TEST_CHECK(HostHitGuest(&ctr_cfg.hit, 14, 2), "a later garage win preserves earlier track unlocks");
	unsigned total = 0;
	for (int draw = 0; draw < 10; draw++)
	{
		data.characterIDs[0] = draw < 5 ? 0 : 1;
		s_ap.hit.field.count = 0;
		CTR_TEST_CHECK_EQ(LoadTestGrid(), 8, "eight seats after the hosted draw");
		unsigned seen = 1u << data.characterIDs[0];
		for (int j = 1; j < 8; j++)
		{
			const unsigned bit = 1u << data.characterIDs[j];
			CTR_TEST_CHECK(!(seen & bit), "no repeated racer or player");
			seen |= bit;
			total |= bit;
		}
	}
	CTR_TEST_CHECK_EQ(total, 65535, "rotation and a player change expose every eligible racer");
	int first = data.characterIDs[1];
	CTR_TEST_CHECK(LoadTestGrid() == 8 && data.characterIDs[1] == first, "repeat load retains opponents");
	CTR_TEST_CHECK(!ArchipelagoSession_Hit(&rival, 1, &human, 1), "already spinning makes another spin a no-op");
	CTR_TEST_CHECK(!ArchipelagoSession_Hit(&rival, 2, NULL, 0) && !ArchipelagoSession_Hit(&rival, 2, &rival, 0),
	               "only player-attributed damage counts");
	thread.modelIndex = DYNAMIC_GHOST;
	CTR_TEST_CHECK(!ArchipelagoSession_Hit(&rival, 2, &human, 0), "ghost cannot earn a check");
	thread.modelIndex = DYNAMIC_PLAYER;
	current = false;
	CTR_TEST_CHECK(!ArchipelagoSession_Hit(&rival, 2, &human, 0), "stale attempt cannot send");
	current = true;
	game.gameMode1 |= RELIC_RACE;
	CTR_TEST_CHECK(!LoadTestGrid() && !ArchipelagoSession_Hit(&rival, 2, &human, 0), "Relic leaves field and hits alone");
	game.gameMode1 = ADVENTURE_MODE;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 8, "returning from Relic reloads the race field");
	CTR_TEST_CHECK(ArchipelagoSession_Hit(&rival, 4, &human, 1) && sentCode == 35025000 + first, "burn still applies while spinning");
	CTR_TEST_CHECK(!ArchipelagoSession_Hit(&rival, 2, &human, 0) && sends == 1, "duplicate suppressed before acknowledgement");
	s_ap.hit.sent = 0;
	confirmed = sentCode;
	CTR_TEST_CHECK(!ArchipelagoSession_Hit(&rival, 2, &human, 0), "server confirmation survives reconnect");
	game.gameMode1 |= ADVENTURE_BOSS;
	game.bossID = 1;
	s_ap.attempt.kind = AP_XROUTE_BOSS;
	s_ap.attempt.garage = 1;
	data.characterIDs[1] = PURA;
	CTR_TEST_CHECK(ArchipelagoSession_Hit(&rival, 2, &human, 0) && sentCode == 35025007, "garage pays the shuffled boss identity");
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_CUP;
	s_ap.cup.armed = s_ap.cup.started = true;
	s_ap.cup.route = s_ap.attempt;
	s_ap.cup.route.kind = AP_XROUTE_CUP_LEG;
	s_ap.cup.route.engine_cup = 4;
	s_ap.cup.route.garage = -1;
	s_ap.hit.field.count = 0;
	pad.cup = 1;
	pad.gem_cup = 104;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 5, "Purple uses four opponents");
	first = data.characterIDs[1];
	s_ap.cup.route.leg = game.cup.trackIndex = 1;
	CTR_TEST_CHECK(LoadTestGrid() == 5 && first == data.characterIDs[1], "the cup field survives the next leg");
	int cupField[4];
	for (int i = 0; i < 4; i++) { cupField[i] = data.characterIDs[i + 1]; }

	// A leg's attacker takes one seat of that leg. The cup keeps its own field.
	ctr_boss_encounters = (AP_BossEncounters){.state = AP_BOSS_ENC_VALID, .version = AP_BOSS_ENCOUNTERS_VERSION_2, .gauntletOn = 1,
	                                          .opponent = {10, 9, 11, 8}, .gauntletTrack = {5, 5, 5, 5}, .gauntletComposed = {0, 1, 0, 0}};
	int attacker = 15;
	for (int i = 0; i < 4; i++) { if (cupField[i] == attacker) { attacker = 14; i = -1; } }
	ctr_boss_encounters.gauntletAttacker[1] = attacker;
	int seat = -1, kept = 0;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 5, "Purple with an attacker");
	for (int i = 0; i < 4; i++)
	{
		if (data.characterIDs[i + 1] == attacker) { seat = i + 1; }
		kept += data.characterIDs[i + 1] == cupField[i];
	}
	CTR_TEST_CHECK(seat > 0 && kept == 3, "the attacker replaces one racer");
	rival.driverID = seat;
	game.drivers[seat] = &rival;
	s_ap.hit.sent = 0;
	CTR_TEST_CHECK(ArchipelagoSession_Hit(&rival, 2, &human, 0) && sentCode == 35025000 + attacker, "the attacker pays its own Hit check");
	s_ap.cup.route.leg = game.cup.trackIndex = 2;
	LoadTestGrid();
	kept = 0;
	for (int i = 0; i < 4; i++) { kept += data.characterIDs[i + 1] == cupField[i]; }
	CTR_TEST_CHECK_EQ(kept, 4, "the next leg has the cup field back");

	// Without Hit Character the attackers change only the Purple Gem Cup.
	ctr_cfg.hit.enabled = false;
	ctr_boss_encounters.finalPresent = 0;
	s_ap.hit.field.count = 0;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 5, "Purple without Hit Character");
	for (int i = 1; i < 5; i++) { CTR_TEST_CHECK(data.characterIDs[i] < 8, "default racers"); }
	CTR_TEST_CHECK(!ArchipelagoSession_Hit(&rival, 2, &human, 0), "no Hit checks");
	s_ap.cup.armed = false;
	game.gameMode1 = ADVENTURE_MODE;
	s_ap.attempt.kind = AP_XROUTE_STANDALONE;
	s_ap.attempt.garage = -1;
	pad.cup = pad.gem_cup = 0;
	s_ap.hit.field.count = 0;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 0, "ordinary races keep Expanded's field");

	// Crash in the first garage changes places with Ripper Roo everywhere.
	ctr_boss_encounters.gauntletOn = 0;
	ctr_boss_encounters.opponent[0] = CRASH_BANDICOOT;
	garageWon = false;
	data.characterIDs[0] = 1;
	unsigned seen = 0;
	for (int draw = 0; draw < 8; draw++)
	{
		s_ap.hit.field.count = 0;
		CTR_TEST_CHECK_EQ(LoadTestGrid(), 8, "eight karts");
		for (int i = 1; i < 8; i++) { seen |= 1u << data.characterIDs[i]; }
	}
	CTR_TEST_CHECK_EQ(seen & (1u << RIPPER_ROO), 1u << RIPPER_ROO, "a boss without a garage races");
	CTR_TEST_CHECK_EQ(seen & (1u << PAPU_PAPU), 0, "a boss in a garage waits");

	// N. Oxide's own Hit check, and his Final Challenge against all five bosses.
	ctr_cfg.hit.enabled = true;
	confirmed = 0;
	s_ap.hit.sent = 0;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_BOSS;
	game.bossID = ADV_BOSS_ID_OXIDE;
	s_ap.attempt.kind = AP_XROUTE_BOSS;
	s_ap.attempt.garage = AP_XROUTE_OXIDE;
	const int lineup[5] = {NITROS_OXIDE, 10, PURA, 11, 8};
	bosses.final_opponent = NITROS_OXIDE;
	bosses.final.rival_count = 5;
	memcpy(bosses.final.rivals, lineup, sizeof(lineup));
	memcpy(ctr_cfg.oxide_final_venue.chaos_lineup, lineup, sizeof(lineup));
	rival.driverID = 1;
	game.drivers[1] = &rival;
	data.characterIDs[1] = NITROS_OXIDE;
	CTR_TEST_CHECK_EQ(LoadTestGrid(), 0, "his first race has one rival");
	CTR_TEST_CHECK(!AP_ChaosFinalNow() && ArchipelagoSession_Hit(&rival, 2, &human, 0) && sentCode == 35025015, "N. Oxide pays his Hit check");
	game.bossID = ADV_BOSS_ID_OXIDE_FINAL;
	for (int player = 0; player <= PURA; player += PURA)
	{
		data.characterIDs[0] = player;
		s_ap.hit.sent = 0;
		CTR_TEST_CHECK_EQ(LoadTestGrid(), 6, "six karts");
		CTR_TEST_CHECK(AP_ChaosFinalNow(), "five rivals");
		for (int i = 0; i < 5; i++)
		{
			const int id = data.characterIDs[i + 1];
			CTR_TEST_CHECK(id != player && (id == lineup[i] || (lineup[i] == player && id < 8)), "a stand-in only for the player's racer");
			rival.driverID = i + 1;
			game.drivers[i + 1] = &rival;
			CTR_TEST_CHECK(ArchipelagoSession_Hit(&rival, 2, &human, 0) && sentCode == 35025000 + id, "each rival pays its Hit check");
		}
	}
	bosses.final.rival_count = 1;
	CTR_TEST_CHECK(!LoadTestGrid() && !AP_ChaosFinalNow(), "one rival otherwise");
	// A surprise finalist takes N. Oxide's seat, or races beside him.
	data.characterIDs[0] = CRASH_BANDICOOT;
	bosses.final.rivals[0] = POLAR;
	CTR_TEST_CHECK(LoadTestGrid() == 2 && data.characterIDs[1] == POLAR && !AP_ChaosFinalNow(), "a surprise duel");
	bosses.final.rival_count = 2;
	bosses.final.rivals[0] = NITROS_OXIDE;
	bosses.final.rivals[1] = POLAR;
	CTR_TEST_CHECK(LoadTestGrid() == 3 && data.characterIDs[1] == NITROS_OXIDE && data.characterIDs[2] == POLAR && !AP_ChaosFinalNow(), "a pair");
	s_ap.hit.sent = 0;
	rival.driverID = 2;
	CTR_TEST_CHECK(ArchipelagoSession_Hit(&rival, 2, &human, 0) && sentCode == 35025000 + POLAR, "the second of a pair pays his check");
	rival.driverID = 3;
	CTR_TEST_CHECK(!ArchipelagoSession_Hit(&rival, 2, &human, 0), "nobody behind them");
	rival.driverID = 1;
	bosses.final.rival_count = 1;
	bosses.final.rivals[0] = NITROS_OXIDE;
	data.characterIDs[1] = NITROS_OXIDE;

	// A boss cup leg sets both bits. It seats the garage's racer alone and pays his check.
	const ap_xroute_session session = s_ap.session;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_BOSS | ADVENTURE_CUP;
	game.bossID = 1;
	game.cup.trackIndex = 2;
	s_ap.session.leg_taken = 0;
	s_ap.hit.sent = 0;
	s_ap.cup.armed = s_ap.cup.started = true;
	s_ap.cup.finished = s_ap.cup.aborted = s_ap.cup.returning = s_ap.cup.result_taken = false;
	s_ap.cup.route = (ap_xroute){.kind = AP_XROUTE_CUP_LEG, .attempt = 1, .host_level = game.levelID, .garage = 1,
	                             .leg = 2, .physical = AP_CONTENT_GARAGE_CUP_PAD + 1};
	rival.driverID = 1;
	game.drivers[1] = &rival;
	data.characterIDs[0] = 0;
	data.characterIDs[1] = PURA;
	CTR_TEST_CHECK(!LoadTestGrid() && data.characterIDs[1] == PURA, "a boss cup leg keeps the boss alone");
	CTR_TEST_CHECK(HostBossRoute(&game) == &s_ap.cup.route, "a boss cup leg is a boss race");
	CTR_TEST_CHECK(ArchipelagoSession_Hit(&rival, 2, &human, 0) && sentCode == 35025007, "and pays the boss's Hit check");
	game.bossID = 2;
	CTR_TEST_CHECK(!HostBossRoute(&game), "another garage's boss has no claim");
	game.bossID = 1;
	game.gameMode1 &= ~ADVENTURE_BOSS;
	CTR_TEST_CHECK(!HostHitRoute(&game), "without the boss bit it is no leg of this cup");
	s_ap.session = session;
	TestCustoms();
	TestLargeGrid();
	return CtrTest_Summary();
}
