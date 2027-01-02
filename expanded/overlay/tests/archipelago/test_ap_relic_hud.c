// The times of a hosted Relic Race on the screen: one on the race HUD, three on
// the pause menu, the earned one on the results. The real clock, pause panel,
// session and font metrics; only the room, the clock's text buffer and the last
// drawing step are doubles.
#include <shared/ctr_test.h>
#include <common.h>
#include <widescreen.h>
#include <game/DecalFont.c>

struct Line { char text[200]; int left, right, y, height, font, color; };
static struct Line lines[32];
static int lineCount;
static RECT panel;
static int panels;

static void Keep(const char *text, int x, int y, int font, int flags, int scale)
{
	if (lineCount >= (int)len(lines)) { CtrTest_Bail("too many lines"); }
	const int width = DecalFont_GetLineWidth((char *)text, (s16)font) * scale / FP(1.0);
	const int left = flags & JUSTIFY_CENTER ? x - width / 2 : flags & JUSTIFY_RIGHT ? x - width : x;
	struct Line *line = &lines[lineCount++];
	*line = (struct Line){.left = left, .right = left + width, .y = y, .height = data.font_charPixHeight[font],
	                      .font = font, .color = flags & 0xfff};
	snprintf(line->text, sizeof(line->text), "%s", text);
}
#define DecalFont_DrawLine(text, x, y, font, flags) Keep(text, x, y, font, flags, FP(1.0))
#define DecalFont_DrawLineOT(text, x, y, font, flags, ot) ((void)(ot), Keep(text, x, y, font, flags, FP(1.0)))
#define DecalFont_DrawLineScaledOT(text, x, y, font, flags, scale, ot) ((void)(ot), Keep(text, x, y, font, flags, scale))
#include <game/widescreen.c>
#include <game/adventure-rules/ArchipelagoSession.c>
#include <game/UI/UI_Clock.c>
#include <game/UI/UI_Chaos.c>

struct sData sdata_static;
struct rData rdata;
struct Data data;
NativeConfig g_config;
ctr_seed_config ctr_cfg;
AP_WumpaShopConfig ctr_wumpa_shop;
AP_WinLogic ctr_win_logic;
static struct GameTracker game;
static struct Driver player;
static struct DB buffer;
static char *strings[LNG_TRY_AGAIN + 1];

enum { S = 1, G = 2, P = 4, LEVEL = 6, CUSTOM_LEVEL = 200, PAD = 9 };
static ctr_content_pad pad = {
	.physical = PAD, .occupied = 1, .retail_id = LEVEL, .racer_lock = -1, .mode_count = 1,
	.modes = {AP_CONTENT_MODE_RELIC}, .stages = {1}, .box_spots = 1, .room_title = "Roo's Tubes",
};
static ctr_content_hidden hidden;
static int roomTimes[3];
static unsigned checkedTiers;
static bool online = true, hosted = true, connected = true;
static int savedLaps, localGrade = -1;

static int Tier(long long code) { return code >= 11 && code <= 13 ? (int)code - 11 : -1; }
int ap_net_location_exists(long long code) { return online && code > 0; }
int ap_net_location_checked(long long code)
{
	const int tier = Tier(code);
	return online && tier >= 0 && checkedTiers >> tier & 1;
}
const ctr_content_pad *ap_content_plan_pad(int id) { return id == PAD ? &pad : NULL; }
const ctr_content_hidden *ap_content_plan_hidden(void) { return &hidden; }
int ap_net_discovered(int id) { (void)id; return 0; }
int ap_net_is_connected(void) { return connected; }
int ap_net_doors_ready(void) { return 1; }
int ap_net_status(void) { return 0; }
const char *ap_net_last_error(void) { return ""; }
int ap_content_plan_active(void) { return 1; }
int ap_xroute_is_live(ap_xroute_session *s, const ap_xroute *route) { return s && route->attempt != 0; }
// A retail track reads the table the room was made with, a custom one its package.
int ap_xroute_relic_target(const ap_xroute_io *io, const ctr_content_pad *p, int tier)
{
	return p->retail_id >= 0 ? io->retail_target(p->retail_id, tier) : roomTimes[tier];
}
int ap_xroute_boss_id(const ap_xroute *route) { (void)route; return -1; }
int ap_xvenue_pad_source(const ctr_content_pad *p, int mode) { (void)mode; return p->retail_id; }
int ap_xvenue_leg_source(const ctr_content_leg *leg) { (void)leg; return -1; }
int ArchipelagoVenue_Level(int source) { return source; }
int ap_xroute_plain_left(const ap_xroute_io *io, const ctr_content_pad *p) { (void)io; (void)p; return 1; }
const ctr_content_checks *ap_content_plan_checks(void) { static const ctr_content_checks checks = {0}; return &checks; }
unsigned ap_net_boss_won_bits(void) { return 0; }
int ap_net_boss_won_known(void) { return 1; }
long long ap_net_wumpa_lifetime(void) { return 0; }
enum ArchipelagoRacerState ArchipelagoKart_RacerState(int racer) { (void)racer; return AP_RACER_AVAILABLE; }

int AP_RelicRuntimeActive(void) { return 0; }
int GAMEPROG_AdventureTimeLimit(int time) { return time; }
bool AdventureSession_HasPadHost(void) { return hosted; }
int AdventureSession_RelicBest(int level) { (void)level; return -1; }
int AdventureSession_RelicNext(int level) { (void)level; return 0; }
int AdventureSession_PadOfLevel(int level) { return level; }
int MainGameEnd_RelicTier(struct GameTracker *g, struct Driver *d) { (void)g; (void)d; return localGrade; }
b32 MainGameEnd_GotAllTimeCrates(struct GameTracker *g) { (void)g; return false; }
void MainGameEnd_Initialize(void) {}
void UI_SaveLapTime(int lap, int time, s16 id) { (void)lap; (void)time; (void)id; savedLaps++; }
// As in GAMEPROG.c: the room's clock, or else the local one.
enum { LOCAL_TIME = 57600 };
int GAMEPROG_RelicTargetTime(int level, int tier)
{
	const int target = hosted ? ArchipelagoSession_RelicTarget(level, tier) : -1;
	return target >= 0 ? target : LOCAL_TIME * (4 - tier);
}
char *RECTMENU_DrawTime(s32 t)
{
	static char text[24];
	snprintf(text, sizeof(text), "%d:%d%d:%d%d", (int)(t / 57600), (int)(t / 9600 % 6), (int)(t / 960 % 10), (int)(t / 96 % 10), (int)((long long)t * 100 / 960 % 10));
	return text;
}
void RECTMENU_DrawInnerRect(RECT *rect, int type, u32 *ot) { (void)type; (void)ot; panel = *rect; ++panels; }

static const struct Line *Find(const char *text)
{
	for (int i = 0; i < lineCount; ++i) { if (!strcmp(lines[i].text, text)) { return &lines[i]; } }
	return NULL;
}

static void CheckClear(const char *what)
{
	for (int i = 0; i < lineCount; ++i)
	{
		const struct Line *a = &lines[i];
		bool clear = a->left >= 0 && a->right <= SCREEN_WIDTH && a->y >= 0 && a->y + a->height <= SCREEN_HEIGHT;
		for (int k = 0; k < i; ++k)
		{
			const struct Line *b = &lines[k];
			clear &= a->y >= b->y + b->height || b->y >= a->y + a->height || a->left >= b->right || b->left >= a->right;
		}
		if (!clear) { printf("  %s, aspect %d: \"%s\" from %d to %d, row %d\n", what, g_config.aspectRatio, a->text, a->left, a->right, a->y); }
		CTR_TEST_CHECK(clear, "every line is on the screen and over no other");
	}
}

static void Start(unsigned locations, unsigned done)
{
	for (int i = 0; i < 3; ++i) { pad.relic_locations[i] = locations >> i & 1 ? 11 + i : 0; }
	checkedTiers = done;
	online = connected = true;
	s_ap.challengeFinished = false;
	s_ap.relicGrade = -1;
	s_ap.attempt.attempt++;
}

// Draws the race HUD at this time and returns its one tier, or -1.
static int Hud(int elapsed)
{
	static const char *const names[] = {"SAPPHIRE", "GOLD", "PLATINUM"};
	static const int colors[] = {TROPY_LIGHT_BLUE, PAPU_YELLOW, SILVER};
	player.timeElapsedInRace = elapsed;
	lineCount = 0;
	UI_DrawRaceClock(UI_RACE_CLOCK_HUD_X, UI_RACE_CLOCK_HUD_Y, UI_RACE_CLOCK_SHOW_CURRENT_TIME, &player);
	int shown = -1, count = 0;
	for (int i = 0; i < 3; ++i)
	{
		const struct Line *name = Find(names[i]);
		if (!name) { continue; }
		shown = i;
		++count;
		CTR_TEST_CHECK(name->color == colors[i] && name[1].color == colors[i], "name and time have the color of the tier");
		CTR_TEST_CHECK(!strcmp(name[1].text, RECTMENU_DrawTime(GAMEPROG_RelicTargetTime(game.levelID, i))), "the room's time");
	}
	CTR_TEST_CHECK(Find("TIME") && lineCount >= 4, "the elapsed time stays");
	if (count == 1) { CheckClear("race"); }
	else
	{
		// Unmodified Expanded uses a 16-pixel pitch for its 17-pixel clock.
		CTR_TEST_CHECK(count == 3 && lines[2].y == UI_RACE_CLOCK_HUD_Y + 24 &&
		               lines[4].y == lines[2].y + 24 && lines[6].y == lines[4].y + 24,
		               "the three fallback rows keep Expanded's positions");
	}
	return count == 1 ? shown : -1;
}

static void Pause(void)
{
	lineCount = panels = 0;
	game.gameMode1 |= PAUSE_1;
	sdata->ptrActiveMenu = &data.menuAdvRace;
	UI_ArchipelagoPause_Draw(&game);
	game.gameMode1 &= ~PAUSE_1;
	sdata->ptrActiveMenu = NULL;
}

static void Ladder(void)
{
	const int *t = data.RelicTime + LEVEL * 3;
	CTR_TEST_SECTION("The highest unchecked tier");
	for (unsigned locations = 0; locations < 8; ++locations)
	{
		for (unsigned done = 0; done < 8; ++done)
		{
			const unsigned open = locations & ~done;
			Start(locations, locations & done);
			CTR_TEST_CHECK_EQ(Hud(0), open & P ? 2 : open & G ? 1 : open & S ? 0 : 2, "the hardest one the room wants, else Platinum");
			// Past every time the last wanted one stays.
			CTR_TEST_CHECK_EQ(Hud(t[0] + 5000), open & S ? 0 : open & G ? 1 : 2, "the easiest one the room wants stays");
		}
	}

	CTR_TEST_SECTION("Step down strictly after the time");
	Start(S | G | P, 0);
	CTR_TEST_CHECK_EQ(Hud(t[2]), 2, "Platinum on its own tick");
	CTR_TEST_CHECK_EQ(Hud(t[2] + 1), 1, "Gold one tick later");
	CTR_TEST_CHECK_EQ(Hud(t[1]), 1, "Gold on its own tick");
	CTR_TEST_CHECK_EQ(Hud(t[1] + 1), 0, "Sapphire one tick later");
	CTR_TEST_CHECK_EQ(Hud(t[0] + 1), 0, "Sapphire stays");
	Start(S | G | P, 0);
	Hud(0);
	CTR_TEST_CHECK_EQ(Hud(t[1] + 1), 0, "a penalty crate passes two times at once");
	Start(S | G | P, G);
	Hud(0);
	CTR_TEST_CHECK_EQ(Hud(t[2] + 1), 0, "a checked Gold is passed over");

	CTR_TEST_SECTION("Restart, reconnect and restore");
	Start(S | G | P, 0);
	Hud(t[1] + 1);
	s_ap.attempt.attempt++;
	CTR_TEST_CHECK_EQ(Hud(0), 2, "a restart begins at the top");
	CTR_TEST_CHECK_EQ(Hud(t[2] + 1), 1, "and steps down again");
	CTR_TEST_CHECK_EQ(Hud(100), 2, "so does a clock that went back");
	Start(S | G | P, 0);
	CTR_TEST_CHECK_EQ(Hud(t[2] + 1), 1, "first drawn in the middle of a race");
	online = connected = false;
	CTR_TEST_CHECK_EQ(Hud(t[2] + 2), 1, "a lost connection keeps the target");
	online = connected = true;
	CTR_TEST_CHECK_EQ(Hud(t[2] + 3), 1, "and so does the new one");
	checkedTiers = G;
	CTR_TEST_CHECK_EQ(Hud(t[2] + 4), 0, "a check that came from the server gives way");
	checkedTiers = G | S;
	CTR_TEST_CHECK_EQ(Hud(t[2] + 5), 0, "never back up to a missed Platinum");
	Start(S | G | P, G | P);
	online = false;
	Hud(10);
	online = true;
	CTR_TEST_CHECK_EQ(Hud(11), 0, "a race that began without the check list corrects itself");
}

static void Finish(void)
{
	const int *t = data.RelicTime + LEVEL * 3;
	CTR_TEST_SECTION("Finish and results");
	for (int grade = -1; grade < 3; ++grade)
	{
		Start(S | G | P, 0);
		const int time = grade < 0 ? t[0] + 1 : t[grade];
		const int before = Hud(time);
		CTR_TEST_CHECK_EQ(before, grade < 0 ? 0 : grade, "the target at the line is the grade");
		s_ap.challengeFinished = true;
		s_ap.relicGrade = grade;
		checkedTiers = grade < 0 ? 0 : (2u << grade) - 1;
		CTR_TEST_CHECK_EQ(Hud(time), before, "the sent checks do not move it");
		// The results count ten seconds off the clock of a perfect race.
		player.timeElapsedInRace = time - 9600;
		lineCount = 0;
		UI_DrawRaceClock(256, 42, UI_RACE_CLOCK_SHOW_RESULTS, &player);
		static const char *const names[] = {"TRY AGAIN", "SAPPHIRE", "GOLD", "PLATINUM"};
		for (int i = 0; i < 4; ++i) { CTR_TEST_CHECK(!Find(names[i]) == (i != grade + 1), "the results name the earned grade alone"); }
		CTR_TEST_CHECK_EQ(lineCount, grade < 0 ? 3 : 4, "with its time");
	}
	Start(S | G | P, 0);
	Hud(t[2] + 1);
	s_ap.challengeFinished = true;
	s_ap.relicGrade = 2;
	CTR_TEST_CHECK_EQ(Hud(t[2] + 1), 2, "a perfect bonus can earn more than the target");
}

static void Freeze(void)
{
	CTR_TEST_SECTION("Freeze");
	Start(S | G | P, 0);
	const int target = Hud(5000);
	CTR_TEST_CHECK_EQ(lines[1].color, ORANGE, "the running clock");
	game.frozenTimeRemaining = 2880;
	CTR_TEST_CHECK_EQ(Hud(5000), target, "a stopped clock keeps the target");
	CTR_TEST_CHECK_EQ(lines[1].color, PERIWINKLE, "and has its own color");
	// Where UI_RenderFrame_Racing writes the countdown.
	const int x = UI_RACE_CLOCK_HUD_X + DecalFont_GetLineWidthStrlen("TIME", -1, FONT_SMALL) + 8;
	Keep("FREEZE 99.9", x, UI_RACE_CLOCK_HUD_Y, FONT_SMALL, PERIWINKLE, FP(1.0));
	CheckClear("freeze");
	game.frozenTimeRemaining = 0;
}

static void PausePage(void)
{
	CTR_TEST_SECTION("Pause");
	static const char *const names[] = {"SAPPHIRE", "GOLD", "PLATINUM"};
	static const int colors[] = {TROPY_LIGHT_BLUE, PAPU_YELLOW, SILVER};
	for (int boxes = 0; boxes < 2; ++boxes)
	{
		Start(S | G | P, S | G | P);
		pad.box_count = boxes ? 3 : 0;
		for (int i = 0; i < boxes * 3; ++i) { pad.box_locations[i] = 21 + i; }
		Pause();
		CheckClear("pause");
		CTR_TEST_CHECK(panels == 1 && lineCount == 7 + boxes && Find("Roo's Tubes"), "the track and three tiers");
		CTR_TEST_CHECK(!Find("AP BOXES 0/3") == !boxes, "its boxes only where it has them");
		for (int i = 0; i < 3; ++i)
		{
			const struct Line *name = Find(names[i]);
			CTR_TEST_CHECK(name && name->color == colors[i] && name[1].color == colors[i] &&
			               !strcmp(name[1].text, RECTMENU_DrawTime(data.RelicTime[LEVEL * 3 + i])), "each name with its own time and color");
		}
		// Title and six rows: Kart Setup and Chaos Rules on top of the retail four.
		const int menuHeight = data.font_charPixHeight[FONT_BIG] + 9 + 6 * data.font_charPixHeight[FONT_SMALL];
		const int menuBottom = 0x6c - menuHeight / 2 - 4 + menuHeight + 8;
		CTR_TEST_CHECK(panel.y > menuBottom && panel.y + panel.h <= SCREEN_HEIGHT, "the panel fits below the pause menu");
		for (int i = 0; i < lineCount; ++i)
		{
			CTR_TEST_CHECK(lines[i].left >= panel.x && lines[i].right <= panel.x + panel.w &&
			               lines[i].y >= panel.y && lines[i].y + lines[i].height <= panel.y + panel.h, "every line inside the panel");
		}
	}
	pad.box_count = 0;
	hidden.present = hidden.pad[PAD] = 1;
	Pause();
	CTR_TEST_CHECK(Find("CURRENT TRACK") && !Find("Roo's Tubes") && Find("PLATINUM"), "a hidden pad keeps its name");
	hidden = (ctr_content_hidden){0};
	connected = false;
	Pause();
	CTR_TEST_CHECK(Find("ARCHIPELAGO") && Find("GOLD"), "the times stay during an outage");
	CheckClear("outage");
	connected = true;

	// The other races keep the panel they had.
	game.gameMode1 &= ~RELIC_RACE;
	s_ap.attempt.mode = AP_CONTENT_MODE_TROPHY;
	Pause();
	CTR_TEST_CHECK(!panels && !lineCount, "no panel in a race without boxes");
	pad.modes[0] = AP_CONTENT_MODE_TROPHY;
	pad.box_count = 3;
	Pause();
	CTR_TEST_CHECK(panels == 1 && panel.y == 180 && panel.h == 32 && lineCount == 2 && lines[0].y == 183 && lines[1].y == 197,
	               "the boxes of another race stay where they were");
	pad.box_count = 0;
	pad.modes[0] = s_ap.attempt.mode = AP_CONTENT_MODE_RELIC;
	game.gameMode1 |= RELIC_RACE;
}

static void Fallback(void)
{
	CTR_TEST_SECTION("Custom tracks and missing times");
	pad.retail_id = -1;
	game.levelID = s_ap.attempt.host_level = CUSTOM_LEVEL;
	roomTimes[0] = 700000; roomTimes[1] = 650000; roomTimes[2] = 610000;
	Start(S | G | P, P);
	CTR_TEST_CHECK_EQ(Hud(0), 1, "a custom track uses the times of its package");
	CTR_TEST_CHECK(Find(RECTMENU_DrawTime(650000)) != NULL, "also past ten minutes");
	Pause();
	CheckClear("long times");
	CTR_TEST_CHECK(Find(RECTMENU_DrawTime(610000)) != NULL, "and lists them on the pause menu");
	roomTimes[2] = -1;
	CTR_TEST_CHECK(Hud(0) < 0 && Find("SAPPHIRE") && Find("GOLD") && Find("PLATINUM"), "an incomplete set keeps the three rows");
	Pause();
	CTR_TEST_CHECK(!panels, "and no empty panel");
	pad.retail_id = LEVEL;
	game.levelID = s_ap.attempt.host_level = LEVEL;

	hosted = s_ap.attached = false;
	CTR_TEST_CHECK(Hud(0) < 0 && Find("SAPPHIRE") && Find("GOLD") && Find("PLATINUM"), "without Archipelago all three stay on the HUD");
	Pause();
	CTR_TEST_CHECK(!panels && !lineCount, "and the pause menu stays bare");
	hosted = s_ap.attached = true;
}

int main(void)
{
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	sdata->lngStrings = strings;
	strcpy(sdata->raceClockStr, " :  :  ");
	strcpy(rdata.s_timeString_empty, "  :  :  ");
	strings[LNG_TIME] = "TIME";
	strings[LNG_YOUR_TIME] = "YOUR TIME";
	strings[LNG_SAPPHIRE] = "SAPPHIRE";
	strings[LNG_GOLD] = "GOLD";
	strings[LNG_PLATINUM] = "PLATINUM";
	strings[LNG_TRY_AGAIN] = "TRY AGAIN";
	// The values of the retail font, zGlobal_DATA.c.
	data.font_charPixWidth[FONT_BIG] = 17;
	data.font_charPixWidth[FONT_SMALL] = 13;
	data.font_charPixHeight[FONT_BIG] = 17;
	data.font_charPixHeight[FONT_SMALL] = 8;
	data.font_puncPixWidth[FONT_BIG] = 11;
	data.font_puncPixWidth[FONT_SMALL] = 7;
	data.RelicTime[LEVEL * 3] = 96000;
	data.RelicTime[LEVEL * 3 + 1] = 86400;
	data.RelicTime[LEVEL * 3 + 2] = 76800;
	game.drivers[0] = &player;
	game.numPlyrCurrGame = 1;
	game.numLaps = 3;
	game.levelID = LEVEL;
	game.gameMode1 = ADVENTURE_MODE | RELIC_RACE;
	game.backBuffer = &buffer;
	s_ap.attached = s_ap.ready = true;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_RELIC,
	                          .physical = PAD, .host_level = LEVEL, .laps = 3};
	for (int aspect = 0; aspect < 4; ++aspect)
	{
		static const char *const names[] = {"4:3", "16:9", "16:10", "21:9"};
		CTR_TEST_SECTION(names[aspect]);
		g_config.aspectRatio = aspect;
		Ladder();
		Finish();
		Freeze();
		PausePage();
		Fallback();
	}
	return CtrTest_Summary();
}
