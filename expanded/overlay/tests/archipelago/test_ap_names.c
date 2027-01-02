// The names of upgrades, letters and players as they reach the screen: the feed,
// the results, the Wumpa Shop and the hints. Everything from the packet to the
// width of a glyph is the game's own code. Doubles stand in for the network and
// for the last drawing step, which keeps each line with its place and scale.
//
//   test_ap_names          the checks
//   test_ap_names table    also prints every line, one row per case
#include <platform/music/native_music_catalog.h>
#include <platform/music/music_job.h>
#include <platform/music/music_stream.h>
#include <platform/music/xa/native_music_xa.h>
#include <shared/ctr_test.h>
#include <common.h>
#include <platform/config/native_profile.h>

struct Line { char text[256]; int left, right, y, scale; };
static struct Line lines[64];
static int lineCount;

static void Keep(const char *text, int x, int y, int font, int flags, int scale)
{
	if (lineCount >= (int)len(lines)) { CtrTest_Bail("too many lines"); }
	const int width = DecalFont_GetLineWidth((char *)text, (s16)font) * scale / FP(1.0);
	const int left = flags & JUSTIFY_CENTER ? x - width / 2 : flags & JUSTIFY_RIGHT ? x - width : x;
	struct Line *line = &lines[lineCount++];
	*line = (struct Line){.left = left, .right = left + width, .y = y, .scale = scale};
	snprintf(line->text, sizeof(line->text), "%s", text);
}
#define DecalFont_DrawLineOT(text, x, y, font, flags, ot) Keep(text, x, y, font, (u16)(flags), FP(1.0))
#define DecalFont_DrawLineScaledOT(text, x, y, font, flags, scale, ot) Keep(text, x, y, font, (u16)(flags), scale)
#define DecalFont_DrawMultiLine(text, x, y, width, font, flags) 8
#include <game/adventure-rules/ArchipelagoSession.c>
#include <game/adventure-rules/ArchipelagoKart.c>
#include <game/UI/UI_Lerp2D.c>
#include <game/UI/UI_Chaos.c>
#include <game/230/MM_ArchipelagoHub.c>
#define RoomActive ShopRoomActive
#include <game/adventure-rules/ArchipelagoShop.c>

struct sData sdata_static;
struct sData *sdata = &sdata_static;
struct Data data;
NativeConfig g_config;
ctr_seed_config ctr_cfg;
AP_WumpaShopConfig ctr_wumpa_shop;
AP_WinLogic ctr_win_logic;
AP_BossEncounters ctr_boss_encounters;
static struct GameTracker game;
static struct Driver player;
static struct DB buffer;
static int factor;
static bool table;
s32 Widescreen_GetFactor(void) { return factor; }

enum { ME = 1, FRIEND = 2, CHECK = 42 };
static long long netItem;
static const char *netName, *netPlayer;
static int netOwner, netCtr;
int ap_net_self_slot(void) { return ME; }
int ap_net_player_is_ctr(int slot) { return slot == ME || netCtr; }
int ap_net_is_connected(void) { return 1; }
int ap_net_doors_ready(void) { return 1; }
int ap_net_status(void) { return 0; }
const char *ap_net_last_error(void) { return ""; }
int ap_net_scout_known(long long code, long long *item, int *owner, unsigned *flags)
{
	(void)code;
	if (item) { *item = netItem; }
	if (owner) { *owner = netOwner; }
	if (flags) { *flags = AP_ITEM_FLAG_USEFUL; }
	return 1;
}
int ap_net_scout_text(long long code, char *item, int n, char *owner, int m)
{
	(void)code;
	snprintf(item, n, "%s", netName);
	snprintf(owner, m, "%s", netPlayer);
	return 1;
}
int ap_net_item_text(long long item, int sender, char *out, int n, char *from, int m)
{
	(void)item; (void)sender;
	return ap_net_scout_text(CHECK, out, n, from, m);
}
int ap_net_recv_batch_player(int pos) { (void)pos; return netOwner; }
unsigned ap_net_recv_batch_flags(int pos) { (void)pos; return AP_ITEM_FLAG_USEFUL; }
long long ap_net_recv_batch_location(int pos) { (void)pos; return CHECK; }
int ap_net_location_exists(long long code) { return code > 0; }
int ap_net_location_checked(long long code) { (void)code; return 0; }
unsigned ap_net_locations_revision(void) { return 1; }
int ap_net_wumpa_ready(void) { return 1; }
int ap_net_wumpa_pending(void) { return 0; }
int ap_net_wumpa_bought(long long code) { (void)code; return 0; }
long long ap_net_wumpa_balance(void) { return 100; }
long long ap_net_wumpa_lifetime(void) { return 100; }
int ap_net_hint_count(void) { return 2; }
int ap_net_hint(int index, APNetHint *out)
{
	(void)index;
	*out = (APNetHint){.location = CHECK, .local_check = 1, .local_item = netOwner == ME};
	snprintf(out->item, sizeof(out->item), "%s", netName);
	snprintf(out->recipient, sizeof(out->recipient), "%s", netPlayer);
	strcpy(out->check, "Tiny Arena: Reach 10 Wumpa");
	return 1;
}
int ctr_cfg_active(void) { return 1; }
int ap_content_plan_active(void) { return 1; }
int ap_content_plan_room_current(void) { return 1; }
uint64_t ap_content_plan_epoch(void) { return 1; }
uint64_t ap_content_plan_room_identity(void) { return 1; }
bool AdventureSession_HasPadHost(void) { return true; }
static const char *checkTitle = "Tiny Arena: Reach 10 Wumpa";
const char *ap_content_plan_check_title(int64_t code) { (void)code; return checkTitle; }
const ctr_content_hidden *ap_content_plan_hidden(void) { static ctr_content_hidden none; return &none; }
const ctr_content_pad *ap_content_plan_pad(int physical) { (void)physical; return NULL; }
const ctr_tracker_route *ap_content_plan_routes(int64_t code, int *count) { (void)code; *count = 0; return NULL; }
static struct ctr_custom_racer custom;
const struct ctr_custom_racer *ap_content_plan_custom_racers(int *count) { *count = 1; return &custom; }
const AP_HubGates *ap_content_plan_hub_gates(void) { static AP_HubGates none; return &none; }
const ctr_content_checks *ap_content_plan_checks(void) { return NULL; }
const ctr_content_package *ap_content_plan_package(int index) { (void)index; return NULL; }
const int64_t *ap_content_plan_wumpa_checks(int *count) { *count = 0; return NULL; }
const char *LANG_GetString(s32 id) { (void)id; return "ARCHIPELAGO"; }
bool DotLights_GetBounds(struct GameTracker *g, int who, s32 timer, RECT *bounds) { (void)g; (void)who; (void)timer; (void)bounds; return false; }
int AP_TrapNextTimer(int *cursor, int *ms) { (void)cursor; (void)ms; return -1; }
int OtherFX_Play(u32 sound, int flags) { (void)sound; (void)flags; return 0; }
void RECTMENU_DrawInnerRect(RECT *r, int x, u32 *ot) { (void)r; (void)x; (void)ot; }
void RECTMENU_DrawFullRect(struct RectMenu *menu, RECT *inner) { (void)menu; (void)inner; }
void CTR_Box_DrawSolidBox(RECT *r, const Color *c, u32 *ot, struct PrimMem *m) { (void)r; (void)c; (void)ot; (void)m; }
void CTR_Box_DrawClearBox(const RECT *r, const Color *c, s32 t, u32 *ot, struct PrimMem *m) { (void)r; (void)c; (void)t; (void)ot; (void)m; }
void CTR_Box_DrawGradientBox(RECT *r, const Color *a, const Color *b, u32 *ot, struct PrimMem *m) { (void)r; (void)a; (void)b; (void)ot; (void)m; }

// ---- The cases ----

#define RACER64 "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ01"
#define VELO "Emperor Velo XVII"
enum { BLOCK = AP_CUSTOM_RACER_ITEM_BASE + 16 * 70, PC = AP_ITEM_BASE + AP_CAPABILITY_PC_ITEM_FIRST_INDEX,
       SHARED = AP_ITEM_BASE + AP_CAPABILITY_ITEM_FIRST_INDEX, DINGO = 10, TROPY = 5 };
// `what` has to be readable wherever the whole name is not: the upgrade, or the
// letter with its track. `alt` is its shorter form. `who` starts the racer.
static const struct Case { const char *family; long long item; const char *name, *who, *what, *alt; } cases[] = {
	{"shared boost", SHARED, "Progressive Boost", "", "BOOST+", NULL},
	{"shared fire", AP_FIRE_ITEM_SHARED, "Progressive Blue Fire", "", "BLUE FIRE+", NULL},
	{"shared slide", AP_SLIDE_ITEM_SHARED, "Progressive Powerslide", "", "SLIDE+", NULL},
	{"split boost", PC + 4 * DINGO, "Progressive Boost (Dingodile)", "DIN", "BOOST+", NULL},
	{"split speed", PC + 4 * TROPY + 1, "Progressive Top Speed (N. Tropy)", "N.", "SPEED+", NULL},
	{"split accel", PC + 4 * 13 + 2, "Progressive Acceleration (Fake Crash)", "FAK", "ACCEL+", NULL},
	{"split turn", PC + 4 * DINGO + 3, "Progressive Turning (Dingodile)", "DIN", "TURN+", NULL},
	{"split fire", AP_FIRE_ITEM_FIRST + DINGO, "Progressive Blue Fire (Dingodile)", "DIN", "FIRE+", NULL},
	{"split slide", AP_SLIDE_ITEM_FIRST + DINGO, "Progressive Powerslide (Dingodile)", "DIN", "SLIDE+", NULL},
	{"combined", AP_COMBINED_RACER_ITEM_FIRST + DINGO, "Progressive Dingodile", "DIN", "PROG", "UNLOCKED"},
	{"velo boost", BLOCK + AP_CUSTOM_RACER_ITEM_BOOST, "Progressive Boost (" VELO ")", "EMP", "BOOST+", NULL},
	{"velo fire", BLOCK + AP_CUSTOM_RACER_ITEM_FIRE, "Progressive Blue Fire (" VELO ")", "EMP", "FIRE+", NULL},
	{"velo combined", BLOCK + AP_CUSTOM_RACER_ITEM_COMBINED, "Progressive " VELO, "EMP", "PROG", "UNLOCKED"},
	{"64b boost", BLOCK + AP_CUSTOM_RACER_ITEM_BOOST, "Progressive Boost (" RACER64 ")", "ABC", "BOOST+", NULL},
	{"64b slide", BLOCK + AP_CUSTOM_RACER_ITEM_SLIDES, "Progressive Powerslide (" RACER64 ")", "ABC", "SLIDE+", NULL},
	{"64b fire", BLOCK + AP_CUSTOM_RACER_ITEM_FIRE, "Progressive Blue Fire (" RACER64 ")", "ABC", "FIRE+", NULL},
	{"64b speed", BLOCK + AP_CUSTOM_RACER_ITEM_STATS, "Progressive Top Speed (" RACER64 ")", "ABC", "SPEED+", NULL},
	{"64b accel", BLOCK + AP_CUSTOM_RACER_ITEM_STATS + 1, "Progressive Acceleration (" RACER64 ")", "ABC", "ACCEL+", NULL},
	{"64b turn", BLOCK + AP_CUSTOM_RACER_ITEM_STATS + 2, "Progressive Turning (" RACER64 ")", "ABC", "TURN+", NULL},
	{"64b combined", BLOCK + AP_CUSTOM_RACER_ITEM_COMBINED, "Progressive " RACER64, "ABC", "PROG", "UNLOCKED"},
	{"wumpa", AP_ITEM_BASE + AP_WUMPA_PROGRESSIVE_ITEM_INDEX, "Progressive Starting Wumpa", "", "START WUMPA+", NULL},
	{"letter", AP_ITEM_BASE + CTR_LETTER_ITEM_FIRST_INDEX + 3 * 12, "Letter C (Hot Air Skyway)", "", "C: HOT AIR", NULL},
	{"letter cortex", AP_ITEM_BASE + 200, "Letter C (Cortex Vortex)", "", "C: CORTEX V", NULL},
	{"letter slot", 35021000 + 3 * 131 + 2, "Letter R (Custom Track 132)", "", "TRACK 132", NULL},
	{"letter named", 35200000, "Letter N (Toasty Terrace Of Nowhere)", "", "N: TOASTY", NULL},
};
static const char *const players[] = {"BOB", "PLAYER2", "LONGPLAYERNAME16", "Nick (LONGPLAYERNAME16)"};
static const int counts[] = {1, 12}; // checks among the results

static void Print(const char *surface, const struct Case *c, const char *who, const char *text, int scale)
{
	if (table) { printf("%s\t%d\t%s\t%s\t%d%%\t%s\n", surface, factor, c->family, who, scale * 100 / FP(1.0), text); }
}

// `player` in full, or cut with dots after at least four of its letters.
static bool Names(const char *text, const char *joint, const char *who)
{
	char want[64];
	AP_RewardTextName(who, want, sizeof(want) - 1);
	const char *at = strstr(text, joint);
	if (!at) { return false; }
	at += strlen(joint);
	const size_t size = strlen(at);
	return !strcmp(at, want) || (size >= 7 && !strcmp(at + size - 3, "...") && !strncmp(at, want, size - 3));
}

static void Expect(const char *surface, const struct Case *c, const char *who, const struct Line *line, const char *joint, const char *before)
{
	const char *what = strstr(line->text, c->what);
	if (!what && c->alt) { what = strstr(line->text, c->alt); }
	const char *racer = strstr(line->text, before);
	const bool good = what && racer && !strncmp(racer + strlen(before), c->who, strlen(c->who)) && (!joint || Names(line->text, joint, who));
	Print(surface, c, who, line->text, line->scale);
	if (!good) { printf("  %s, %d, %s: \"%s\"\n", surface, factor, c->family, line->text); }
	CTR_TEST_CHECK(good, "the racer, the upgrade and the other player can all be read");
	CTR_TEST_CHECK(line->left >= 0 && line->right <= SCREEN_WIDTH, "inside the screen");
}

static void SetCase(const struct Case *c, const char *who, int owner)
{
	netItem = c->item;
	netName = c->name;
	netPlayer = who;
	netOwner = owner;
	netCtr = 1;
	lineCount = 0;
	memset(&custom, 0, sizeof(custom));
	snprintf(custom.name, sizeof(custom.name), "%s", strstr(c->family, "64b") ? RACER64 : VELO);
	memset(&s_kart, 0, sizeof(s_kart));
	s_kart.customs = &custom;
	s_kart.boostMode = AP_CAP_MODE_PER_CHARACTER;
}

// ---- The surfaces ----

static void Feed(const struct Case *c, const char *who, bool incoming, bool hub)
{
	char surface[32];
	SetCase(c, who, FRIEND);
	HostFeedReset();
	s_ap.pendingSends.count = 0;
	s_ap.feedNoticeMS = 0;
	s_ap.feedLive = s_ap.ready = s_ap.attached = true;
	s_ap.options.feed = AP_SHOW_ALL;
	s_ap.options.hideBank = true;
	s_ap.options.banners = AP_RACE_BOTH;
	game.gameMode1 = ADVENTURE_MODE | (hub ? ADVENTURE_ARENA : 0);
	if (incoming) { ArchipelagoKart_Receive(c->item); HostReceipt(c->item, 0); }
	else { ArchipelagoSession_CheckSent(CHECK); }
	// The banner of a received upgrade, then the row it docks as. A sent item is a row at once.
	for (int frame = 0; frame < 160; ++frame)
	{
		++sdata->frameCounter;
		lineCount = 0;
		UI_ArchipelagoFeed_Draw(&game);
		if (frame != 60 && (!incoming || frame != 159)) { continue; }
		CTR_TEST_CHECK(lineCount == 1, "one line in the feed");
		if (!lineCount) { return; }
		snprintf(surface, sizeof(surface), "%s %s %s", hub ? "hub" : "race", incoming ? "in" : "out", frame == 60 && incoming ? "banner" : "row");
		Expect(surface, c, who, &lines[0], incoming ? " FROM " : " TO ", "");
	}
}

// What the player found for themselves, with the check it came from on the docked row.
static void OwnFeed(const struct Case *c)
{
	SetCase(c, "ME", ME);
	HostFeedReset();
	game.gameMode1 = ADVENTURE_MODE;
	ArchipelagoKart_Receive(c->item);
	HostReceipt(c->item, 0);
	for (int frame = 0; frame < 160; ++frame)
	{
		++sdata->frameCounter;
		lineCount = 0;
		UI_ArchipelagoFeed_Draw(&game);
	}
	CTR_TEST_CHECK(lineCount == 1, "one line in the feed");
	if (lineCount) { Expect("race own row", c, "ME", &lines[0], NULL, ""); }
}

static void Results(const struct Case *c, const char *who, int owner, int count)
{
	char surface[32];
	SetCase(c, who, owner);
	game.gameMode1 = ADVENTURE_MODE | END_OF_RACE;
	s_ap.sent.count = count;
	for (int i = 0; i < count; ++i) { s_ap.sent.codes[i] = CHECK; }
	UI_ArchipelagoResults_Draw(&game);
	CTR_TEST_CHECK(lineCount == 1, "one line in the footer");
	if (!lineCount) { return; }
	snprintf(surface, sizeof(surface), "results %s %d", owner == ME ? "own" : "sent", count);
	Expect(surface, c, who, &lines[0], owner == ME ? NULL : " TO ", owner == ME ? "YOU FOUND " : "SENT ");
	CTR_TEST_CHECK(lines[0].scale >= FP(0.8) - 1 && lines[0].right - lines[0].left <= 440, "readable and inside the panel");
	s_ap.sent.count = 0;
}

// A row of a menu page: what stands there unselected, and whether every part
// of the whole name comes into view while the selected row scrolls.
static void MenuRow(enum HubPage page, const char *surface, const struct Case *c, const char *who, const char *whole)
{
	bool seen[256] = {0};
	const int length = (int)strlen(whole);
	s_hubUI.page = page;
	s_hubUI.since = 0;
	lineCount = 0;
	HubPage_Row(NULL, 1, 80, false, buffer.otMem.uiOT);
	Print(surface, c, who, lines[0].text, lines[0].scale);
	CTR_TEST_CHECK(lineCount == 2 && !strncmp(whole, lines[0].text, strlen(lines[0].text)) && (int)strlen(lines[0].text) >= (length < 7 ? length : 7) &&
	               lines[0].right < lines[1].left, "a row begins with the name and leaves its value alone");
	for (int frame = 0; frame < 1500; frame += CONTENT_TEXT_SCROLL_STEP_FRAMES)
	{
		sdata->frameCounter = frame;
		lineCount = 0;
		HubPage_Row(NULL, 1, 80, true, buffer.otMem.uiOT);
		const char *at = strstr(whole, lines[0].text);
		CTR_TEST_CHECK(at && lines[0].right < lines[1].left, "a scrolling row shows a part of the name");
		if (at) { memset(seen + (at - whole), 1, strlen(lines[0].text)); }
	}
	int shown = 0;
	for (int i = 0; i < length; ++i) { shown += seen[i]; }
	CTR_TEST_CHECK_EQ(shown, length, "the whole name scrolls by");
}

static void Shop(const struct Case *c, const char *who, int owner)
{
	struct ArchipelagoShopRow row;
	struct Line line = {.scale = FP(1.0)};
	char want[64];
	SetCase(c, who, owner);
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	ArchipelagoShop_Row(0, 1, &row);
	snprintf(line.text, sizeof(line.text), "%s", row.text);
	Expect(owner == ME ? "shop own" : "shop scrolled", c, who, &line, NULL, "");
	snprintf(want, sizeof(want), " (%.22s", who);
	for (char *p = want; *p; ++p) { *p = (char)toupper((unsigned char)*p); }
	for (char *p = want + 2; *p; ++p) { if (*p == '(' || *p == ')') { *p = ' '; } }
	CTR_TEST_CHECK((owner == ME) == !strstr(row.text, want), "the recipient stands behind the item");
	MenuRow(HUB_SHOP, owner == ME ? "shop own row" : "shop row", c, who, row.text);
}

static void Hint(const struct Case *c, const char *who, int owner)
{
	char raw[256], whole[256];
	SetCase(c, who, owner);
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	snprintf(raw, sizeof(raw), "%s FOR %s   %s IN YOUR WORLD", c->name, owner == ME ? "YOU" : who, checkTitle);
	ContentText_Copy(whole, sizeof(whole), raw);
	MenuRow(HUB_HINTS, "hint row", c, who, whole);
}

int main(int argc, char **argv)
{
	table = argc > 1 && !strcmp(argv[1], "table");
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.drivers[0] = &player;
	game.numPlyrCurrGame = 1;
	game.levelID = N_SANITY_BEACH;
	game.backBuffer = &buffer;
	game.elapsedTimeMS = 32;
	game.pushBuffer_UI.fadeFromBlack_currentValue = FP(1.0);
	game.pushBuffer[0].rect = (RECT){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
	// The values of the retail font, zGlobal_DATA.c.
	data.font_charPixWidth[FONT_BIG] = 17;
	data.font_charPixWidth[FONT_SMALL] = 13;
	data.font_charPixHeight[FONT_BIG] = 17;
	data.font_charPixHeight[FONT_SMALL] = 8;
	data.font_puncPixWidth[FONT_BIG] = 11;
	data.font_puncPixWidth[FONT_SMALL] = 7;
	data.font_buttonPixWidth[FONT_BIG] = 16;
	data.font_buttonPixWidth[FONT_SMALL] = 2;
	ctr_cfg.custom_racer_count = 1;
	ctr_cfg.custom_racer_item[0] = BLOCK;
	ctr_wumpa_shop.state = AP_WUMPA_SHOP_VALID;
	ctr_wumpa_shop.slots = 3;
	for (int i = 0; i < 3; ++i) { ctr_wumpa_shop.slot[0][i] = (AP_WumpaShopSlot){AP_WumpaShopCode(0, i + 1), 100, 0}; }
	static const int factors[] = {1000, 833, 750};
	for (int f = 0; f < (int)len(factors); ++f)
	{
		factor = factors[f];
		CTR_TEST_SECTION(f ? f == 1 ? "16:10" : "16:9" : "4:3");
		for (int i = 0; i < (int)len(cases); ++i)
		{
			const struct Case *c = &cases[i];
			for (int p = 0; p < (int)len(players); ++p)
			{
				for (int kind = 0; kind < 4; ++kind) { Feed(c, players[p], kind & 1, kind & 2); }
				for (int n = 0; n < (int)len(counts); ++n) { Results(c, players[p], FRIEND, counts[n]); }
				Shop(c, players[p], FRIEND);
				Hint(c, players[p], FRIEND);
			}
			for (int n = 0; n < (int)len(counts); ++n) { Results(c, "ME", ME, counts[n]); }
			OwnFeed(c);
			Shop(c, "ME", ME);
			Hint(c, "ME", ME);
		}
	}
	return CtrTest_Summary();
}
