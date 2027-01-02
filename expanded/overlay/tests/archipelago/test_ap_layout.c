// What the Archipelago pages put on the screen at 4:3, 16:10 and 16:9, measured
// with Expanded's own font code. Only the last drawing step is a double: it
// keeps every line with its place and width. The texts come from the session.
#include <platform/music/native_music_catalog.h>
#include <platform/music/music_job.h>
#include <platform/music/music_stream.h>
#include <platform/music/xa/native_music_xa.h>
#include <shared/ctr_test.h>
#include <common.h>
#include <platform/config/native_profile.h>

struct Line { char text[256]; int left, right, y, scale; };
static struct Line lines[128];
static int lineCount, promptWidth;
static RECT frameBox, promptBox;
static char prompt[320];
static const char *page;

static void ClearScreen(void)
{
	lineCount = promptWidth = 0;
	frameBox = promptBox = (RECT){0};
}

static void KeepScaled(const char *text, int x, int y, int font, int flags, int scale)
{
	if (lineCount >= (int)len(lines)) { CtrTest_Bail("too many lines"); }
	const int width = DecalFont_GetLineWidth((char *)text, (s16)font) * scale / FP(1);
	const int left = flags & JUSTIFY_CENTER ? x - width / 2 : flags & JUSTIFY_RIGHT ? x - width : x;
	struct Line *line = &lines[lineCount++];
	*line = (struct Line){.left = left, .right = left + width, .y = y, .scale = scale};
	snprintf(line->text, sizeof(line->text), "%s", text);
}
static void Keep(const char *text, int x, int y, int font, int flags) { KeepScaled(text, x, y, font, flags, FP(1)); }
static int KeepPrompt(const char *text)
{
	// A second row in the same frame is added to the first.
	const size_t used = promptWidth ? strlen(prompt) : 0;
	snprintf(prompt + used, sizeof(prompt) - used, "%s%s", used ? "\n" : "", text);
	const int width = DecalFont_GetLineWidth((char *)text, FONT_SMALL);
	if (width > promptWidth) { promptWidth = width; }
	return 8;
}

#define DecalFont_DrawLineOT(text, x, y, font, flags, ot) Keep(text, x, y, font, (u16)(flags))
#define DecalFont_DrawLineScaledOT(text, x, y, font, flags, scale, ot) KeepScaled(text, x, y, font, (u16)(flags), scale)
#define DecalFont_DrawMultiLine(text, x, y, width, font, flags) KeepPrompt(text)
#include <game/adventure-rules/ArchipelagoSession.c>
#include <game/230/MM_ArchipelagoHub.c>
#include <game/230/config/MM_ConfigMenu.c>

struct sData sdata_static;
struct sData *sdata = &sdata_static;
struct Data data;
struct OverlayDATA_232 D232;
NativeConfig g_config;
ctr_seed_config ctr_cfg;
AP_WinLogic ctr_win_logic;
AP_WumpaShopConfig ctr_wumpa_shop;
AP_BossEncounters ctr_boss_encounters;
bool apShareAI, apShareRelics, apShareLogic, apResetLogic;
static struct GameTracker game;
static struct Driver player;
static struct DB buffer;
static struct GamepadSystem pads;
static int factor;
s32 Widescreen_GetFactor(void) { return factor; }

static ctr_content_pad hiddenPad = {
	.physical = 4, .occupied = 1, .laps = 3, .hub = N_SANITY_BEACH + 1, .retail_id = 4, .racer_lock = 16, .mode_count = 2,
	.modes = {AP_CONTENT_MODE_CTR, AP_CONTENT_MODE_RELIC}, .stages = {1, 1}, .trophy_location = 7, .relic_locations = {12, 13, 14}, .perfect_location = 15, .ctr_location = 8, .ctr_first = 1,
	.letter_items = {1, 2, 3}, .letter_locations = {9, 10, 11}, .letter_glyphs = {'C', 'N', 'K'},
	.room_title = "Tiny Temple Of A Long Name",
};
static ctr_content_pad cup = {.physical = 101, .occupied = 1, .cup = 1, .hub = GEM_STONE_VALLEY, .room_title = "Green Gem Cup Of The Room"};
static ctr_content_hidden hidden;
static bool found, twoWays;
enum { WUMPA_CODE = 1000, HIT_CODE = 2000 }; // of this fixture
static const ctr_content_checks checks = {.lettersanity = 2, .letters_per_track = 3};
const ctr_content_checks *ap_content_plan_checks(void) { return &checks; }
const ctr_content_hidden *ap_content_plan_hidden(void) { return &hidden; }
const ctr_content_pad *ap_content_plan_pad(int id) { return id == hiddenPad.physical ? &hiddenPad : id == cup.physical ? &cup : NULL; }
int ap_net_discovered(int id) { (void)id; return found; }
int ap_net_is_connected(void) { return 1; }
int ap_net_doors_ready(void) { return 1; }
int ap_content_plan_active(void) { return 1; }
uint64_t ap_content_plan_epoch(void) { return 1; }
int ap_net_location_exists(long long code) { return code > 0; }
int ap_net_location_checked(long long code) { (void)code; return 0; }
const int64_t *ap_content_plan_tracker_locations(int node, int *count)
{
	static const int64_t ids[] = {7, 8, 9, 10, 11, HIT_CODE, HIT_CODE + 1, HIT_CODE + 2, HIT_CODE + 3, HIT_CODE + 4,
	                              HIT_CODE + 5, HIT_CODE + 6, HIT_CODE + 7, HIT_CODE + 8, HIT_CODE + 9};
	*count = node != hiddenPad.physical ? 0 : ctr_cfg.hit.enabled ? len(ids) : 5;
	return *count ? ids : NULL;
}
const char *ap_content_plan_check_title(int64_t code)
{
	static const char *const names[] = {"Trophy Race", "CTR Token Challenge", "Letter C", "Letter N", "Letter K"};
	static char title[96];
	if (code >= HIT_CODE) { return "Hit Emperor Velo The Twenty Seventh"; }
	snprintf(title, sizeof(title), "%s: %s", hiddenPad.room_title, code >= WUMPA_CODE ? "Reach 10 Wumpa" : names[(code - 7) % 5]);
	return title;
}
const ctr_tracker_route *ap_content_plan_routes(int64_t code, int *count)
{
	static const ctr_tracker_route routes[] = {{.node = 4}, {.node = 101, .leg = 2}};
	*count = twoWays || code == 7 ? 2 : 1;
	return routes;
}

const char *LANG_GetString(s32 id)
{
	return id == 1 ? "GEM STONE VALLEY" : id == 2 ? "THE LOST RUINS" : id == 3 ? "TIGER TEMPLE" : id == 4 ? "GREEN GEM CUP" : "ARCHIPELAGO";
}

// The kart answers for a room with every upgrade line apart.
static AP_BoostTree tree = {5, AP_BT_PER_RACER, AP_BT_STAGES, AP_BT_PER_RACER};
static int tier = AP_BR_FIRE;
int ArchipelagoKart_Racer(void) { return 6; }
int ArchipelagoKart_RosterCount(void) { return 16; }
static const char *driver;
const char *ArchipelagoKart_RacerName(int racer) { return driver ? driver : racer == 16 ? "EMPEROR VELO XVII" : "RIPPER ROO"; }
enum ArchipelagoRacerState ArchipelagoKart_RacerState(int racer) { return racer == 16 ? AP_RACER_LOCKED : AP_RACER_AVAILABLE; }
enum ArchipelagoKartRule ArchipelagoKart_Rule(void) { return AP_KART_RANKS; }
int ArchipelagoKart_Stat(int row, int direction) { (void)row; (void)direction; return 4; }
int ArchipelagoKart_Boost(int direction) { (void)direction; return tier; }
int ArchipelagoKart_SlideTurbo(int direction) { (void)direction; return 5; }
int ArchipelagoKart_Class(int racer) { (void)racer; return 0; }
int ArchipelagoKart_Received(int row, bool *perRacer) { *perRacer = true; return row < 0 ? tier : 4; }
const char *ArchipelagoKart_BoostName(int t) { return AP_BoostTierName(&tree, t); }
bool ArchipelagoKart_TreeRow(int row, char *label, int ls, char *value, int vs, bool *held)
{
	*held = true;
	snprintf(label, ls, "%s (THIS RACER)", row ? "BLUE FIRE" : "SLIDE BOOSTS");
	snprintf(value, vs, "%s", row ? AP_BoostTierName(&tree, tier) : "5 OF 5");
	return true;
}
void ArchipelagoKart_Preview(int racer, struct ArchipelagoKartPreview *out)
{
	(void)racer;
	*out = (struct ArchipelagoKartPreview){.boost = tier, .slides = 5, .ranks = {4, 4, 4}};
}
const char *UI_EngineStats_ClassName(int klass) { (void)klass; return "BALANCED"; }

// The rest of the room, the player's settings and the boxes: nothing to say.
int ctr_cfg_active(void) { return 1; }
const char *ap_net_last_error(void) { return ""; }
int ap_net_status(void) { return 0; }
int ap_net_slot_goal(void) { return 0; }
int ap_net_final_won(void) { return 0; }
static int locationCount = 60;
int ap_net_checked_count(void) { return 3; }
int ap_net_location_count(void) { return locationCount; }
unsigned ap_net_locations_revision(void) { return 1; }
unsigned ap_net_boss_won_bits(void) { return 0; }
int ap_net_boss_won_known(void) { return 1; }
long long ap_net_wumpa_lifetime(void) { return 0; }
long long ap_net_wumpa_balance(void) { return 0; }
int ap_net_wumpa_ready(void) { return 0; }
const ctr_hit_encounters *ap_seedcfg_hit_encounters(void) { return NULL; }
static ctr_content_bosses bosses;
const ctr_content_bosses *ap_content_plan_bosses(void) { return &bosses; }
static AP_HubGates hubGates;
const AP_HubGates *ap_content_plan_hub_gates(void) { return &hubGates; }
const ctr_content_package *ap_content_plan_package(int index) { (void)index; return NULL; }
int ap_content_plan_gems_held(const int gems[5]) { (void)gems; return 0; }
static int wumpaChecks;
const int64_t *ap_content_plan_wumpa_checks(int *count)
{
	static const int64_t ids[] = {WUMPA_CODE, WUMPA_CODE + 1, WUMPA_CODE + 2, WUMPA_CODE + 3, WUMPA_CODE + 4,
	                              WUMPA_CODE + 5, WUMPA_CODE + 6, WUMPA_CODE + 7, WUMPA_CODE + 8, WUMPA_CODE + 9};
	*count = wumpaChecks;
	return wumpaChecks ? ids : NULL;
}
int ap_xvenue_leg_source(const ctr_content_leg *leg) { (void)leg; return -1; }
int ap_xvenue_pad_source(const ctr_content_pad *pad, int mode) { (void)mode; return pad->retail_id; }
int ap_xroute_plain_left(const ap_xroute_io *io, const ctr_content_pad *pad) { (void)io; (void)pad; return 1; }
int ap_xroute_relic_target(const ap_xroute_io *io, const ctr_content_pad *pad, int t) { (void)io; (void)pad; (void)t; return 0; }
const struct ctr_custom_racer *ArchipelagoKart_Custom(int racer) { (void)racer; return NULL; }
bool ArchipelagoKart_RivalJoined(int racer) { (void)racer; return false; }
int ArchipelagoKart_LookCount(int racer) { (void)racer; return 1; }
int ArchipelagoKart_LookIndex(int racer) { (void)racer; return 0; }
int ArchipelagoVenue_Level(int source) { return source; }
static int soloPort;
int ArchipelagoSolo_Port(void) { return soloPort; }
static bool shopOpen, shopBuying;
static long long lifetime, balance;
bool ArchipelagoShop_Buying(void) { return shopBuying; }
int ArchipelagoShop_Count(int hub) { (void)hub; return shopOpen; }
int ArchipelagoShop_CurrentHub(void) { return shopOpen ? 0 : -1; }
enum ArchipelagoShopStatus ArchipelagoShop_Status(void) { return shopOpen ? ARCHIPELAGO_SHOP_READY : ARCHIPELAGO_SHOP_ABSENT; }
enum ArchipelagoShopOutcome ArchipelagoShop_TakeOutcome(long long *code) { *code = -1; return ARCHIPELAGO_SHOP_OUTCOME_NONE; }
bool ArchipelagoShop_Wallet(long long *b, long long *l) { *b = balance; *l = lifetime; return true; }
bool ArchipelagoShop_Row(int hub, int index, struct ArchipelagoShopRow *row)
{
	(void)hub; (void)index;
	*row = (struct ArchipelagoShopRow){.price = 16, .known = true, .text = "SMALL WUMPA BUNDLE"};
	return true;
}
bool ArchipelagoUpdate_Enabled(void) { return true; }
bool ArchipelagoUpdate_Checks(void) { return true; }
const char *ArchipelagoLink_Owner(void) { return "NOT SET"; }
const char *AP_ContributionStatus(int relic) { (void)relic; return "OFF"; }
static const char *sharing = "OFF", *sharingHelp = "OFF";
const char *APLaps_SharingValue(void) { return sharing; }
const char *APLaps_SharingStatus(void) { return sharingHelp; }
const char *AP_LogicStatus(void) { return "ROOM SETTING"; }
const char *AP_LapUpload_Status(void) { return "NO LAP SAVED"; }
const char *APLaps_Status(void) { return "OFF"; }
bool APLaps_Saving(void) { return false; }
int AP_DeathLinkRowValue(int row) { (void)row; return 0; }
struct Icon *LOAD_GetCharacterIcon(struct CharacterReference character) { (void)character; return NULL; }
void UI_EngineStats_DrawRank(int x, int y, int axis, int rank, u32 *ot) { (void)x; (void)y; (void)axis; (void)rank; (void)ot; }
void CTR_Box_DrawSolidBox(RECT *r, const Color *c, u32 *ot, struct PrimMem *m) { (void)r; (void)c; (void)ot; (void)m; }
void CTR_Box_DrawClearBox(const RECT *r, const Color *c, s32 t, u32 *ot, struct PrimMem *m) { (void)r; (void)c; (void)t; (void)ot; (void)m; }
void CTR_Box_DrawGradientBox(RECT *r, const Color *a, const Color *b, u32 *ot, struct PrimMem *m) { (void)r; (void)a; (void)b; (void)ot; (void)m; }
// Only the prompt's box starts left of the screen.
void RECTMENU_DrawInnerRect(RECT *r, int x, u32 *ot) { (void)x; (void)ot; if (r->x < 0) { promptBox = *r; } }
void RECTMENU_DrawFullRect(struct RectMenu *menu, RECT *inner) { (void)menu; frameBox = *inner; }
void RECTMENU_ClearInputAndTaps(void) {}
const ctr_content_pad_client *ap_content_plan_pad_client(void) { static ctr_content_pad_client none; return &none; }
int ap_content_plan_allow_chaos(void) { return 0; }
const struct ctr_custom_racer *ap_content_plan_custom_racers(int *count) { *count = 0; return NULL; }
int ap_net_checks_in_flight(void) { return 0; }
static int hints;
int ap_net_hint_count(void) { return hints; }
int ap_net_hint(int index, APNetHint *out)
{
	*out = (APNetHint){.location = 7, .local_check = 1, .local_item = 1};
	return index < hints;
}
int ArchipelagoKart_EngineRacer(int racer) { return racer; }
bool ArchipelagoLink_CanRegister(void) { return false; }
int ap_xroute_pad_view_of(const ap_xroute_session *s, const ap_xroute_io *io, int physical, int hub, int coop, ap_xroute_pad_view *out)
{
	(void)s; (void)io; (void)hub; (void)coop;
	*out = (ap_xroute_pad_view){.state = 1, .host_level = physical, .row_count = 2,
		.rows = {{.item = 0, .mask = 1, .owned = 3, .needed = 12}, {.item = 14, .mask = 1 << 14, .owned = 0, .needed = 2}}};
	return 1;
}
int ap_xroute_boss_view_of(const ap_xroute_session *s, const ap_xroute_io *io, int garage, int hub, int coop, ap_xroute_boss_view *out)
{
	(void)s; (void)io; (void)garage; (void)hub; (void)coop;
	*out = (ap_xroute_boss_view){.available = bosses.present, .host_level = -1, .opponent = -1};
	return 1;
}
int ap_xroute_probe_challenge(const ap_xroute_session *s, const ap_xroute_io *io, int physical, int hub, int coop, int mode, ap_xroute *preview)
{
	(void)s; (void)io; (void)physical; (void)hub; (void)coop; (void)mode; (void)preview;
	return AP_XROUTE_E_LOCKED;
}
int OtherFX_Play(u32 sound, int flags) { (void)sound; (void)flags; return 0; }

static const struct Line *Find(const char *text)
{
	for (int i = 0; i < lineCount; ++i) { if (strstr(lines[i].text, text)) { return &lines[i]; } }
	return NULL;
}

// Nothing off the screen, nothing over another line, and a prompt that keeps
// to the one row it has. FullScreenMenu_DrawPromptLines wraps at 400.
static void CheckScreen(const char *name)
{
	page = name;
	for (int i = 0; i < lineCount; ++i)
	{
		const struct Line *a = &lines[i];
		if (a->left < 0 || a->right > SCREEN_WIDTH || a->y < 0 || a->y + 8 > SCREEN_HEIGHT)
		{
			printf("  %s, %d: \"%s\" from %d to %d, row %d\n", page, factor, a->text, a->left, a->right, a->y);
			CTR_TEST_CHECK(false, "a line leaves the screen");
		}
		for (int k = 0; k < i; ++k)
		{
			const struct Line *b = &lines[k];
			if (!*a->text || !*b->text || abs(a->y - b->y) >= 8 || a->left >= b->right || b->left >= a->right) { continue; }
			printf("  %s, %d: \"%s\" and \"%s\"\n", page, factor, a->text, b->text);
			CTR_TEST_CHECK(false, "two lines overlap");
		}
	}
	// The frame of a full page ends above a prompt of two rows.
	const int top = promptBox.y, bottom = frameBox.y + frameBox.h;
	if (promptBox.h > 16)
	{
		if (bottom > top) { printf("  %s, %d: the frame ends at %d, the prompt starts at %d\n", page, factor, bottom, top); }
		CTR_TEST_CHECK(bottom <= top && top + promptBox.h <= SCREEN_HEIGHT, "the page and its prompt do not touch");
		for (int i = 0; i < lineCount; ++i) { CTR_TEST_CHECK(lines[i].y + 8 <= top, "no line is behind the prompt"); }
	}
	if (promptWidth >= 400) { printf("  %s, %d: \"%s\" is %d wide\n", page, factor, prompt, promptWidth); }
	CTR_TEST_CHECK(promptWidth < 400, "the prompt is one row");
}

static void Draw(enum HubPage which, int cursor)
{
	s_hubUI.page = which;
	s_hubUI.cursor = (s16)cursor;
	s_hubUI.scroll = (struct FullScreenMenu_Scroll){.visibleRows = which == HUB_TRACKER ? 7 : 9};
	s_hubUI.guide.valid = false;
	ClearScreen();
	const int count = HubPage_Count();
	CTR_TEST_CHECK(count > cursor, "the page has rows");
	HubPage_Draw(count);
}

// Whether the open page or its prompt says this at any moment, as a long value
// scrolls. The page also has to fit at each of those moments.
static bool Shows(const char *name, const char *text)
{
	bool shown = false;
	for (int frame = 0; frame < 900; frame += 5)
	{
		game.timer = sdata->frameCounter = frame;
		ClearScreen();
		HubPage_Draw(HubPage_Count());
		CheckScreen(name);
		shown |= Find(text) || strstr(prompt, text);
	}
	game.timer = sdata->frameCounter = 0;
	return shown;
}

static void HubPages(void)
{
	s_hubUI.hub = N_SANITY_BEACH + 1 - GEM_STONE_VALLEY;
	s_hubUI.physical = hiddenPad.physical;
	hidden.present = hidden.pad[4] = 1;
	found = false;
	Draw(HUB_TRACKER, 0);
	CTR_TEST_CHECK(!Shows("tracker", "TIGER") && !Shows("tracker", "Tiny"), "a hidden pad says no track name on the tracker");
	CTR_TEST_CHECK(Shows("tracker", "LOST RUINS PAD"), "it says where the pad is");
	Draw(HUB_LETTERS, 0);
	CTR_TEST_CHECK(Shows("letters", "WAIT ITEM") && Shows("letters", "GET READY") && Shows("letters", "OK DONE"),
	               "all three letter states are explained in the header");
	CTR_TEST_CHECK(Find("AP ONLINE"), "online status stays visible while the key scrolls");
	s_ap.ready = false;
	s_ap.serverDown = true;
	CTR_TEST_CHECK(Shows("letters offline", "SOLO SERVER STOPPED") && Shows("letters offline", "REOPEN THE SLOT") &&
	               Shows("letters offline", "OK DONE"), "the whole recovery message and key can be read");
	s_ap.serverDown = false;
	s_ap.ready = true;
	CTR_TEST_CHECK(!Shows("letters", "TIGER") && !Shows("letters", "Tiny") && !Shows("letters", "K WAIT"), "nor on the letters page");
	CTR_TEST_CHECK(Shows("letters", "TOKEN WAIT   THE LOST RUINS") && strstr(prompt, "[ READY  L1/R1 TAB  ^ BACK"), "the token and the entrance above the controls");
	CTR_TEST_CHECK(Shows("letters", "RUINS PAD") && Shows("letters", "1 WAIT 2 WAIT 3 WAIT"), "which counts its letters instead");
	Draw(HUB_CHECKS, 0);
	CTR_TEST_CHECK(!Shows("hidden checks", "TIGER") && !Shows("hidden checks", "Tiny") && !Shows("hidden checks", "Letter N"), "nor on its checks");
	CTR_TEST_CHECK(Shows("hidden checks", "1/2  HIDDEN"), "the route count and hidden label fit together");
	Draw(HUB_RELICS, 0);
	CTR_TEST_CHECK(Shows("relics", "+ DONE") && Shows("relics", "? OPEN") && Shows("relics", "- OFF"),
	               "the relic key includes the last state");
	CTR_TEST_CHECK(!Shows("relics", "TIGER") && !Shows("relics", "Tiny") && Shows("relics", "ALL?"), "nor on the relics page, which shows all four of its checks");
	found = true;
	Draw(HUB_LETTERS, 0);
	CTR_TEST_CHECK(Shows("letters", "C WAIT N WAIT K WAIT"), "a found track shows its own letters");
	for (int route = 0; route < 2; ++route)
	{
		Draw(HUB_CHECKS, 0);
		s_hubUI.route = route;
		CTR_TEST_CHECK(Shows("checks", "LEFT/RIGHT ROUTE") && Shows("checks", route ? "2/2" : "1/2"), "a second way to a check is offered");
	}
	s_hubUI.route = 0;
	Draw(HUB_CHECKS, 1);
	CTR_TEST_CHECK(!Shows("checks", "LEFT/RIGHT ROUTE"), "a check with one way has no route line");
	for (tier = AP_BR_NONE; tier <= AP_BR_FIRE_PADS; ++tier)
	{
		const char *name = ArchipelagoKart_BoostName(tier);
		for (int row = 0; row < 5; ++row) { Draw(HUB_SETUP, row); CheckScreen("kart setup"); }
		CTR_TEST_CHECK(Shows("kart setup", name), "the whole tier in Kart Setup");
		Draw(HUB_ITEMS, 0);
		const int rows = HubPage_Count();
		bool label = false, value = false;
		for (int row = 0; row < rows; row += 4)
		{
			Draw(HUB_ITEMS, row);
			s_hubUI.scroll.offset = SDL_min(row, SDL_max(0, rows - s_hubUI.scroll.visibleRows));
			label |= Shows("items", "(THIS RACER)");
			value |= Shows("items", name);
		}
		CTR_TEST_CHECK(label && value, "the whole tier among the items");
		ClearScreen();
		APRacer_DrawStats(6, buffer.otMem.uiOT);
		CheckScreen("racer");
		CTR_TEST_CHECK(Find("BALANCED") && (!tier || Find("5 SLIDES")), "class, tier and slides beside each other");
	}
	tier = AP_BR_FIRE;
}

// Kart Setup from the race pause names the racer in its title. Every racer's
// whole name has to stand beside the page name, inside the frame.
static void RaceSetupTitle(void)
{
	static const char *const names[] = {
		"CRASH BANDICOOT", "DR. NEO CORTEX", "TINY TIGER", "COCO BANDICOOT", "N. GIN", "DINGODILE", "POLAR", "PURA", "PINSTRIPE",
		"PAPU PAPU", "RIPPER ROO", "KOMODO JOE", "DR. N. TROPY", "PENTA PENGUIN", "FAKE CRASH", "N. OXIDE", "Emperor Velo XVII",
	};
	static struct RectMenu parent;
	s_hubUI.racePause = &parent;
	for (int i = 0; i < (int)len(names); ++i)
	{
		char whole[64];
		driver = names[i];
		snprintf(whole, sizeof(whole), "KART SETUP   %s", driver);
		Draw(HUB_SETUP, 0);
		CheckScreen("race setup");
		const struct Line *title = Find("KART SETUP");
		CTR_TEST_CHECK(title && !strcmp(title->text, whole), "the whole racer name in the race pause title");
		CTR_TEST_CHECK(title && title->left >= 44 && title->right <= 468, "which stays inside its frame");
		CTR_TEST_CHECK(title && title->scale == (DecalFont_GetLineWidth(whole, FONT_BIG) <= 424 ? FP(1) : title->scale) && title->scale >= FP(3) / 4,
		               "at full size when it fits, never below three quarters");
	}
	// The longest name a room can give one of its own racers.
	driver = "THE LONGEST RACER NAME A ROOM MAY SEND HAS SIXTY FOUR LETTERS OK";
	CTR_TEST_CHECK(strlen(driver) == 64, "a name at the limit");
	bool first = false, last = false;
	for (int frame = 0; frame < 900; ++frame)
	{
		sdata->frameCounter = frame;
		Draw(HUB_SETUP, 0);
		const struct Line *title = Find("KART SETUP   ");
		CTR_TEST_CHECK(title && title->left >= 44 && title->right <= 468, "a scrolling name keeps the page name and the frame");
		first |= title && strstr(title->text, "   THE LONGEST");
		last |= title && strstr(title->text, "LETTERS OK");
	}
	CTR_TEST_CHECK(first && last, "both ends of the longest name come by");
	sdata->frameCounter = 0;
	driver = NULL;
	s_hubUI.racePause = NULL;
	Draw(HUB_SETUP, 0);
	const struct Line *title = Find("KART SETUP");
	CTR_TEST_CHECK(title && !strcmp(title->text, "KART SETUP   CURRENT") && title->scale == FP(1), "the hub's own title is unchanged");
}

// A gate's price and the count of a large room are only drawn here. All of it has to be in view.
static void LongValues(void)
{
	static const char *const colors[] = {"RED", "GREEN", "BLUE", "YELLOW", "PURPLE"};
	hubGates.present = 1;
	for (int i = 0; i < (int)len(colors); ++i)
	{
		for (int g = 0; g < AP_GATE_COUNT; ++g) { hubGates.gate[g] = (AP_HubGate){.mask = 1u << (AP_IDX_TOKEN_RED + i), .count = 10}; }
		char price[32];
		snprintf(price, sizeof(price), "10 %s TOKENS", colors[i]);
		for (int row = 1; row < (int)len(s_travelHub); ++row)
		{
			Draw(HUB_TRAVEL, row);
			CheckScreen("travel");
			CTR_TEST_CHECK(Find(price) && Find("CITADEL CITY"), "the whole price of a closed hub");
		}
	}
	memset(&hubGates, 0, sizeof(hubGates));
	locationCount = 1096;
	Draw(HUB_REMAINING, 0);
	CheckScreen("remaining");
	CTR_TEST_CHECK(Find("ALL CHECKS") && Find("1093/1096 LEFT"), "the whole count of a room with over 1000 checks");
	locationCount = 60;
}

// The controls of a check with several ways to it leave room to read each way.
static void PageRoutes(void)
{
	static const struct { enum HubPage page; const char *name; } pages[] = {{HUB_HINTS, "hint routes"}, {HUB_WEAPONS, "weapon routes"},
		{HUB_SHARED, "shared weapon routes"}, {HUB_WUMPA, "wumpa routes"}, {HUB_HITS, "shared hit routes"}};
	hidden.pad[4] = 0;
	hints = 1;
	twoWays = true;
	s_ap.weapons.enabled = 1;
	wumpaChecks = 10;
	ctr_cfg.hit.enabled = 1;
	ctr_cfg.hit.locations[0] = HIT_CODE;
	for (int i = 0; i < (int)len(pages); ++i)
	{
		for (int route = 0; route < 2; ++route)
		{
			Draw(pages[i].page, 0);
			s_hubUI.route = route;
			CTR_TEST_CHECK(Shows(pages[i].name, route ? "2/2  " : "1/2  ") && Shows(pages[i].name, pages[i].page == HUB_SHARED || pages[i].page == HUB_HITS ? "LEFT/RIGHT ROUTE  ^ BACK" : "L/R ROUTE  L1/R1 TAB  ^ BACK"), "the route and its controls are both in view");
			CTR_TEST_CHECK(Shows(pages[i].name, route ? "LEG 2" : "RUINS"), "the way itself can be read");
		}
		// The last of more than nine rows, then the same way while it is a secret.
		const int last = pages[i].page == HUB_HINTS ? 0 : 9;
		Draw(pages[i].page, last);
		s_hubUI.scroll.offset = last ? last - 8 : 0;
		s_hubUI.route = 0;
		CTR_TEST_CHECK(Shows(pages[i].name, "RUINS"), "a full page has room for both prompt rows");
		hidden.pad[4] = 1;
		found = false;
		CTR_TEST_CHECK(Shows(pages[i].name, "1/2  HIDDEN"), "a hidden way says so");
		CTR_TEST_CHECK(!strstr(prompt, "RUINS") && !strstr(prompt, "TIGER") && !strstr(prompt, "Tiny"), "and does not name its pad");
		found = true;
		hidden.pad[4] = 0;
	}
	s_hubUI.route = 0;
	hidden.pad[4] = 1;
	wumpaChecks = 0;
	ctr_cfg.hit.enabled = 0;
	hints = 0;
	twoWays = false;
	s_ap.weapons.enabled = 0;
}

// Long names on the Goals and Wumpa pages scroll beside a value that stays whole.
static void SummaryPages(void)
{
	bosses.present = 1;
	for (int i = 0; i < 4; ++i) { bosses.opponent[i] = 16; }
	wumpaChecks = 10;
	ctr_wumpa_shop.state = AP_WUMPA_SHOP_VALID;
	ctr_wumpa_shop.slots = 10;
	ctr_wumpa_shop.goal = 150;
	hubGates.present = 1;
	for (int g = 0; g < AP_GATE_COUNT; ++g) { hubGates.gate[g] = (AP_HubGate){.mask = 1u << (AP_IDX_TOKEN_RED + 4), .count = 10}; }
	for (int row = 0; row < 11; ++row)
	{
		Draw(HUB_GOALS, row);
		s_hubUI.scroll.offset = SDL_max(0, row - 8);
		CTR_TEST_CHECK(Shows("goals", "L1/R1 TAB   ^ BACK"), "the controls are in view on every goal");
		CTR_TEST_CHECK(row < 7 || strstr(prompt, "CHECKS DO NOT COUNT AS WINS"), "a boss goal shows its whole note");
	}
	CTR_TEST_CHECK(Shows("goals", "VELO XVII") && Find("0/10 PURPLE TOKENS"), "the whole boss and the whole price of the way there");
	Draw(HUB_WUMPA, 16);
	s_hubUI.scroll.offset = 8;
	CTR_TEST_CHECK(Shows("wumpa", "Tiny Temple") && Shows("wumpa", "10 Wumpa"), "a long Wumpa check can be read from start to end");
	memset(&hubGates, 0, sizeof(hubGates));
	memset(&bosses, 0, sizeof(bosses));
	memset(&ctr_wumpa_shop, 0, sizeof(ctr_wumpa_shop));
	wumpaChecks = 0;
}

// Balance and lifetime total are two numbers. Neither may lose a digit.
static void ShopPage(void)
{
	static const long long totals[][2] = {{84, 100}, {1089, 1235}, {99999, 100000}};
	shopOpen = true;
	for (int i = 0; i < (int)len(totals); ++i)
	{
		char both[64];
		balance = totals[i][0];
		lifetime = totals[i][1];
		snprintf(both, sizeof(both), "%lld WUMPA  %lld TOTAL", balance, lifetime);
		s_hubUI.message = NULL;
		Draw(HUB_SHOP, 0);
		CheckScreen("shop");
		CTR_TEST_CHECK(strstr(prompt, both), "the whole balance and the whole lifetime total");
		CTR_TEST_CHECK(strstr(prompt, "* BUY  ^ BACK"), "beside both buttons");
	}
	shopBuying = true;
	Draw(HUB_SHOP, 0);
	CheckScreen("shop purchase");
	CTR_TEST_CHECK(strstr(prompt, "CONFIRMATION") && strstr(prompt, "^ BACK"), "a purchase says what it waits for");
	shopBuying = false;

	struct RectMenu menu = {0};
	g_config.saveAnywhere = false;
	s_hubUI.page = HUB_ROOT;
	s_hubUI.cursor = HUB_OPEN_SHOP;
	HubPage_Choose(&menu);
	CTR_TEST_CHECK(s_hubUI.page == HUB_ROOT && s_hubUI.message, "a shop out of reach gives directions");
	Draw(HUB_ROOT, HUB_OPEN_SHOP);
	CheckScreen("shop directions");
	CTR_TEST_CHECK(s_hubUI.message && !strcmp(prompt, s_hubUI.message), "which fit on the row");
	s_hubUI.message = NULL;
	shopOpen = false;
}

static void OptionsPage(void)
{
	struct RectMenu menu = {0};
	s_configSession.context = CONFIG_MENU_PAUSE;
	for (int feed = 0; feed < 3; ++feed)
	{
		s_ap.options.feed = feed;
		for (int row = 0; row < Config_APRows(); ++row)
		{
			menu.rowSelected = (s16)row;
			ClearScreen();
			Config_APUpdate(&menu, &pads.gamepad[0], buffer.otMem.uiOT);
			CheckScreen("options");
			if (row < AP_OPTION_SHARE) { CTR_TEST_CHECK(strstr(prompt, "^ BACK"), "BACK is in view"); }
		}
	}
	static const char *const credits[] = {"ANONYMOUS", "NAMED", "OLD NAME"};
	s_reports = true; // the window that may share
	sharingHelp = "Turn off and on to change.";
	menu.rowSelected = AP_OPTION_SHARE + AP_SHARE_AI;
	for (int i = 0; i < (int)len(credits); ++i)
	{
		sharing = credits[i];
		ClearScreen();
		Config_APUpdate(&menu, &pads.gamepad[0], buffer.otMem.uiOT);
		CheckScreen("sharing credit");
		CTR_TEST_CHECK(Find("AUTO-SHARE NEW AI LAPS") && Find(credits[i]), "whole label and credit in view");
		CTR_TEST_CHECK(!strcmp(prompt, sharingHelp) && promptWidth <= 390, "the old name notice does not scroll");
	}
	sharing = sharingHelp = "OFF";
	s_reports = false;
}

// The port of a solo room stands beside Resume, and only while there is one.
static void HubRoot(void)
{
	static const int ports[] = {0, 38301, 65535, 0};
	for (int i = 0; i < (int)len(ports); ++i)
	{
		char text[16];
		soloPort = ports[i];
		snprintf(text, sizeof(text), "PORT %d", soloPort);
		for (int row = HUB_RESUME; row <= HUB_QUIT; ++row)
		{
			Draw(HUB_ROOT, row);
			CheckScreen("hub pause");
			const struct Line *resume = Find("RESUME"), *port = Find("PORT");
			CTR_TEST_CHECK(resume, "Resume is always there");
			if (!soloPort) { CTR_TEST_CHECK(!port, "no port in a hosted room or after the server stopped"); continue; }
			CTR_TEST_CHECK(port && !strcmp(port->text, text), "the whole port number");
			CTR_TEST_CHECK(port && resume && port->y == resume->y && port->left > resume->right, "beside Resume");
		}
	}
}

int main(void)
{
	sdata->gGT = &game;
	sdata->gGamepads = &pads;
	sdata->Loading.stage = LOAD_IDLE;
	game.drivers[0] = &player;
	game.numPlyrCurrGame = 1;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA | PAUSE_1;
	game.levelID = N_SANITY_BEACH + 1;
	game.backBuffer = &buffer;
	// The values of the retail font, zGlobal_DATA.c.
	data.font_charPixWidth[FONT_BIG] = 17;
	data.font_charPixWidth[FONT_SMALL] = 13;
	data.font_charPixHeight[FONT_BIG] = 17;
	data.font_charPixHeight[FONT_SMALL] = 8;
	data.font_puncPixWidth[FONT_BIG] = 11;
	data.font_puncPixWidth[FONT_SMALL] = 7;
	data.font_buttonPixWidth[FONT_BIG] = 16;
	data.font_buttonPixWidth[FONT_SMALL] = 2;
	data.metaDataLEV[GEM_STONE_VALLEY].name_LNG = 1;
	data.metaDataLEV[N_SANITY_BEACH + 1].name_LNG = 2;
	data.metaDataLEV[4].name_LNG = 3;
	data.AdvCups[1].lngIndex_CupName = 4;
	s_ap.attached = s_ap.ready = true;
	static const int factors[] = {1000, 833, 750};
	for (int i = 0; i < (int)len(factors); ++i)
	{
		factor = factors[i];
		CTR_TEST_SECTION(i ? i == 1 ? "16:10" : "16:9" : "4:3");
		HubPages();
		HubRoot();
		RaceSetupTitle();
		LongValues();
		PageRoutes();
		SummaryPages();
		ShopPage();
		OptionsPage();
	}
	return CtrTest_Summary();
}
