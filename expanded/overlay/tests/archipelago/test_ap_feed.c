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
int ap_net_player_is_ctr(int player) { return player == 1; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags)
{
	(void)flags;
	*player = code == 42 ? 1 : 2;
	*item = 0;
	return 1;
}
int ap_net_scout_text(long long code, char *item, int n, char *owner, int m)
{
	(void)code;
	snprintf(item, n, "WUMPA FRUIT");
	snprintf(owner, m, "PLAYER2");
	return 1;
}
AP_WumpaShopConfig ctr_wumpa_shop;
int ap_net_wumpa_ready(void) { return 1; }
bool ArchipelagoKart_CombinedText(long long item, char *text, int size) { (void)item; (void)text; (void)size; return false; }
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
long long ap_net_recv_batch_location(int pos) { return pos < 0 ? 0 : 42; }

int ap_net_item_text(long long item, int sender, char *out, int size, char *from, int fromSize)
{
	snprintf(out, size, "ITEM %lld", item);
	snprintf(from, fromSize, "PLAYER2");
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
	CTR_TEST_CHECK_EQ(s_ap.feed.qcount, 0, "inventory replay and synthetic grants never announce");
	HostReceipt(2, AP_ITEM_FLAG_PROGRESSION);
	HostReceipt(3, AP_ITEM_FLAG_USEFUL);
	Frame();
	CTR_TEST_CHECK(!draws && s_ap.feed.qcount == 2, "finish screen holds receipts for the hub");
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	Frame();
	CTR_TEST_CHECK(draws == 1 && draw[0].x > SCREEN_WIDTH && draw[0].font == FONT_BIG, "slide in from the right");
	CTR_TEST_CHECK(!strcmp(draw[0].text, "ITEM 2 FROM PLAYER2"), "preserve sender and item");
	for (int i = 0; i < 8; ++i) { Frame(); }
	CTR_TEST_CHECK(draw[0].x == SCREEN_WIDTH / 2 && draw[0].flags == (JUSTIFY_CENTER | N_GIN_PURPLE), "centred progression");
	const int remaining = ArchipelagoSession_FeedNoticeMS(0);
	ArchipelagoSession_FeedLine(0, NULL);
	CTR_TEST_CHECK_EQ(ArchipelagoSession_FeedNoticeMS(0), remaining, "same frame reads do not age twice");
	sdata->pause_state = 1;
	Frame();
	CTR_TEST_CHECK(!draws && ArchipelagoSession_FeedNoticeMS(0) == remaining, "pause freezes a notice");
	sdata->pause_state = 0;
	for (int i = 0; i < 70; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 1 && draw[0].font == FONT_SMALL && draw[0].x > SCREEN_WIDTH / 2 &&
	               draw[0].x < UI_CHAOS_LIST_RIGHT, "first row slides into its dock before the next banner");
	for (int i = 0; i < 14; ++i) { Frame(); }
	CTR_TEST_CHECK(draws == 2 && draw[0].x == UI_CHAOS_LIST_RIGHT && draw[0].scale == UI_CHAOS_LIST_SCALE &&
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
	CTR_TEST_CHECK(draw[4].font == FONT_SMALL && draw[4].flags == (JUSTIFY_RIGHT | CORTEX_RED), "trap stays compact");
	CTR_TEST_CHECK_EQ(sdata->chaosRuntime.players[0].numActive, 0, "announcements never activate Chaos effects");
	HostReceipt(7, AP_ITEM_FLAG_USEFUL);
	ArchipelagoSession_SetFeedEnabled(0);
	HostReceipt(8, AP_ITEM_FLAG_PROGRESSION);
	ArchipelagoSession_SetFeedEnabled(1);
	Frame();
	CTR_TEST_CHECK(!draws && !s_ap.feed.qcount && !s_ap.feedNoticeMS, "toggle clears visible, pending and muted arrivals");
	HostReceipt(9, AP_ITEM_FLAG_PROGRESSION);
	Frame();
	CTR_TEST_CHECK(draws == 1 && strlen(draw[0].text) == 30 && strstr(draw[0].text, "... FROM YYYYYYY...") &&
	               draw[0].scale < FP(1.0), "long item and sender fit in the banner");
	HostFeedReset();
	Frame();
	CTR_TEST_CHECK(!draws && !s_ap.feedNoticeMS, "stream reset clears an in-flight announcement");
	LocalReceipts();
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
	return CtrTest_Summary();
}
