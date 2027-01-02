// What a received item opened, told in the feed. The pads, garages and gates
// answer through the route code that also lets the player in.
#include <shared/ctr_test.h>
#include <common.h>
#include <time.h>
#include <game/adventure-rules/ArchipelagoSession.c>
#include <ap_expanded_route.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
AP_WumpaShopConfig ctr_wumpa_shop;
AP_WinLogic ctr_win_logic;
static struct GameTracker game;

enum { TROPHY = 1u << AP_IDX_TROPHY, SAPPHIRE = 1u << AP_IDX_SAPPHIRE, OTHER_ITEM = -1, RACER_ITEM = -2, FRUIT_ITEM = -3, LOCKED_RACER = 1 };
static ctr_content_pad pads[AP_UNLOCK_PAD_COUNT], cup;
static ctr_content_bosses bosses;
static ctr_content_hidden hidden;
static ctr_content_wumpa wumpa;
static ctr_content_checks settings;
static AP_HubGates gates;
static long long lifetime;
static unsigned wins, checkedPads;
static bool wallet, bossesKnown, finalKnown, finalShown, finalWon, found, installed, racer;
static int finalRecords, cues, asked;

int ap_content_plan_present(void) { return 1; }
int ap_content_plan_active(void) { return 1; }
unsigned long long ap_content_plan_room_identity(void) { return 7; }
unsigned long long ap_content_plan_epoch(void) { return 1; }
const ctr_content_pad *ap_content_plan_pad(int id)
{
	const int slot = AP_UnlockPadSlot(id);
	return id == AP_CONTENT_GARAGE_CUP_PAD + 1 ? &cup : slot >= 0 && pads[slot].occupied ? &pads[slot] : NULL;
}
const ctr_content_bosses *ap_content_plan_bosses(void) { return &bosses; }
const ctr_content_hidden *ap_content_plan_hidden(void) { return &hidden; }
const ctr_content_wumpa *ap_content_plan_wumpa(void) { return &wumpa; }
const ctr_content_checks *ap_content_plan_checks(void) { return &settings; }
const AP_HubGates *ap_content_plan_hub_gates(void) { return &gates; }
int ap_content_plan_gems_held(const int counts[5]) { return counts[0]; }
int ap_content_plan_sanity_pad(int physical, int family, int64_t *codes, int cap) { (void)physical; (void)family; (void)codes; (void)cap; return 0; }
int ap_net_discovered(int id) { (void)id; return found; }
int ap_net_discoveries_ready(void) { return 1; }
int ap_net_location_checked(long long code) { asked++; return code == 9001 || (code >= 100 && checkedPads >> (code - 100) & 1); }
int ap_net_boss_won_known(void) { return bossesKnown; }
unsigned ap_net_boss_won_bits(void) { return wins; }
int ap_net_final_won(void) { return finalWon; }
int ap_net_wumpa_ready(void) { return wallet; }
long long ap_net_wumpa_lifetime(void) { return lifetime; }
int ap_net_wumpa_bought(long long code) { return code == 9002; }
int ap_net_oxide_scene_known(void) { return finalKnown; }
int ap_net_oxide_open_msg_shown(void) { return finalShown; }
void ap_net_oxide_open_msg_record(void) { finalShown = true; finalRecords++; }
// Used by parts of the session these rooms leave alone.
AP_BossEncounters ctr_boss_encounters;
const ctr_content_package *ap_content_plan_package(int index) { (void)index; return NULL; }
const ctr_hit_encounters *ap_seedcfg_hit_encounters(void) { return NULL; }
int ap_net_location_exists(long long code) { return code > 0; }
int ap_net_self_slot(void) { return 1; }
int ap_net_player_is_ctr(int player) { (void)player; return 0; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags) { (void)code; (void)item; (void)player; (void)flags; return 0; }
int ap_net_scout_text(long long code, char *item, int n, char *owner, int m) { (void)code; (void)item; (void)n; (void)owner; (void)m; return 0; }
int ap_xvenue_pad_source(const ctr_content_pad *pad, int mode) { (void)pad; (void)mode; return 0; }
int ap_xvenue_leg_source(const ctr_content_leg *leg) { (void)leg; return 0; }
int ap_xvenue_garage_source(int garage) { (void)garage; return -1; }
int ap_xvenue_first_source(void) { return -1; }
int ap_xvenue_final_source(int leg) { (void)leg; return -1; }
const int16_t (*ap_xvenue_letter_anchors(const ctr_content_pad *pad))[4] { (void)pad; return NULL; }
int ArchipelagoKart_EngineRacer(int id) { return id; }
bool ArchipelagoKart_RivalJoined(int id) { (void)id; return true; }
int ap_net_is_connected(void) { return 1; }
int ap_net_doors_ready(void) { return 1; }
int ArchipelagoVenue_Level(int source) { (void)source; return installed ? 20 : -1; }
enum ArchipelagoRacerState ArchipelagoKart_RacerState(int id) { return id != LOCKED_RACER || racer ? AP_RACER_AVAILABLE : AP_RACER_LOCKED; }
const char *LANG_GetString(s32 index) { return index == 28 ? "GLACIER PARK" : index == 27 ? "THE LOST RUINS" : "WAY IN NAME"; }
int OtherFX_Play(u32 sound, int flags) { (void)flags; cues += sound == 0x41; return 0; }

static ctr_content_pad *Pad(int slot, int hub, int keys, unsigned rule, int count, const char *title)
{
	ctr_content_pad *pad = &pads[slot];
	*pad = (ctr_content_pad){
		.physical = AP_UnlockSlotPad(slot), .hub = hub, .keys = keys, .occupied = 1, .retail_id = slot < 16 ? slot : 3, .laps = 3,
		.has_rule = rule != 0, .rule_mask = rule, .rule_count = count, .racer_lock = -1,
		.mode_count = 1, .modes = {AP_CONTENT_MODE_TROPHY}, .stages = {1}, .trophy_location = 100 + slot,
	};
	snprintf(pad->room_title, sizeof(pad->room_title), "%s", title);
	return pad;
}

// A slot without a single item, and garages that cannot open.
static void Room(void)
{
	HostFeedReset();
	memset(&s_ap, 0, sizeof(s_ap));
	memset(pads, 0, sizeof(pads));
	memset(&cup, 0, sizeof(cup));
	memset(&hidden, 0, sizeof(hidden));
	memset(&wumpa, 0, sizeof(wumpa));
	memset(&gates, 0, sizeof(gates));
	memset(&ctr_cfg, 0, sizeof(ctr_cfg));
	memset(&ctr_wumpa_shop, 0, sizeof(ctr_wumpa_shop));
	memset(&s_stakes, 0, sizeof(s_stakes));
	bosses = (ctr_content_bosses){.present = 1, .oxide_goal = AP_OXIDE_GOAL_FINAL, .final_opponent = NITROS_OXIDE, .final_count = 99,
	                              .first = {.retail = OXIDE_STATION, .package = -1},
	                              .final = {.leg_count = 1, .rival_count = 1, .legs = {{.retail = OXIDE_STATION, .package = -1}}}};
	for (int i = 0; i < 4; ++i)
	{
		bosses.venues[i] = 1 + i;
		bosses.venue_package[i] = -1;
		bosses.opponent[i] = i;
		bosses.garage_req_type[i] = 1;
		bosses.garage_req_count[i] = 99;
	}
	ctr_cfg.boss_req[AP_XROUTE_OXIDE] = (ctr_req){.type = 2, .count = 99};
	ap_xroute_session_init(&s_ap.session);
	s_ap.attached = s_ap.ready = true;
	lifetime = wins = checkedPads = finalRecords = cues = 0;
	wallet = finalKnown = finalShown = finalWon = found = racer = false;
	bossesKnown = installed = true;
	game = (struct GameTracker){.elapsedTimeMS = 33, .numPlyrCurrGame = 1};
	sdata->gGT = &game;
}

// The order of ArchipelagoSession_FrameTimed. The client runs of this change cover that function itself.
static void Frame(const int *items, int n)
{
	if (n && s_ap.feedLive) { HostOpensUpdate(false); }
	for (int i = 0; i < n; ++i)
	{
		if (items[i] == RACER_ITEM) { racer = true; }
		if (items[i] >= 0) { s_ap.counts[items[i]]++; }
		if (s_ap.feedLive) { HostOpensUpdate(true); }
	}
	for (int i = 0; i < n; ++i) { lifetime += items[i] == FRUIT_ITEM ? 50 : 0; } // ArchipelagoShop_ReceiptsEnd
	const bool baseline = !s_ap.feedLive;
	s_ap.feedLive = true;
	HostOpensFrame(baseline, n > 0);
}
static void Get(int item) { Frame(&item, 1); }
static void Join(void) { Frame(NULL, 0); }

// Leave out what is queued, then play the inventory again with `n` items on top.
static void Reconnect(const int *extra, int n)
{
	int counts[AP_ITEM_INDEX_COUNT];
	memcpy(counts, s_ap.counts, sizeof(counts));
	for (int i = 0; i < n; ++i) { counts[extra[i]]++; }
	s_ap.feedLive = false;
	AP_FeedLinesKeepUnseen(&s_ap.feed, AP_ITEM_CLASS_TRAP);
	memset(s_ap.counts, 0, sizeof(s_ap.counts));
	for (int i = 0; i < AP_ITEM_INDEX_COUNT; ++i) { for (int k = 0; k < counts[i]; ++k) { s_ap.counts[i]++; } }
	Join();
}

static const AP_FeedLine *Line(int i) { return &s_ap.feed.queue[(s_ap.feed.qhead + i) % AP_FEED_QUEUE_MAX]; }

// The queued rows, in order, and nothing else. Then the queue is empty again.
#define EXPECT(what, ...) Expect(__LINE__, what, (const char *const[]){__VA_ARGS__, NULL})
#define SILENT(what) Expect(__LINE__, what, (const char *const[]){NULL})
static void Expect(int at, const char *what, const char *const *lines)
{
	int n = 0;
	bool same = true;
	for (; lines[n]; ++n) { same = same && n < s_ap.feed.qcount && !strcmp(Line(n)->text, lines[n]) && Line(n)->color == HOST_FEED_OPEN; }
	same = same && n == s_ap.feed.qcount;
	if (!same) { for (int i = 0; i < s_ap.feed.qcount; ++i) { printf("  line %d row %d: %s\n", at, i, Line(i)->text); } }
	CTR_TEST_CHECK(same, what);
	AP_FeedLinesReset(&s_ap.feed);
}

static void TestItems(void)
{
	Room();
	Pad(0, 26, 0, 0, 0, "Free Track");
	Pad(1, 26, 0, TROPHY, 1, "Crash Cove");
	Pad(2, 26, 0, TROPHY, 1, "Roo's Tubes");
	Pad(3, 26, 0, TROPHY, 2, "A Very Long Name From A Custom Track")->has_stage2 = 1;
	pads[3].stage2_mask = SAPPHIRE;
	pads[3].stage2_count = 1;
	Join();
	SILENT("a new room is silent about what is already open");
	Get(OTHER_ITEM);
	SILENT("an item that opens nothing has no line");
	Get(AP_IDX_TROPHY);
	EXPECT("one line for one item", "CRASH COVE OPEN +1 MORE");
	Get(AP_IDX_SAPPHIRE);
	SILENT("the second stage waits for its pad");
	Get(AP_IDX_TROPHY);
	EXPECT("a long name is cut and both stages count", "A VERY LONG NAME FROM... OPEN +1 MORE");
	Get(AP_IDX_TROPHY);
	Get(AP_IDX_SAPPHIRE);
	SILENT("more of the same is no news");

	Room();
	Pad(1, 26, 0, TROPHY, 1, "Crash Cove")->has_stage2 = 1;
	pads[1].stage2_mask = SAPPHIRE;
	pads[1].stage2_count = 1;
	pads[1].racer_lock = LOCKED_RACER;
	Pad(2, 26, 0, TROPHY, 1, "Custom")->retail_id = -1;
	installed = false;
	Join();
	Get(AP_IDX_TROPHY);
	SILENT("the racer is still locked and the custom track is missing");
	Get(RACER_ITEM);
	EXPECT("the racer's own item opens the pad", "CRASH COVE OPEN");
	Get(AP_IDX_SAPPHIRE);
	EXPECT("the second stage", "CRASH COVE STAGE 2 OPEN");
	installed = true;
	Get(OTHER_ITEM);
	SILENT("a finished download does not hide behind the next receipt");

	Room();
	Pad(1, 26, 0, TROPHY, 1, "One");
	Pad(2, 26, 0, TROPHY, 2, "Two");
	Join();
	Frame((int[]){AP_IDX_TROPHY, AP_IDX_TROPHY}, 2);
	EXPECT("two items in one frame keep their own lines", "ONE OPEN", "TWO OPEN");
}

static void TestDoors(void)
{
	Room();
	Pad(4, 25, 1, 0, 0, "Valley Track");
	Pad(5, 28, 2, TROPHY, 1, "Held One");
	Pad(6, 28, 2, TROPHY, 1, "Held Two");
	Pad(7, 28, 2, TROPHY, 9, "Not Yet");
	Pad(8, 28, 2, TROPHY, 1, "Locked Racer")->racer_lock = LOCKED_RACER;
	Pad(22, 25, 2, TROPHY, 1, "Held Cup");
	Join();
	SILENT("doors");
	Get(AP_IDX_TROPHY);
	SILENT("a pad behind a closed door waits");
	Get(AP_IDX_KEY);
	EXPECT("the first Key", "GEM STONE VALLEY DOOR OPEN +1 PAD");
	Get(AP_IDX_KEY);
	EXPECT("each door counts its own pads", "GLACIER PARK DOOR OPEN +2 PADS", "CUP ROOM DOOR OPEN +1 PAD");
	Get(AP_IDX_KEY);
	EXPECT("a door without waiting pads", "CITADEL CITY DOOR OPEN");
	Get(AP_IDX_KEY);
	SILENT("each door once");
	Get(RACER_ITEM);
	EXPECT("a pad that also waited for its racer", "LOCKED RACER OPEN");

	// The room's own prices. The cup room lies behind the valley.
	Room();
	gates = (AP_HubGates){1, {{TROPHY, 2}, {SAPPHIRE, 1}, {TROPHY, 1}, {TROPHY, 1}}};
	Pad(22, 25, 0, 0, 0, "Cup");
	pads[22].gate_count = 2;
	pads[22].gate[0] = gates.gate[0];
	pads[22].gate[1] = gates.gate[3];
	Pad(5, 29, 0, 0, 0, "Citadel Track");
	pads[5].gate_count = 2;
	pads[5].gate[0] = gates.gate[1];
	pads[5].gate[1] = gates.gate[2];
	Join();
	Get(AP_IDX_KEY);
	SILENT("Keys buy nothing at these gates");
	Get(AP_IDX_TROPHY);
	SILENT("a paid gate behind a closed one is not yet open");
	Get(AP_IDX_TROPHY);
	EXPECT("the way there opens at once", "CUP ROOM DOOR OPEN +1 PAD", "GEM STONE VALLEY DOOR OPEN");
	Get(AP_IDX_SAPPHIRE);
	EXPECT("and past the glacier", "CITADEL CITY DOOR OPEN +1 PAD", "GLACIER PARK DOOR OPEN");
}

static void TestGarages(void)
{
	Room();
	bosses.garage_req_count[0] = bosses.garage_req_count[1] = 1;
	bosses.garage_req_type[2] = 7;
	bosses.garage_req_count[2] = 2;
	Join();
	Get(AP_IDX_TROPHY);
	EXPECT("only the garage that can be reached", "RIPPER ROO GARAGE OPEN");
	Get(AP_IDX_KEY);
	EXPECT("the Key that lets the player in", "PAPU PAPU GARAGE OPEN", "GEM STONE VALLEY DOOR OPEN");
	Get(AP_IDX_KEY);
	EXPECT("a door alone", "GLACIER PARK DOOR OPEN +1 MORE");
	Get(AP_IDX_SAPPHIRE);
	Get(AP_IDX_GOLD);
	EXPECT("a total of relics", "KOMODO JOE GARAGE OPEN");

	// Oxide asks for wins too. They are not items.
	Room();
	ctr_cfg.boss_req[AP_XROUTE_OXIDE].count = 1;
	bosses.bosses_required = 1;
	bosses.oxide_goal = AP_OXIDE_GOAL_ANY;
	Join();
	Get(AP_IDX_KEY);
	EXPECT("a boss is still unbeaten", "GEM STONE VALLEY DOOR OPEN");
	wins = 1;
	Join();
	Get(OTHER_ITEM);
	SILENT("a win never hides behind the next receipt");

	Room();
	ctr_cfg.boss_req[AP_XROUTE_OXIDE].count = 0;
	bosses.oxide_goal = AP_OXIDE_GOAL_ANY;
	ctr_wumpa_shop.goal = wumpa.goal = 50;
	Join();
	Get(AP_IDX_KEY);
	EXPECT("the Wumpa goal is still open", "GEM STONE VALLEY DOOR OPEN");
	Get(FRUIT_ITEM);
	EXPECT("a bundle of fruit is an item too", "OXIDE GARAGE OPEN");

	Room();
	ctr_cfg.boss_req[AP_XROUTE_OXIDE].count = 1;
	Join();
	Get(AP_IDX_KEY);
	EXPECT("Oxide's garage", "OXIDE GARAGE OPEN", "GEM STONE VALLEY DOOR OPEN");
	wins = AP_BOSS_WON_OXIDE_FIRST; // it closes until the final
	Get(OTHER_ITEM);
	bosses.final_count = 1;
	Get(AP_IDX_SAPPHIRE);
	SILENT("a garage that closed and opens again is not repeated");

	Room();
	cup = (ctr_content_pad){.physical = AP_CONTENT_GARAGE_CUP_PAD + 1, .hub = 27, .keys = 1, .occupied = 1, .cup = 1, .racer_lock = -1, .trophy_location = 90};
	for (int i = 0; i < 4; ++i) { cup.legs[i] = (ctr_content_leg){.retail_id = i, .laps = 3}; }
	bosses.cup[1] = 1;
	bosses.garage_req_count[1] = 1;
	Join();
	Get(AP_IDX_TROPHY);
	Get(AP_IDX_KEY);
	CTR_TEST_CHECK(strstr(Line(0)->text, "PAPU PAPU GARAGE OPEN") != NULL, "a boss cup's garage");
	EXPECT("once", "PAPU PAPU GARAGE OPEN", "GEM STONE VALLEY DOOR OPEN");
}

static void TestReconnect(void)
{
	Room();
	Pad(5, 28, 2, TROPHY, 1, "Held");
	Pad(1, 26, 0, TROPHY, 2, "Away");
	bosses.garage_req_count[1] = 1;
	Join();
	Get(AP_IDX_TROPHY);
	SILENT("both wait");
	Reconnect(NULL, 0);
	SILENT("and still do after a reconnect");
	Reconnect((int[]){AP_IDX_KEY, AP_IDX_KEY, AP_IDX_TROPHY}, 3);
	EXPECT("only what waited is told when its Key came while away", "PAPU PAPU GARAGE OPEN", "GLACIER PARK DOOR OPEN +1 PAD");
	Reconnect(NULL, 0);
	Get(OTHER_ITEM);
	SILENT("and only once");

	Room();
	Pad(1, 26, 0, TROPHY, 1, "Crash Cove");
	Pad(2, 26, 0, TROPHY, 2, "Next");
	Join();
	Get(AP_IDX_TROPHY);
	AP_FeedLinesPromote(&s_ap.feed);
	Get(AP_IDX_TROPHY);
	Reconnect(NULL, 0);
	EXPECT("a line nobody saw stays, one on screen does not return", "NEXT OPEN");

	Room();
	Pad(5, 28, 2, TROPHY, 1, "Held");
	s_ap.counts[AP_IDX_TROPHY] = s_ap.counts[AP_IDX_KEY] = 2;
	Join();
	SILENT("a new session does not repeat an older day");

	// A race is running. The other pads open all the same.
	Room();
	Pad(0, 26, 0, 0, 0, "Racing");
	Pad(1, 26, 0, TROPHY, 1, "Crash Cove");
	bosses.garage_req_count[0] = 1;
	Join();
	CTR_TEST_CHECK_EQ(ap_xroute_enter(&s_ap.session, &s_io, 0, AP_CONTENT_MODE_TROPHY, &s_ap.attempt), AP_XROUTE_OK, "a race starts");
	const ap_xroute_session before = s_ap.session;
	Get(AP_IDX_TROPHY);
	EXPECT("in a race", "RIPPER ROO GARAGE OPEN", "CRASH COVE OPEN");
	CTR_TEST_CHECK(!memcmp(&before, &s_ap.session, sizeof(before)), "the race is untouched");
}

static void TestHidden(void)
{
	Room();
	Pad(5, 28, 0, TROPHY, 1, "Secret Track")->has_stage2 = 1;
	pads[5].stage2_mask = SAPPHIRE;
	pads[5].stage2_count = 1;
	bosses.garage_req_count[1] = 1;
	hidden.present = 1;
	hidden.pad[5] = hidden.garage[1] = 1;
	Join();
	s_ap.counts[AP_IDX_KEY] = 1;
	Frame(NULL, 0);
	Get(AP_IDX_TROPHY);
	EXPECT("a hidden place is not named", "LOST RUINS BOSS GARAGE OPEN", "GLACIER PARK PAD OPEN");
	Get(AP_IDX_SAPPHIRE);
	SILENT("a second stage would tell that it is a track");
	found = true;
	Get(OTHER_ITEM);
	SILENT("finding the pad is not an item");
}

static void TestModes(void)
{
	Room();
	Pad(1, 26, 0, TROPHY, 1, "Crash Cove");
	Pad(2, 26, 0, TROPHY, 2, "Second");
	Pad(5, 28, 2, 0, 0, "Held");
	s_ap.options.feed = AP_SHOW_NONE;
	Join();
	Get(AP_IDX_TROPHY);
	Get(AP_IDX_KEY);
	Get(AP_IDX_KEY);
	SILENT("the feed is off");
	s_ap.options.feed = AP_SHOW_IMPORTANT;
	Get(OTHER_ITEM);
	SILENT("and nothing is told afterwards");
	Get(AP_IDX_TROPHY);
	EXPECT("openings are important", "SECOND OPEN");

	Room();
	wallet = true;
	ctr_wumpa_shop = (AP_WumpaShopConfig){.state = AP_WUMPA_SHOP_VALID, .slots = 2};
	ctr_wumpa_shop.slot[0][0] = (AP_WumpaShopSlot){9000, 1, 10};
	ctr_wumpa_shop.slot[3][0] = (AP_WumpaShopSlot){9003, 1, 10};
	ctr_wumpa_shop.slot[1][0] = (AP_WumpaShopSlot){9001, 1, 20};
	ctr_wumpa_shop.slot[1][1] = (AP_WumpaShopSlot){9002, 1, 20};
	ctr_wumpa_shop.slot[2][0] = (AP_WumpaShopSlot){9004, 1, 30};
	ctr_wumpa_shop.slot[4][0] = (AP_WumpaShopSlot){9005, 1, 40};
	wallet = false;
	lifetime = 5;
	Join();
	wallet = true;
	Join();
	SILENT("the first read of the bank is no news");
	lifetime = 10;
	Join();
	CTR_TEST_CHECK(Line(0)->unimportant, "stock is not important");
	EXPECT("a race's fruit opens two shelves", "N. SANITY BEACH SHOP STOCK OPEN +1 MORE");
	Join();
	lifetime = 25;
	Join();
	SILENT("sold stock is no news");
	s_ap.options.feed = AP_SHOW_IMPORTANT;
	lifetime = 30;
	Join();
	s_ap.options.feed = AP_SHOW_ALL;
	Join();
	SILENT("IMPORTANT leaves out the shop for good");
	lifetime = 40;
	Reconnect(NULL, 0);
	SILENT("nor after a reconnect");
}

static void TestFinal(void)
{
	Room();
	bosses.final_count = 1;
	ctr_cfg.boss_req[AP_XROUTE_OXIDE].count = 1;
	wins = AP_BOSS_WON_OXIDE_FIRST;
	Join();
	Get(AP_IDX_KEY);
	EXPECT("a relic short", "GEM STONE VALLEY DOOR OPEN");
	Get(AP_IDX_SAPPHIRE);
	EXPECT("the room has not told whether the final was announced", "OXIDE GARAGE OPEN");
	s_ap.options.feed = AP_SHOW_NONE;
	finalKnown = true;
	Get(OTHER_ITEM);
	CTR_TEST_CHECK(!finalRecords, "with the feed off it waits");
	s_ap.options.feed = AP_SHOW_IMPORTANT;
	for (int i = 0; i < 40; ++i) { Join(); }
	CTR_TEST_CHECK(s_ap.feed.qcount == 1 && Line(0)->reconnectHeld, "it waits for its first draw");
	EXPECT("without another item", "OXIDE FINAL CHALLENGE IS OPEN");
	Reconnect(NULL, 0);
	for (int i = 0; i < 40; ++i) { Get(OTHER_ITEM); }
	CTR_TEST_CHECK_EQ(finalRecords, 1, "recorded once");
	SILENT("once");

	for (int i = 0; i < 4; ++i)
	{
		// The first win, the last win, the boost, and a closed valley.
		Room();
		bosses.final_count = 0;
		ctr_cfg.boss_req[AP_XROUTE_OXIDE].count = 0;
		s_ap.counts[AP_IDX_KEY] = i != 3;
		finalKnown = true;
		wins = i ? AP_BOSS_WON_OXIDE_FIRST : 0;
		finalWon = i == 1;
		ctr_cfg.boost_mode = i == 2 ? AP_CAP_MODE_SHARED_GLOBAL : AP_CAP_MODE_OFF;
		Join();
		Get(OTHER_ITEM);
		static const char *const why[] = {"not before the first win", "not after the last win", "not without the boost", "not behind the gate"};
		CTR_TEST_CHECK(!finalRecords, why[i]);
		if (i != 2) { continue; }
		HostDeathReceive(AP_WL_PROGRESSIVE_BOOST_ID);
		Get(OTHER_ITEM);
		CTR_TEST_CHECK(!finalRecords, "one boost is not enough");
		HostDeathReceive(AP_WL_PROGRESSIVE_BOOST_ID);
		Get(OTHER_ITEM);
		CTR_TEST_CHECK_EQ(finalRecords, 1, "USF puts it in logic");
	}
}

static void TestRows(void)
{
	// The cue of a received item in a race. The hub is silent.
	for (int i = 0; i < 3; ++i)
	{
		Room();
		Pad(1, 26, 0, TROPHY, 1, "Crash Cove");
		game.gameMode1 = i == 1 ? ADVENTURE_ARENA : ADVENTURE_MODE;
		s_ap.options.muteCue = i == 2;
		Join();
		Get(AP_IDX_TROPHY);
		int color = 0;
		sdata->frameCounter++;
		const char *line = ArchipelagoSession_FeedLine(0, &color);
		CTR_TEST_CHECK(line && !strcmp(line, "CRASH COVE OPEN") && color == LIGHT_GREEN, "a green row");
		CTR_TEST_CHECK_EQ(cues, i == 0, "the cue plays in a race only, unless muted");
		CTR_TEST_CHECK_EQ(ArchipelagoSession_FeedNoticeMS(0), 0, "a compact row");
	}

	// A letter banner has no receipt number either.
	Room();
	AP_FeedLinesEnqueueNotice(&s_ap.feed, "X: ALL LETTERS", AP_ITEM_CLASS_USEFUL, 1, 1);
	AP_FeedLinesEnqueueNotice(&s_ap.feed, "Y OPEN", HOST_FEED_OPEN, 1, 1);
	game.gameMode1 = ADVENTURE_ARENA;
	for (int i = 0; i < 20; ++i) { HostFeedTick(&game); }
	CTR_TEST_CHECK(s_ap.feed.vcount == 2 && ArchipelagoSession_FeedNoticeMS(0) > 0 && !ArchipelagoSession_FeedNoticeMS(1), "an opening is never a banner");

	// Every notice that may wait fits, with a full ordinary queue around it.
	Room();
	for (int i = 0; i < 37; ++i) { AP_FeedLinesEnqueueNotice(&s_ap.feed, "HELD", HOST_FEED_OPEN, 1, 1); }
	for (int i = 0; i < 60; ++i) { AP_FeedLinesEnqueue(&s_ap.feed, "ORDINARY", AP_ITEM_CLASS_FILLER, 1); }
	int held = 0;
	for (int i = 0; i < s_ap.feed.qcount; ++i) { held += Line(i)->reconnectHeld; }
	CTR_TEST_CHECK(held == 37 && s_ap.feed.qcount == AP_FEED_QUEUE_MAX, "no held notice is lost");
}

static void TestCost(void)
{
	enum { ROUNDS = 20000 };
	Room();
	for (int i = 0; i < AP_UNLOCK_PAD_COUNT; ++i) { Pad(i, 25 + i % 5, i % 4, TROPHY, i % 2 ? 1 : 1000000, "Track"); }
	bosses.garage_req_count[0] = 1;
	finalKnown = true;
	Join();
	for (int i = 0; i < 4; ++i) { Get(AP_IDX_KEY); }
	Get(AP_IDX_TROPHY);
	AP_FeedLinesReset(&s_ap.feed);
	asked = 0;
	const clock_t start = clock();
	for (int i = 0; i < ROUNDS; ++i) { Get(OTHER_ITEM); }
	const clock_t middle = clock();
	const int perItem = asked / ROUNDS;
	asked = 0;
	for (int i = 0; i < ROUNDS; ++i) { Join(); }
	const double us = 1e6 / CLOCKS_PER_SEC / ROUNDS;
	printf("cost: %.2f us for a frame with one item, %.3f us without, %d and %d checks asked\n", (middle - start) * us, (clock() - middle) * us, perItem, asked);
	CTR_TEST_CHECK(asked == ROUNDS / 32 && !s_ap.feed.qcount, "a frame without items looks at no pad, and at the final once a second");
}

int main(void)
{
	sdata_static = (struct sData){0};
	for (int i = 0; i < (int)len(GAME_LEVEL_METADATA); ++i) { GAME_LEVEL_METADATA[i].name_LNG = i; }
	TestItems();
	TestDoors();
	TestGarages();
	TestReconnect();
	TestHidden();
	TestModes();
	TestFinal();
	TestRows();
	TestCost();
	return CtrTest_Summary();
}
