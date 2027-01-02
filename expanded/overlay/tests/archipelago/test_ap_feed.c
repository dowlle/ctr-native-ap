// Exercise the real receipt queue and Expanded announcement drawer together.
// Replace only network metadata, dot lights, and the final text primitive.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>
#include <game/UI/UI_Lerp2D.c>
#include <game/UI/UI_Chaos.c>
#include <game/UI/UI_RaceFlow.c>

struct sData sdata_static;
struct Data data;
static RECT resultPanel;
static int panels;
void RECTMENU_DrawInnerRect(RECT *rect, int type, u32 *ot)
{
	(void)type;
	(void)ot;
	resultPanel = *rect;
	++panels;
}
b32 MainGameEnd_IsCoopRace(struct GameTracker *g) { return g->numPlyrCurrGame == 2; }
void DecalFont_DrawLine(char *str, s16 x, s16 y, s16 font, s16 flags)
{
	(void)str;
	(void)x;
	(void)y;
	(void)font;
	(void)flags;
	CtrTest_Bail("unexpected challenge error");
}
enum { UNSCOUTED = 99 };
static bool scoutReady;
static unsigned sentFlags;
static bool checked[128];
static int cues, sends;
int OtherFX_Play(u32 sound, int flags)
{
	CTR_TEST_CHECK(sound == 0x41 && flags == 1, "native AP's cue");
	++cues;
	return 0;
}
int ap_net_location_exists(long long code) { return code > 0 && code < 128; }
int ap_net_location_checked(long long code) { return code > 0 && code < 128 && checked[code]; }
static bool friendGame; // player 2 has CTR as well
static long long scoutItem;
static const char *scoutName = "WUMPA FRUIT", *itemName, *senderName = "PLAYER2";
int ap_net_player_is_ctr(int player) { return player == 1 || friendGame; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags)
{
	if (code == UNSCOUTED && !scoutReady) { return 0; }
	if (flags) { *flags = sentFlags; }
	*player = code == 42 ? 1 : 2;
	*item = scoutItem;
	return 1;
}
int ap_net_scout_text(long long code, char *item, int n, char *owner, int m)
{
	(void)code;
	snprintf(item, n, "%s", scoutName);
	snprintf(owner, m, "PLAYER2");
	return 1;
}
AP_WumpaShopConfig ctr_wumpa_shop;
int ap_net_wumpa_ready(void) { return 1; }
static const char *combined; // what a combined racer item brought, or none
bool ArchipelagoKart_CombinedText(long long item, char *text, int size)
{
	(void)item;
	if (combined) { snprintf(text, size, "%s", combined); }
	return combined != NULL;
}
long long ap_net_wumpa_balance(void) { return 77; }
long long ap_net_wumpa_lifetime(void) { return 97; }
static struct GameTracker game;
static struct Driver racer;
static struct DB buffer;
static int draws;
static int trapMS;
static int activeTimers = 1;
static int connected = 1, doors = 1;
int ap_net_is_connected(void) { return connected; }
// The transport marks a check at once while the line is up, and holds it otherwise.
void ap_net_send_location(long long code) { ++sends; if (connected && ap_net_location_exists(code)) { checked[code] = true; } }
int ap_content_plan_active(void) { return 1; }
uint64_t ap_content_plan_epoch(void) { return 1; }
const ctr_content_pad *ap_content_plan_pad(int physical) { (void)physical; return NULL; }
int ap_net_doors_ready(void) { return doors; }
int ap_net_status(void) { return 0; }
const char *ap_net_last_error(void) { return ""; }
int AP_TrapNextTimer(int *cursor, int *remainingMs)
{
	if (!trapMS || (*cursor)++ >= activeTimers) { return -1; }
	*remainingMs = trapMS * *cursor;
	return AP_TRAP_LOWGRAV;
}
static struct Draw
{
	int x, y, font, flags, scale;
	char text[200];
	u32 *ot;
} draw[AP_FEED_MAX_VISIBLE + 6];

static int senderSlot = 2;
static const char *checkTitle = "Hit Crash Bandicoot";
static ctr_content_hidden hidden;
static ctr_tracker_route route = {.node = 6};
int ap_net_recv_batch_player(int pos) { return senderSlot; }
const char *ap_content_plan_check_title(int64_t code) { return code == 42 ? checkTitle : NULL; }
const ctr_content_hidden *ap_content_plan_hidden(void) { return &hidden; }
const ctr_tracker_route *ap_content_plan_routes(int64_t code, int *count) { *count = 1; return &route; }
int ap_net_discovered(int id) { return 0; }
int ap_net_self_slot(void) { return 1; }
unsigned ap_net_recv_batch_flags(int pos) { return (unsigned)pos; }
static long long receiptLocation = 42;
long long ap_net_recv_batch_location(int pos) { return pos < 0 ? 0 : receiptLocation; }

int ap_net_item_text(long long item, int sender, char *out, int size, char *from, int fromSize)
{
	if (itemName) { snprintf(out, size, "%s", itemName); }
	else { snprintf(out, size, "ITEM %lld", item); }
	snprintf(from, fromSize, "%s", senderName);
	if (item == 9)
	{
		memset(out, 'X', size - 1);
		out[size - 1] = 0;
		memset(from, 'Y', fromSize - 1);
		from[fromSize - 1] = 0;
	}
	return 1;
}

bool DotLights_GetBounds(struct GameTracker *g, int player, s32 timer, RECT *bounds) { return false; }
s32 DecalFont_GetLineWidth(char *text, s16 font) { return (s32)strlen(text) * (font == FONT_SMALL ? 8 : 20); }
void DecalFont_DrawLineScaledOT(char *text, s16 x, s16 y, s16 font, s16 flags, s32 scale, u32 *ot)
{
	if (draws >= (int)len(draw)) { CtrTest_Bail("duplicate feed rows"); }
	// JUSTIFY_CENTER is bit 15 of the signed renderer argument.
	draw[draws] = (struct Draw){x, y, font, (u16)flags, scale, "", ot};
	snprintf(draw[draws++].text, sizeof(draw[0].text), "%s", text);
}

static void Frame(void)
{
	++sdata->frameCounter;
	draws = 0;
	UI_ArchipelagoFeed_Draw(&game);
}

static void ServerGrants(void)
{
	HostFeedReset();
	senderSlot = 0;
	receiptLocation = -1;
	s_ap.feedLive = false;
	HostReceipt(2, AP_ITEM_FLAG_PROGRESSION);
	s_ap.feedLive = true;
	receiptLocation = -2;
	HostReceipt(2, AP_ITEM_FLAG_PROGRESSION);
	CTR_TEST_CHECK_EQ(s_ap.feed.qcount, 0, "inventory and replayed grants stay silent");
	receiptLocation = -1;
	HostReceipt(2, AP_ITEM_FLAG_PROGRESSION);
	Frame();
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "ITEM 2"), "live server send names only the item");
	HostFeedReset();
	senderSlot = 1;
	s_ap.options.feed = AP_SHOW_IMPORTANT;
	HostReceipt(2, 0);
	CTR_TEST_CHECK_EQ(s_ap.feed.qcount, 0, "important hides filler grants");
	HostReceipt(3, AP_ITEM_FLAG_USEFUL);
	for (int i = 0; i < 101; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "ITEM 3"), "getitem has no check title");
	HostFeedReset();
	s_ap.options.feed = AP_SHOW_NONE;
	HostReceipt(2, AP_ITEM_FLAG_PROGRESSION);
	CTR_TEST_CHECK_EQ(s_ap.feed.qcount, 0, "off hides live grants");
	s_ap.options.feed = AP_SHOW_ALL;
	senderSlot = 2;
	receiptLocation = 42;
}

static void LocalReceipts(void)
{
	HostFeedReset();
	senderSlot = 1;
	HostReceipt(2, AP_ITEM_FLAG_PROGRESSION);
	Frame();
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "ITEM 2"), "source stays out of the centre banner");
	for (int i = 0; i < 100; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "ITEM 2 - HIT CRASH BANDICOOT"), "docked receipt names a local hit");
	HostFeedReset();
	checkTitle = "Tiny Arena: Reach 10 Wumpa";
	HostReceipt(5, 0);
	Frame();
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "ITEM 5 - REACH 10 WUMPA"), "action alone identifies a Wumpa check");
	checkTitle = "Tiny Arena: Item Box 2";
	HostReceipt(5, 0);
	Frame();
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "2 ITEM 5 - 2 CHECKS"), "merged filler never credits a single source");
	HostFeedReset();
	hidden.present = hidden.pad[6] = 1;
	checkTitle = "Hidden Garage";
	HostReceipt(5, 0);
	Frame();
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "ITEM 5"), "hidden names never reach a docked receipt");
	HostFeedReset();
	hidden.pad[6] = 0;
	hidden.leg[6] = 1;
	route.leg = 1;
	HostReceipt(5, 0);
	Frame();
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "ITEM 5"), "undiscovered cup leg stays hidden");
	HostFeedReset();
	hidden = (ctr_content_hidden){0};
	checkTitle = "Hit @A Very Long Racer Name With Many Words";
	HostReceipt(5, 0);
	Frame();
	CTR_TEST_CHECK(draws == 1 && strlen(draw[0].text) == 40 && !strchr(draw[0].text, '@') && strstr(draw[0].text, "..."),
	               "long check names fit the dock without controller glyphs");
	HostFeedReset();
	senderSlot = 2;
}

// What the player reads for one received upgrade, from the packet to the font.
static const char *Received(long long item, const char *name, const char *sender)
{
	HostFeedReset();
	itemName = name;
	senderName = sender;
	HostReceipt(item, AP_ITEM_FLAG_USEFUL);
	Frame();
	itemName = NULL;
	senderName = "PLAYER2";
	CTR_TEST_CHECK(draws == 1 && strlen(draw[0].text) <= 30, "one line of at most 30 glyphs");
	return draw[0].text;
}

static void UpgradeNames(void)
{
	const long long velo = AP_CUSTOM_RACER_ITEM_BASE + 16 * 70;
	CTR_TEST_CHECK(!strcmp(Received(AP_FIRE_ITEM_FIRST + 6, "Progressive Blue Fire (Ripper Roo)", "PLAYER2"), "ROO BLUE FIRE+ FROM PLAYER2"), "the reported name");
	CTR_TEST_CHECK(!strcmp(Received(AP_SLIDE_ITEM_FIRST + 10, "Progressive Powerslide (Dingodile)", "BOB"), "DINGODILE SLIDE+ FROM BOB"), "a slide upgrade");
	CTR_TEST_CHECK(!strcmp(Received(AP_FIRE_ITEM_SHARED, "Progressive Blue Fire", "PLAYER2"), "BLUE FIRE+ FROM PLAYER2"), "a shared upgrade");
	CTR_TEST_CHECK(!strcmp(Received(AP_FIRE_ITEM_FIRST + 10, "Progressive Blue Fire (Dingodile)", "AVERYLONGNAME"), "DINGODI. FIRE+ FROM AVERYLO..."), "both names are long");
	CTR_TEST_CHECK(!strcmp(Received(velo + AP_CUSTOM_RACER_ITEM_BOOST, "Progressive Boost (Emperor Velo XVII)", "AVERYLONGNAME"), "EMPERO. BOOST+ FROM AVERYLO..."), "a custom racer keeps the upgrade");
	CTR_TEST_CHECK(!strcmp(Received(velo + AP_CUSTOM_RACER_ITEM_FIRE, "Progressive Blue Fire (Emperor Velo XVII)", "BOB"), "EMPEROR VELO X. FIRE+ FROM BOB"), "and as much of its name as fits");
	CTR_TEST_CHECK(!strcmp(Received(velo + AP_CUSTOM_RACER_ITEM_FIRE,
		"Progressive Blue Fire (ABCDEFGHIJKLMNOPABCDEFGHIJKLMNOPABCDEFGHIJKLMNOPABCDEFGHIJKLMNOP)", "AVERYLONGNAME"),
		"ABCDEFG. FIRE+ FROM AVERYLO..."), "a 64-byte racer name keeps the received upgrade");

	// A combined item names its gain. Senders of 3, 7 and 10 letters leave 21, 17 and 14 glyphs.
	static const char *const senders[] = {"BOB", "PLAYER2", "TENLETTERS"};
	static const struct { const char *text, *shown[3]; } gains[] = {
		{"POLAR UNLOCKED", {"POLAR UNLOCKED", "POLAR UNLOCKED", "POLAR UNLOCKED"}},
		{"POLAR GETS BOOST", {"POLAR GETS BOOST", "POLAR GETS BOOST", "POLAR BOOST"}},
		{"POLAR GETS USF", {"POLAR GETS USF", "POLAR GETS USF", "POLAR GETS USF"}},
		{"POLAR GETS SLIDE BOOST 2", {"POLAR SLIDE BOOST 2", "POLAR SLIDE 2", "POLAR SLIDE 2"}},
		{"POLAR GETS BLUE FIRE", {"POLAR GETS BLUE FIRE", "POLAR BLUE FIRE", "POLAR FIRE"}},
		{"POLAR GETS SUPER PAD FIRE", {"POLAR SUPER FIRE", "POLAR SUPER FIRE", "POL. SUP. FIRE"}},
		{"POLAR GETS ALL PAD FIRE", {"POLAR ALL FIRE", "POLAR ALL FIRE", "POLAR ALL FIRE"}},
		{"N. TROPY GETS SUPER PAD FIRE", {"N. TROPY SUPER FIRE", "TROPY SUP. FIRE", "TRO. SUP. FIRE"}},
		{"DINGODILE GETS SLIDE BOOST 4", {"DINGODILE SLIDE 4", "DINGODILE SLIDE 4", "DINGO. SLIDE 4"}},
		{"DINGODILE UNLOCKED", {"DINGODILE UNLOCKED", "DINGODI. UNLOCKED", "DING. UNLOCKED"}},
	};
	for (size_t i = 0; i < len(gains); ++i)
	{
		for (size_t s = 0; s < len(senders); ++s)
		{
			char want[64];
			combined = gains[i].text;
			snprintf(want, sizeof(want), "%s FROM %s", gains[i].shown[s], senders[s]);
			const char *got = Received(1, "Progressive", senders[s]);
			if (strcmp(got, want)) { printf("got \"%s\", want \"%s\"\n", got, want); }
			CTR_TEST_CHECK(!strcmp(got, want), "a combined upgrade says what it brought");
		}
	}
	combined = NULL;

	// The same item among the results, for a player with and without CTR.
	game.gameMode1 = ADVENTURE_MODE | END_OF_RACE;
	s_ap.attached = true;
	s_ap.sent.count = 1;
	s_ap.sent.codes[0] = 43;
	scoutItem = AP_FIRE_ITEM_FIRST + 6;
	scoutName = "Progressive Blue Fire (Ripper Roo)";
	friendGame = true;
	draws = 0;
	UI_ArchipelagoResults_Draw(&game);
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "SENT ROO BLUE FIRE+ TO PLAYER2"), "short name in the results");
	friendGame = false;
	scoutName = "Hookshot";
	draws = 0;
	UI_ArchipelagoResults_Draw(&game);
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "SENT HOOKSHOT TO PLAYER2"), "another game's item keeps its own name");
	scoutItem = 0;
	scoutName = "WUMPA FRUIT";
	s_ap.sent.count = 0;
	s_ap.attached = false;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	HostFeedReset();
	draws = 0;
}

static void ResultFooter(void)
{
	SVec2 prompt;
	struct RectMenu menu = {0};
	data.font_charPixHeight[FONT_SMALL] = 8;
	data.font_charPixHeight[FONT_BIG] = 17;
	game.gameMode1 = ADVENTURE_MODE | END_OF_RACE;
	s_ap.attached = true;
	UI_RaceEnd_SetMenuLayout(&menu, &prompt);
	UI_ArchipelagoResults_Draw(&game);
	CTR_TEST_CHECK(!panels && !draws && prompt.y == 190 && menu.posY_curr == 180, "no checks leave the original layout intact");
	s_ap.sent.count = 2;
	s_ap.sent.codes[0] = 42;
	s_ap.sent.codes[1] = 43;
	UI_RaceEnd_SetMenuLayout(&menu, &prompt);
	UI_ArchipelagoResults_Draw(&game);
	CTR_TEST_CHECK(panels == 1 && draws == 1 && !strcmp(draw[0].text, "1/2  YOU FOUND WUMPA FRUIT"), "first reward at finish");
	CTR_TEST_CHECK(resultPanel.y + resultPanel.h <= SCREEN_HEIGHT - 4 && draw[0].y >= resultPanel.y &&
	               draw[0].y + data.font_charPixHeight[FONT_SMALL] <= resultPanel.y + resultPanel.h,
	               "the entire reward and its panel fit the 216-row display");
	CTR_TEST_CHECK(prompt.y + data.font_charPixHeight[FONT_BIG] < resultPanel.y &&
	               menu.posY_curr + 24 < resultPanel.y, "continue and both retry rows stay clear of the footer");
	sdata->frameCounter += 90;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_CUP;
	game.hudFlags = HUD_FLAG_CUP_STANDINGS;
	UI_ArchipelagoResults_Draw(&game);
	CTR_TEST_CHECK(panels == 2 && draws == 2 && !strcmp(draw[1].text, "2/2  SENT WUMPA FRUIT TO PLAYER2"),
	               "cup standings rotate to the next reward with its recipient");
	game.numPlyrCurrGame = 2;
	UI_ArchipelagoResults_Draw(&game);
	CTR_TEST_CHECK(panels == 2 && draws == 2 && !UI_ArchipelagoResults_Inset(&game), "no footer in split screen");
	game.numPlyrCurrGame = 1;
	game.hudFlags = 0;
	s_ap.sent.count = 0;
	s_ap.attached = false;
	sdata->frameCounter = 0;
	draws = 0;
}

static void Frames(int count) { while (count--) { Frame(); } }

static void Begin(int mode, struct APOptions options)
{
	HostFeedReset();
	memset(checked, 0, sizeof(checked));
	scoutReady = false;
	s_ap.attached = s_ap.ready = s_ap.feedLive = true;
	s_ap.sent.count = 0;
	ArchipelagoSession_ApplyOptions(options);
	game.gameMode1 = mode;
	game.hudFlags = 0;
	racer.actionsFlagSet = 0;
	sentFlags = 0;
	connected = doors = 1;
	cues = sends = 0;
	senderSlot = 2;
}

enum { RACE = ADVENTURE_MODE, HUB = ADVENTURE_MODE | ADVENTURE_ARENA };

static void RaceCue(void)
{
	CTR_TEST_SECTION("the race cue");
	static const struct { unsigned flags; int all, important; } kinds[] = {
		{AP_ITEM_FLAG_PROGRESSION, 1, 1}, {AP_ITEM_FLAG_USEFUL, 1, 1}, {AP_ITEM_FLAG_TRAP, 1, 1}, {0, 1, 0}};
	for (int own = 0; own < 2; ++own)
	{
		for (size_t i = 0; i < len(kinds); ++i)
		{
			for (int feed = AP_SHOW_ALL; feed <= AP_SHOW_NONE; ++feed)
			{
				Begin(RACE, (struct APOptions){.feed = feed});
				senderSlot = own ? 1 : 2;
				HostReceipt(20 + (int)i, (int)kinds[i].flags);
				Frames(40);
				CTR_TEST_CHECK_EQ(cues, feed == AP_SHOW_ALL ? kinds[i].all : feed == AP_SHOW_IMPORTANT ? kinds[i].important : 0,
				                  "one cue for each item the filter shows, own or remote");
			}
		}
	}
	Begin(RACE, (struct APOptions){0});
	for (int i = 0; i < 5; ++i) { HostReceipt(30, 0); }
	Frames(40);
	CTR_TEST_CHECK(cues == 1 && draws == 1 && !strncmp(draw[0].text, "5 ITEM 30", 9), "grouped filler plays once");
	HostReceipt(30, 0);
	Frames(5);
	CTR_TEST_CHECK(cues == 1 && !strncmp(draw[0].text, "6 ITEM 30", 9), "a copy joining a visible row stays silent");
	HostReceipt(31, AP_ITEM_FLAG_TRAP);
	HostReceipt(32, AP_ITEM_FLAG_TRAP);
	Frames(AP_FEED_STAGGER_FRAMES + 1);
	CTR_TEST_CHECK_EQ(cues, 2, "the next row brings its own cue");
	Frames(5);
	CTR_TEST_CHECK_EQ(cues, 2, "a burst is spaced by the promotion stagger");
	Frames(20);
	CTR_TEST_CHECK_EQ(cues, 3, "and no row is skipped");

	Begin(RACE, (struct APOptions){.muteCue = 1});
	HostReceipt(33, AP_ITEM_FLAG_PROGRESSION);
	Frames(20);
	CTR_TEST_CHECK(!cues && draws == 1, "cue off keeps the row");

	Begin(HUB, (struct APOptions){0});
	HostReceipt(34, AP_ITEM_FLAG_PROGRESSION);
	Frames(20);
	CTR_TEST_CHECK(!cues && draws == 1, "the hub shows the item without the cue");
	game.gameMode1 = RACE;
	Frames(20);
	CTR_TEST_CHECK_EQ(cues, 0, "a row carried from the hub into a race never plays late");

	Begin(RACE, (struct APOptions){0});
	sdata->pause_state = 1;
	HostReceipt(35, AP_ITEM_FLAG_PROGRESSION);
	Frames(20);
	CTR_TEST_CHECK(!cues && !draws, "a paused race waits");
	sdata->pause_state = 0;
	Frame();
	CTR_TEST_CHECK_EQ(cues, 1, "and plays with the row");

	Begin(RACE, (struct APOptions){0});
	s_ap.feedLive = false;
	HostReceipt(36, AP_ITEM_FLAG_PROGRESSION);
	s_ap.feedLive = true;
	HostReceipt(36, -1);
	Frames(20);
	CTR_TEST_CHECK(!cues && !draws, "neither the replay nor a synthetic grant plays");
}

static void LiveSends(void)
{
	CTR_TEST_SECTION("the live row keeps the recipient's game and upgrade");
	Begin(RACE, (struct APOptions){.feed = AP_SHOW_ALL});
	draws = 0;
	UI_Chaos_DrawNoticeLabel(&game, "SMALL WUMPA BUNDLE TO PLAYER2", WHITE, false, 0, 110, FONT_SMALL, 376);
	CTR_TEST_CHECK(draws == 1 && draw[0].x == 392 && draw[0].scale == FP(1.0), "lower rows leave room for the minimap");
	draws = 0;
	friendGame = true;
	scoutItem = AP_CUSTOM_RACER_ITEM_BASE + 16 * 70 + AP_CUSTOM_RACER_ITEM_FIRE;
	scoutName = "Progressive Blue Fire (Emperor Velo XVII)";
	HostSendCheck(50);
	Frames(20);
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "EMPEROR VELO. FIRE+ TO PLAYER2"), "custom upgrade fits a live send");
	CTR_TEST_CHECK(draw[0].scale == FP(1.0), "sent text keeps full-size small glyphs at original resolution");
	Begin(RACE, (struct APOptions){.feed = AP_SHOW_ALL});
	scoutName = "Progressive Blue Fire (ABCDEFGHIJKLMNOPABCDEFGHIJKLMNOPABCDEFGHIJKLMNOPABCDEFGHIJKLMNOP)";
	HostSendCheck(50);
	Frames(20);
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "ABCDEFGHIJKL. FIRE+ TO PLAYER2"), "a 64-byte racer name keeps the sent upgrade");
	Begin(RACE, (struct APOptions){.feed = AP_SHOW_ALL});
	friendGame = false;
	scoutItem = AP_FIRE_ITEM_FIRST + 6;
	scoutName = "Hookshot";
	HostSendCheck(50);
	Frames(20);
	CTR_TEST_CHECK(draws == 1 && !strcmp(draw[0].text, "HOOKSHOT TO PLAYER2"), "a foreign id never becomes a CTR upgrade");
	scoutItem = 0;
	scoutName = "WUMPA FRUIT";
	CTR_TEST_SECTION("a check for another player");
	static const struct { unsigned flags; int color; bool important; } kinds[] = {
		{AP_ITEM_FLAG_PROGRESSION, N_GIN_PURPLE, true}, {AP_ITEM_FLAG_USEFUL, CRASH_BLUE, true},
		{AP_ITEM_FLAG_TRAP, CORTEX_RED, true}, {0, POLAR_CYAN, false}};
	for (size_t i = 0; i < len(kinds); ++i)
	{
		for (int feed = AP_SHOW_ALL; feed <= AP_SHOW_NONE; ++feed)
		{
			for (int hub = 0; hub < 2; ++hub)
			{
				Begin(hub ? HUB : RACE, (struct APOptions){.feed = feed});
				sentFlags = kinds[i].flags;
				HostSentAdd(50);
				HostSendCheck(50);
				Frames(20);
				const bool shown = feed == AP_SHOW_ALL || (feed == AP_SHOW_IMPORTANT && kinds[i].important);
				CTR_TEST_CHECK(draws == shown && sends == 1 && s_ap.sent.count == 1, "the filter decides the row, never the check or the results");
				CTR_TEST_CHECK(!shown || (!strcmp(draw[0].text, "WUMPA FRUIT TO PLAYER2") && draw[0].font == FONT_SMALL &&
				               draw[0].flags == (JUSTIFY_RIGHT | kinds[i].color)), "a compact row names the item and its owner");
				CTR_TEST_CHECK_EQ(cues, 0, "the cue belongs to received items");
			}
		}
	}
	Begin(RACE, (struct APOptions){0});
	HostSendCheck(42);
	HostSendCheck(UNSCOUTED);
	HostSendCheck(200);
	checked[51] = true;
	HostSendCheck(51);
	Frames(20);
	CTR_TEST_CHECK(!draws && !s_ap.feed.qcount, "own, unscouted, absent and already sent checks add no row");
	HostSendCheck(50);
	HostSendCheck(50);
	Frames(20);
	HostSendCheck(50);
	Frames(20);
	CTR_TEST_CHECK(draws == 1 && !s_ap.feed.qcount, "a retry never repeats a row");

	Begin(HUB, (struct APOptions){0});
	AP_FeedLinesEnqueue(&s_ap.feed, "TRACK: GOT CTR LETTERS", AP_ITEM_CLASS_USEFUL, 1);
	sentFlags = AP_ITEM_FLAG_PROGRESSION;
	HostSendCheck(50);
	Frames(20);
	int rows = 0;
	for (int i = 0; i < draws; ++i) { rows += draw[i].font == FONT_SMALL && strstr(draw[i].text, " TO ") != NULL; }
	CTR_TEST_CHECK(draws == 2 && rows == 1, "a sent row stays compact beside a notice banner");

	Begin(RACE, (struct APOptions){0});
	HostReceipt(60, 0);
	HostSendCheck(50);
	HostReceipt(60, 0);
	Frames(40);
	CTR_TEST_CHECK(draws == 2 && !strncmp(draw[0].text, "2 ITEM 60", 9) && cues == 1, "a send does not split grouped receipts");
	ArchipelagoSession_ApplyOptions((struct APOptions){.feed = AP_SHOW_IMPORTANT});
	Frame();
	CTR_TEST_CHECK(!draws, "switching to Important clears filler rows of both kinds");
}

static void SendsAndResults(void)
{
	CTR_TEST_SECTION("sent rows and the results");
	char line[160];
	Begin(RACE, (struct APOptions){0});
	HostSentAdd(50);
	HostSendCheck(50);
	Frames(20);
	CTR_TEST_CHECK(draws == 1, "seen during the lap");
	racer.actionsFlagSet = ACTION_RACE_FINISHED;
	HostSentAdd(51);
	HostSendCheck(51);
	HostSentAdd(52);
	HostSendCheck(52);
	Frame();
	CTR_TEST_CHECK(!draws, "the finish holds the feed");
	game.gameMode1 = RACE | END_OF_RACE;
	CTR_TEST_CHECK(ArchipelagoSession_SentLine(0, NULL, 0, 0) == 3, "count without drawing");
	for (int size = 0; size <= AP_RESULT_MIN_GLYPHS; ++size)
	{
		memset(line, '!', sizeof(line));
		CTR_TEST_CHECK(ArchipelagoSession_SentLine(0, line, size, 80) == 3 && (!size || !*line) && line[size] == '!',
		               "an undersized results buffer gets no row");
	}
	CTR_TEST_CHECK(ArchipelagoSession_SentLine(0, line, AP_RESULT_MIN_GLYPHS + 1, 80) == 3 &&
	               !strcmp(line, "SENT WUMPA FRUIT TO PLAYER2"), "minimum results buffer includes the recipient");
	CTR_TEST_CHECK(ArchipelagoSession_SentLine(0, line, sizeof(line), sizeof(line)) == 3 && !strcmp(line, "SENT WUMPA FRUIT TO PLAYER2"), "results list all three");
	ArchipelagoSession_SentLine(1, line, sizeof(line), sizeof(line));
	ArchipelagoSession_SentLine(2, line, sizeof(line), sizeof(line));
	ArchipelagoSession_SentLine(1, line, sizeof(line), sizeof(line));
	CTR_TEST_CHECK(s_ap.feed.qcount == 2 && !s_ap.feed.vcount, "cycling results keeps only unseen sends queued");
	racer.actionsFlagSet = 0;
	game.gameMode1 = HUB;
	Frames(30);
	CTR_TEST_CHECK(draws == 2 && s_ap.feed.vis[0].sentLocation == 51 && s_ap.feed.vis[1].sentLocation == 52,
	               "each finish check gets one live row in order, without repeating the mid-race send");
	CTR_TEST_CHECK(draws == 2 && !strcmp(draw[0].text, "WUMPA FRUIT TO PLAYER2") &&
	               !strcmp(draw[1].text, "WUMPA FRUIT TO PLAYER2") && !cues,
	               "identical items from distinct checks both show the recipient without a sound");
}

static void Reconnect(void)
{
	CTR_TEST_SECTION("a lost connection");
	Begin(RACE, (struct APOptions){0});
	HostSendCheck(50);
	HostReceipt(61, AP_ITEM_FLAG_PROGRESSION);
	HostReceipt(62, AP_ITEM_FLAG_TRAP);
	AP_FeedLinesTrapGrouped(&s_ap.feed, AP_TRAP_LOWGRAV, 0, 1, AP_FEED_TRAP_INCOMING, "MOON GRAVITY INCOMING", AP_ITEM_CLASS_TRAP, 1);
	racer.actionsFlagSet = ACTION_RACE_FINISHED;
	Frame();
	racer.actionsFlagSet = 0;
	connected = 0;
	s_ap.ready = false;
	HostSendCheck(51);
	HostSendCheck(51);
	Frames(20);
	CTR_TEST_CHECK(!ArchipelagoSession_FeedLine(0, NULL) && cues == 0, "nothing shows or plays while the line is down");
	// What the receipt reset of a reconnect does.
	s_ap.feedLive = false;
	AP_FeedLinesKeepUnseen(&s_ap.feed, AP_ITEM_CLASS_TRAP);
	connected = 1;
	s_ap.ready = true;
	HostReceipt(61, AP_ITEM_FLAG_PROGRESSION);
	s_ap.feedLive = true;
	checked[51] = true; // the transport resent it
	HostSendCheck(51);
	Frames(60);
	CTR_TEST_CHECK(s_ap.feed.vcount == 3 && s_ap.feed.vis[0].receiptItem == 61 && s_ap.feed.vis[1].sentLocation == 50 &&
	               s_ap.feed.vis[2].sentLocation == 51 && cues == 1,
	               "the unseen receipt and both unseen sends appear once, without the replay or a stale trap");
	Frames(600);
	CTR_TEST_CHECK(!s_ap.feed.vcount && !s_ap.feed.qcount && cues == 1, "and never again");
	Begin(RACE, (struct APOptions){0});
	HostReceipt(63, 0);
	AP_FeedLinesKeepUnseen(&s_ap.feed, AP_ITEM_CLASS_TRAP);
	HostReceipt(63, 0);
	HostReceipt(63, 0);
	Frames(40);
	CTR_TEST_CHECK(s_ap.feed.vcount == 2 && s_ap.feed.vis[0].copies == 1 && s_ap.feed.vis[1].copies == 2 &&
	               s_ap.feed.vis[0].receiptID != s_ap.feed.vis[1].receiptID, "a kept receipt never merges with a new one");
	Frames(4);
	AP_FeedLinesKeepUnseen(&s_ap.feed, AP_ITEM_CLASS_TRAP);
	Frames(40);
	CTR_TEST_CHECK(!s_ap.feed.vcount, "a receipt already on screen is not shown again");
	ArchipelagoSession_SetFeedEnabled(0);
	CTR_TEST_CHECK(!s_ap.feed.vcount && !s_ap.feed.qcount, "feed off clears it");
	Begin(RACE, (struct APOptions){0});
	for (int i = 1; i < 128; ++i) { if (i != 42 && i != UNSCOUTED) { HostSendCheck(i); } }
	CTR_TEST_CHECK(s_ap.feed.qcount == AP_FEED_NORMAL_LIMIT && s_ap.feed.qcount < AP_FEED_QUEUE_MAX, "a flood respects the ring limit");
	int expected = 1, last = 0;
	bool ordered = true;
	for (int tick = 0; tick < 10000; ++tick)
	{
		Frame();
		if (!s_ap.feed.vcount) { continue; }
		int code = s_ap.feed.vis[s_ap.feed.vcount - 1].sentLocation;
		if (code == last) { continue; }
		if (expected == 42 || expected == UNSCOUTED) { ++expected; }
		if (code != expected++) { ordered = false; }
		last = code;
	}
	CTR_TEST_CHECK(ordered && expected == 128 && sends == 125 && !cues, "all 125 sends display in order with no extra network checks or sounds");
	Begin(RACE, (struct APOptions){0});
	HostSendCheck(UNSCOUTED);
	Frames(30);
	CTR_TEST_CHECK(!s_ap.feed.vcount, "wait for scout data");
	scoutReady = true;
	Frames(30);
	CTR_TEST_CHECK(s_ap.feed.vcount == 1 && s_ap.feed.vis[0].sentLocation == UNSCOUTED && sends == 1 && !cues, "late scout displays once without resending");
	for (int i = 1; i < 40; ++i) { HostSendCheck(i); }
	ArchipelagoSession_ApplyOptions((struct APOptions){.feed = AP_SHOW_IMPORTANT});
	ArchipelagoSession_ApplyOptions((struct APOptions){.feed = AP_SHOW_ALL});
	Frames(30);
	CTR_TEST_CHECK(!s_ap.feed.vcount && !s_ap.feed.qcount, "filtered filler stays cleared");
	Begin(RACE, (struct APOptions){0});
	HostSendCheck(UNSCOUTED);
	ArchipelagoSession_ApplyOptions((struct APOptions){.feed = AP_SHOW_NONE});
	scoutReady = true;
	ArchipelagoSession_ApplyOptions((struct APOptions){.feed = AP_SHOW_ALL});
	Frames(30);
	CTR_TEST_CHECK(!s_ap.feed.vcount && !s_ap.feed.qcount, "off discards pending sends");
	Begin(RACE, (struct APOptions){0});
}

// Sends must not hold back what happens to the player.
static void SendBurst(void)
{
	CTR_TEST_SECTION("urgent notices in a burst of sends");
	enum { SOON = 4 * AP_FEED_STAGGER_FRAMES };
	Begin(RACE, (struct APOptions){0});
	int seen[128] = {0}, dwell[128] = {0}, order = 0, queued = 0;
	bool ordered = true, receipt = false, trap = false, death = false, letters = false;
	for (int i = 1; i < 128; ++i) { if (i != 42 && i != UNSCOUTED) { HostSendCheck(i); ++queued; } }
	for (int tick = 0; tick < 12000; ++tick)
	{
		if (tick == 300)
		{
			HostReceipt(70, AP_ITEM_FLAG_PROGRESSION);
			AP_FeedLinesTrapGrouped(&s_ap.feed, AP_TRAP_LOWGRAV, 0, 1, AP_FEED_TRAP_INCOMING, "MOON GRAVITY INCOMING", AP_ITEM_CLASS_TRAP, 1);
			AP_FeedDeathLinkLine("BOB FELL OFF", 0);
			AP_FeedLinesEnqueueNotice(&s_ap.feed, "CORTEX CASTLE: ALL LETTERS", AP_ITEM_CLASS_USEFUL, 1, 1);
		}
		Frame();
		for (int row = 0; row < s_ap.feed.vcount; ++row)
		{
			const AP_FeedLine *line = &s_ap.feed.vis[row];
			const int code = (int)line->sentLocation;
			if (code && !dwell[code]) { ordered &= code > order; order = code; }
			if (code) { ++dwell[code]; seen[code] += line->framesLeft == AP_FEED_LIFETIME_FRAMES; }
			receipt |= line->receiptItem == 70;
			trap |= line->trapEffect == AP_TRAP_LOWGRAV;
			death |= !strcmp(line->text, "BOB FELL OFF");
			letters |= line->reconnectHeld;
		}
		if (tick == 300 + SOON) { CTR_TEST_CHECK(receipt && trap && death, "a receipt, a trap warning and a death pass the sends"); }
	}
	int once = 0, shortest = AP_FEED_LIFETIME_FRAMES;
	for (int i = 1; i < 128; ++i)
	{
		once += seen[i] == 1;
		if (dwell[i] && dwell[i] < shortest) { shortest = dwell[i]; }
	}
	CTR_TEST_CHECK(once == queued && ordered && sends == queued, "all 125 sends still show once, in order");
	CTR_TEST_CHECK(letters, "a letter notice behind the title shows as well");
	CTR_TEST_CHECK(shortest >= (AP_FEED_MAX_VISIBLE - 1) * AP_FEED_STAGGER_FRAMES, "a send that makes room was readable");
	CTR_TEST_CHECK(!s_ap.feed.qcount && !s_ap.pendingSends.count, "nothing is left over");

	// At its worst: five fresh sends on screen when the warning arrives.
	Begin(RACE, (struct APOptions){0});
	for (int i = 1; i < 40; ++i) { HostSendCheck(i); }
	while (s_ap.feed.vcount < AP_FEED_MAX_VISIBLE) { Frame(); }
	AP_FeedLinesTrapGrouped(&s_ap.feed, AP_TRAP_LOWGRAV, 0, 2, AP_FEED_TRAP_INCOMING, "MOON GRAVITY INCOMING", AP_ITEM_CLASS_TRAP, 1);
	int wait = 0;
	do { Frame(); ++wait; } while (s_ap.feed.vis[s_ap.feed.vcount - 1].trapEffect != AP_TRAP_LOWGRAV && wait < 500);
	CTR_TEST_CHECK(wait <= AP_FEED_STAGGER_FRAMES + 1, "a trap warning shows well within its second");
	CTR_TEST_CHECK_EQ(s_ap.feed.vcount, AP_FEED_MAX_VISIBLE, "in place of one send");

	// Receipts fill the ring. They push sends out of it, never each other.
	Begin(RACE, (struct APOptions){.banners = AP_RACE_COMPACT});
	for (int i = 1; i < 40; ++i) { HostSendCheck(i); }
	for (int i = 0; i < AP_FEED_NORMAL_LIMIT; ++i) { HostReceipt(100 + i, AP_ITEM_FLAG_USEFUL); }
	int receipts = 0, sent = 0, last = 0;
	for (int tick = 0; tick < 5000; ++tick)
	{
		Frame();
		for (int row = 0; row < s_ap.feed.vcount; ++row)
		{
			const AP_FeedLine *line = &s_ap.feed.vis[row];
			if (line->framesLeft != AP_FEED_LIFETIME_FRAMES) { continue; }
			receipts += line->receiptID != 0;
			if (line->sentLocation) { sent += line->sentLocation == ++last; }
		}
	}
	CTR_TEST_CHECK(receipts == AP_FEED_NORMAL_LIMIT && sent == 39 && cues == AP_FEED_NORMAL_LIMIT, "24 receipts and all 39 sends show once, in order");
}

// 15 item boxes are the usual most on one track. The finish pays after them.
static void ManyResults(void)
{
	CTR_TEST_SECTION("results after many item boxes");
	Begin(RACE, (struct APOptions){0});
	for (int i = 1; i <= 15; ++i) { HostSentAdd(i); HostSendCheck(i); }
	const ap_xroute_award award = {.count = 3, .codes = {101, 102, 103}};
	HostSend(&award);
	CTR_TEST_CHECK_EQ(ArchipelagoSession_SentCount(), 18, "three finish checks follow 15 boxes");
	CTR_TEST_CHECK(s_ap.sent.codes[15] == 101 && s_ap.sent.codes[16] == 102 && s_ap.sent.codes[17] == 103, "in the order they paid");
	for (int i = 1; i < 128; ++i) { if (!checked[i]) { HostSentAdd(i); HostSendCheck(i); } }
	CTR_TEST_CHECK(ArchipelagoSession_SentCount() == 127 && AP_RESULT_CHECKS >= 127, "the list has room for a full race");
	Begin(RACE, (struct APOptions){0});
}

int main(void)
{
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.pushBuffer_UI.fadeFromBlack_currentValue = FP(1.0);
	game.numPlyrCurrGame = 1;
	game.drivers[0] = &racer;
	game.backBuffer = &buffer;
	game.elapsedTimeMS = 40;
	ResultFooter();
	game.gameMode1 = ADVENTURE_MODE | END_OF_RACE;
	s_ap.ready = true;
	HostReceipt(1, AP_ITEM_FLAG_PROGRESSION);
	s_ap.feedLive = true;
	HostReceipt(1, -1);
	CTR_TEST_CHECK_EQ(s_ap.feed.qcount, 0, "inventory replay and location zero never announce");
	HostReceipt(2, AP_ITEM_FLAG_PROGRESSION);
	HostReceipt(3, AP_ITEM_FLAG_USEFUL);
	Frame();
	CTR_TEST_CHECK(!draws && s_ap.feed.qcount == 2, "finish screen holds receipts for the hub");
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	struct RectMenu padMenu = {0};
	sdata->ptrDesiredMenu = &padMenu;
	Frame();
	CTR_TEST_CHECK(!draws && s_ap.feed.qcount == 2, "pending pad menu holds both finish receipts");
	sdata->ptrDesiredMenu = NULL;
	Frame();
	CTR_TEST_CHECK(draws == 1 && draw[0].x > SCREEN_WIDTH && draw[0].font == FONT_BIG, "slide in from the right");
	CTR_TEST_CHECK(!strcmp(draw[0].text, "ITEM 2 FROM PLAYER2"), "preserve sender and item");
	for (int i = 0; i < 8; ++i) { Frame(); }
	CTR_TEST_CHECK(draw[0].x == SCREEN_WIDTH / 2 && draw[0].flags == (JUSTIFY_CENTER | N_GIN_PURPLE), "centred progression");
	const int remaining = ArchipelagoSession_FeedNoticeMS(0);
	ArchipelagoSession_FeedLine(0, NULL);
	CTR_TEST_CHECK_EQ(ArchipelagoSession_FeedNoticeMS(0), remaining, "same frame reads do not age twice");
	sdata->ptrActiveMenu = &padMenu;
	for (int i = 0; i < 180; ++i) { Frame(); }
	CTR_TEST_CHECK(!draws && s_ap.feed.qcount == 1 && ArchipelagoSession_FeedNoticeMS(0) == remaining,
	               "an active drive-on menu holds the visible banner and waiting receipt");
	sdata->ptrActiveMenu = NULL;
	sdata->pause_state = 1;
	Frame();
	CTR_TEST_CHECK(!draws && ArchipelagoSession_FeedNoticeMS(0) == remaining, "pause freezes a notice");
	sdata->pause_state = 0;
	for (int i = 0; i < 70; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 1 && draw[0].font == FONT_SMALL && draw[0].x > SCREEN_WIDTH / 2 &&
	               draw[0].x < UI_CHAOS_LIST_RIGHT, "first row slides into its dock before the next banner");
	for (int i = 0; i < 14; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 2 && draw[0].x == UI_CHAOS_LIST_RIGHT && draw[0].scale == FP(1.0) &&
	               draw[0].ot == &buffer.otMem.uiOT[UI_HUD_ORDERING_SLOT_BEHIND_HUD], "docked in the existing Chaos slot");
	CTR_TEST_CHECK(draw[1].font == FONT_BIG && draw[1].flags == (JUSTIFY_CENTER | CRASH_BLUE) &&
	               draw[1].y >= draw[0].y + UI_CHAOS_LIST_ROW_HEIGHT, "queued useful notice clears the previous dock");
	game.gameMode1 = ADVENTURE_MODE;
	Frame();
	CTR_TEST_CHECK(draws == 2 && draw[1].font == FONT_SMALL && draw[1].x == UI_CHAOS_LIST_RIGHT, "driving docks an active banner");
	ArchipelagoSession_ApplyOptions((struct APOptions){.banners = AP_RACE_COMPACT});
	HostReceipt(4, AP_ITEM_FLAG_PROGRESSION);
	for (int i = 0; i < 15; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 3 && draw[2].font == FONT_SMALL, "new progression rides quietly during a race");
	game.gameMode1 |= ADVENTURE_ARENA;
	HostReceipt(5, 0);
	HostReceipt(5, 0);
	HostReceipt(6, AP_ITEM_FLAG_TRAP);
	for (int i = 0; i < 30; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 5 && draw[3].font == FONT_SMALL && !strncmp(draw[3].text, "2 ITEM", 6), "filler groups in the dock");
	for (int i = 1; i < 5; ++i)
	{
		CTR_TEST_CHECK(draw[i].y >= draw[i-1].y + 10, "five docked receipts have separate rows");
	}
	CTR_TEST_CHECK(draw[4].font == FONT_SMALL && draw[4].flags == (JUSTIFY_RIGHT | CORTEX_RED), "trap stays compact");
	CTR_TEST_CHECK_EQ(sdata->chaosRuntime.players[0].numTimed, 0, "announcements never activate Chaos effects");
	HostReceipt(7, AP_ITEM_FLAG_USEFUL);
	ArchipelagoSession_SetFeedEnabled(0);
	HostReceipt(8, AP_ITEM_FLAG_PROGRESSION);
	ArchipelagoSession_SetFeedEnabled(1);
	Frame();
	CTR_TEST_CHECK(!draws && !s_ap.feed.qcount && !s_ap.feedNoticeMS, "toggle clears visible, pending and muted arrivals");
	HostReceipt(9, AP_ITEM_FLAG_PROGRESSION);
	Frame();
	CTR_TEST_CHECK(draws == 1 && strlen(draw[0].text) == 30 && strstr(draw[0].text, "... FROM YYYYYYY...") &&
	               draw[0].scale * DecalFont_GetLineWidth(draw[0].text, FONT_BIG) <= FP(SCREEN_WIDTH - 136),
	               "long item and sender leave the standings clear");
	HostFeedReset();
	Frame();
	CTR_TEST_CHECK(!draws && !s_ap.feedNoticeMS, "stream reset clears an in-flight announcement");
	ServerGrants();
	LocalReceipts();
	UpgradeNames();
	game.gameMode1 = ADVENTURE_MODE;
	ArchipelagoSession_ApplyOptions((struct APOptions){0});
	HostReceipt(10, AP_ITEM_FLAG_USEFUL);
	Frame();
	CTR_TEST_CHECK(draws == 1 && draw[0].font == FONT_BIG, "race useful banner by default");
	for (int i = 0; i < 10; ++i) { Frame(); }
	CTR_TEST_CHECK(draw[0].font == FONT_BIG, "race banner stays visible after one frame");
	HostFeedReset();
	HostReceipt(11, AP_ITEM_FLAG_PROGRESSION);
	Frame();
	const int progressionY = draw[0].y;
	HostReceipt(12, 0);
	for (int i = 0; i < 15; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 2 && draw[1].font == FONT_BIG && draw[1].y == progressionY &&
	               draw[0].y >= progressionY + UI_CHAOS_BANNER_ROW_HEIGHT, "filler docks below a stable progression title");
	s_ap.attached = true;
	trapMS = 1000;
	Frame();
	CTR_TEST_CHECK(draws == 3 && draw[2].y == progressionY && draw[0].x == UI_CHAOS_LIST_RIGHT &&
	               draw[0].y >= progressionY + UI_CHAOS_BANNER_ROW_HEIGHT, "timer clears the standings and title");
	CTR_TEST_CHECK(draw[1].y >= draw[0].y + UI_CHAOS_LIST_ROW_HEIGHT, "receipts start below the active timer");
	HostFeedReset();
	Frame();
	CTR_TEST_CHECK(draws == 1 && draw[0].flags == (JUSTIFY_RIGHT | CORTEX_RED) && draw[0].x == UI_CHAOS_LIST_RIGHT,
	               "trap stays on the right with an empty receipt list");
	ArchipelagoSession_SetFeedEnabled(0);
	Frame();
	CTR_TEST_CHECK(draws == 1 && draw[0].scale > UI_CHAOS_LIST_SCALE && strstr(draw[0].text, "1S"),
	               "feed OFF keeps a readable active timer");
	connected = 0;
	Frame();
	CTR_TEST_CHECK(draws == 2 && strstr(draw[0].text, "BOXES INACTIVE") && draw[0].y == 200,
	               "an outage shows independently of receipts and active timers");
	connected = 1;
	doors = 0;
	Frame();
	CTR_TEST_CHECK(draws == 2 && strstr(draw[0].text, "RECONNECTING"), "hold until the room is ready");
	doors = 1;
	activeTimers = 6;
	sdata->frameCounter = 119;
	Frame();
	CTR_TEST_CHECK(draws == 5 && draw[4].y < 170 && draw[1].y >= draw[0].y + 10, "five spaced timers fit");
	sdata->frameCounter = 179;
	Frame();
	CTR_TEST_CHECK(draws == 1 && strstr(draw[0].text, "6S"), "overflow timers rotate into view");
	activeTimers = 1;
	draws = 0;
	UI_APCenter("1/10 SENT A VERY LONG ~COLORED ITEM NAME TO PLAYER2", 0, 160, WHITE, buffer.otMem.uiOT);
	CTR_TEST_CHECK(strstr(draw[0].text, "...") && strstr(draw[0].text, "PLAYER2") && !strchr(draw[0].text, '~') &&
	               draw[0].scale >= FP(0.8), "bounded results preserve the player name");
	ArchipelagoSession_SetFeedEnabled(1);
	trapMS = 0;
	s_ap.attached = false;
	HostFeedReset();
	ArchipelagoSession_ApplyOptions((struct APOptions){.banners = AP_RACE_PROGRESSION, .feed = AP_SHOW_IMPORTANT});
	HostReceipt(13, 0);
	HostReceipt(14, AP_ITEM_FLAG_PROGRESSION);
	Frame();
	CTR_TEST_CHECK(draws == 1 && draw[0].font == FONT_BIG && s_ap.feed.qcount == 0, "progression only and filler filtered");
	HostFeedReset();
	HostReceipt(15, AP_ITEM_FLAG_USEFUL);
	Frame();
	CTR_TEST_CHECK(draws == 1 && draw[0].font == FONT_SMALL, "useful stays compact on progression only");
	ArchipelagoSession_SetFeedEnabled(0);
	ctr_wumpa_shop.state = AP_WUMPA_SHOP_VALID;
	char bank[64];
	CTR_TEST_CHECK(ArchipelagoSession_RaceBank(bank, sizeof(bank)) && !strcmp(bank,"WUMPA 77  COLLECTED 97"), "wallet independent from kart and feed");
	Frame();
	CTR_TEST_CHECK(draws == 1 && draw[0].y == 200, "race bank draws independently");
	ArchipelagoSession_ApplyOptions((struct APOptions){.hideBank = 1});
	Frame();
	CTR_TEST_CHECK(!draws, "can hide race bank");
	ctr_wumpa_shop.state = 0;
	RaceCue();
	LiveSends();
	SendsAndResults();
	Reconnect();
	SendBurst();
	ManyResults();
	return CtrTest_Summary();
}
