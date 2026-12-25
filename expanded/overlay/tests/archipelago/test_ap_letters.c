// Room 33 shuffled Cortex Castle. Inventory and attempts have different lifetimes.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
static struct GameTracker game;
static struct Driver player, rival;
static int sends;
static long long lastCode;
static ctr_content_checks settings = {.lettersanity = 2, .letters_per_track = 3};
static ctr_content_pad venue = {
	.physical = 3, .occupied = 1, .retail_id = 10, .racer_lock = -1,
	.mode_count = 1, .modes = {AP_CONTENT_MODE_CTR}, .stages = {1},
	.letter_items = {35010178, 35010179, 35010180},
	.letter_locations = {35012539, 35012540, 35012541},
	.room_title = "Cortex Castle",
};

int ap_xroute_is_live(ap_xroute_session *s, const ap_xroute *route) { return s && route->attempt == 1; }
const ctr_content_pad *ap_content_plan_pad(int id) { return id == 3 ? &venue : NULL; }
const ctr_content_checks *ap_content_plan_checks(void) { return &settings; }
const ctr_content_hidden *ap_content_plan_hidden(void) { static ctr_content_hidden none; return &none; }
int ap_net_discovered(int id) { return 0; }
const char *LANG_GetString(s32 stringIndex) { return ""; }
int ap_net_location_exists(long long code) { return code > 0; }
int ap_net_location_checked(long long code) { return code == 35012540; }
void ap_net_send_location(long long code) { sends++; lastCode = code; }
AP_WinLogic ctr_win_logic;
unsigned ap_net_boss_won_bits(void) { return 0; }
int RB_CtrLetter_ThCollide(struct Thread *letterTh, struct Thread *driverTh, void *funcThCollide, struct ScratchpadStruct *sps) { return 0; }
bool apShareLogic;
static int reported;
void AP_LogicPickup(int code) { reported += code > 0 && !sends; }
enum ArchipelagoRacerState ArchipelagoKart_RacerState(int racer) { (void)racer; return AP_RACER_AVAILABLE; }

// A new connection to a room with other letter settings.
static void Room(int mode, int count, unsigned drawn)
{
	settings.lettersanity = mode;
	settings.letters_per_track = count;
	for (int i = 0; i < 3; i++)
	{
		const bool on = drawn >> i & 1;
		venue.letter_locations[i] = mode < 3 && on ? 35012539 + i : 0;
		venue.letter_items[i] = mode == 3 || (mode == 2 && on) ? 35010178 + i : 0;
	}
	memset(s_ap.letterItems, 0, sizeof(s_ap.letterItems));
	memset(s_ap.letterChecks, 0, sizeof(s_ap.letterChecks));
	memset(&s_ap.feed, 0, sizeof(s_ap.feed));
	s_ap.letterAnnounced = s_ap.letterHeld = s_ap.letters = 0;
	sends = 0;
}

static unsigned Pick(void)
{
	for (int i = 0; i < 3; i++) { ArchipelagoSession_CollectLetter(&player, STATIC_C + i); }
	return s_ap.letters;
}

static void TestSettings(void)
{
	int required;
	Room(1, 1, 4);
	apShareLogic = true;
	Pick();
	CTR_TEST_CHECK(reported == 1 && sends == 1, "a shared pickup is reported once, before its check is sent");
	apShareLogic = false;
	Room(1, 1, 4);
	CTR_TEST_CHECK_EQ(Pick(), 7, "checks only: every letter can be picked up");
	CTR_TEST_CHECK(sends == 1 && lastCode == 35012541, "and only the drawn one is a check");
	CTR_TEST_CHECK(HostLettersReady(&venue, &required) == 3 && required == 3, "the token needs all three");

	Room(2, 1, 4);
	CTR_TEST_CHECK_EQ(Pick(), 0, "nothing without its item");
	HostLetterReceive(35010178);
	HostLetterNotices(false);
	CTR_TEST_CHECK(Pick() == 0 && s_ap.feed.qcount == 0, "a letter this room did not draw stays shut");
	HostLetterReceive(35010180);
	HostLetterNotices(false);
	CTR_TEST_CHECK(Pick() == 4 && sends == 1 && lastCode == 35012541, "the drawn letter pays");
	CTR_TEST_CHECK(HostLettersReady(&venue, &required) == 1 && required == 1 && s_ap.feed.qcount == 1, "one letter is a complete set");

	Room(3, 0, 0);
	HostLetterReceive(35010178);
	HostLetterReceive(35010179);
	HostLetterNotices(false);
	CTR_TEST_CHECK(Pick() == 3 && !sends && !s_ap.feed.qcount, "items only: no checks, and not yet complete");
	HostLetterReceive(35010180);
	HostLetterNotices(false);
	CTR_TEST_CHECK(Pick() == 7 && !sends && s_ap.feed.qcount == 1, "the last item completes the set");
	CTR_TEST_CHECK(HostLettersReady(&venue, &required) == 3 && required == 3, "all three count");
}

static int when = AP_REVEAL_NEVER, scouted;
static unsigned itemFlags;
int ap_content_plan_reveal_pickups(void) { return when; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags)
{
	*flags = itemFlags;
	return scouted;
}

static void TestPickupColours(void)
{
	scouted = 1;
	itemFlags = 1;
	CTR_TEST_CHECK_EQ(PickupTint(5, NATIVE_TINT_GREEN), NATIVE_TINT_GREEN, "without the setting a pickup stays green");
	when = AP_REVEAL_AFTER_UNLOCK;
	CTR_TEST_CHECK_EQ(PickupTint(5, NATIVE_TINT_GREEN), NATIVE_TINT_GREEN, "and before AP Pickup Colours");
	s_ap.pickupColors = true;
	CTR_TEST_CHECK_EQ(PickupTint(5, NATIVE_TINT_GREEN), NATIVE_TINT_PROGRESSION, "that item brings the colour");
	when = AP_REVEAL_ALWAYS;
	s_ap.pickupColors = false;
	itemFlags = 2;
	CTR_TEST_CHECK_EQ(PickupTint(5, NATIVE_TINT_GREEN), NATIVE_TINT_USEFUL, "always needs no item");
	itemFlags = 0;
	CTR_TEST_CHECK_EQ(PickupTint(5, NATIVE_TINT_GREEN), NATIVE_TINT_FILLER, "filler");
	itemFlags = 4;
	CTR_TEST_CHECK_EQ(PickupTint(5, NATIVE_TINT_GREEN), NATIVE_TINT_TRAP, "trap");
	scouted = 0;
	CTR_TEST_CHECK_EQ(PickupTint(5, NATIVE_TINT_GREEN), NATIVE_TINT_GREEN, "an unknown item stays green");

	// All three letters have checks, T's is done and only C can be picked up.
	Room(2, 3, 7);
	HostLetterReceive(35010178);
	HostLetterReceive(35010179);
	struct Model model = {.id = STATIC_C};
	struct Thread thread = {.funcThCollide = (void *)RB_CtrLetter_ThCollide};
	struct Instance letter = {.model = &model, .thread = &thread}, shown = {.model = &model};
	CTR_TEST_CHECK_EQ(LetterTint(&letter), NATIVE_TINT_NONE, "a letter with an unknown item keeps its look");
	scouted = 1;
	CTR_TEST_CHECK_EQ(LetterTint(&letter), NATIVE_TINT_TRAP, "a letter on the track shows its item");
	CTR_TEST_CHECK_EQ(LetterTint(&shown), NATIVE_TINT_NONE, "the letters of the race display keep their look");
	model.id = STATIC_T;
	CTR_TEST_CHECK_EQ(LetterTint(&letter), NATIVE_TINT_NONE, "a finished check has no colour");
	model.id = STATIC_R;
	CTR_TEST_CHECK_EQ(LetterTint(&letter), NATIVE_TINT_NONE, "nor a letter that needs its item");
	when = AP_REVEAL_NEVER;
	model.id = STATIC_C;
	CTR_TEST_CHECK_EQ(LetterTint(&letter), NATIVE_TINT_NONE, "nor any letter without the setting");
}

int main(void)
{
	sdata->gGT = &game;
	game.drivers[0] = &player;
	game.numPlyrCurrGame = 1;
	game.gameMode1 = ADVENTURE_MODE;
	game.gameMode2 = TOKEN_RACE;
	game.levelID = 10;
	game.numLaps = 3;
	s_ap.attached = s_ap.ready = true;
	s_ap.attempt = (ap_xroute){.kind = AP_XROUTE_STANDALONE, .attempt = 1, .mode = AP_CONTENT_MODE_CTR,
	                          .physical = 3, .host_level = 10, .laps = 3};
	HostLetterReceive(35010139);
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&player, STATIC_C), 0, "wrong track item cannot unlock this C");
	HostLetterReceive(35010178);
	CTR_TEST_CHECK_EQ(ArchipelagoSession_LetterAvailable(STATIC_C), 1, "mid-race receipt enables physical pickup");
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&rival, STATIC_C), 0, "rival cannot check a letter");
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&player, STATIC_T), 0, "checked T still needs its item");
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&player, STATIC_C), 1, "C pays on contact");
	CTR_TEST_CHECK_EQ(lastCode, 35012539, "C location follows shuffled destination");
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&player, STATIC_C), 0, "duplicate collision");
	s_ap.letters = 0;
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&player, STATIC_C), 1, "retry still needs contact");
	HostLetterReceive(35010179);
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&player, STATIC_T), 1, "server-checked T can still be collected");
	CTR_TEST_CHECK_EQ(sends, 1, "retry and checked T do not send duplicates");
	HostLetterReceive(35010180);
	venue.keys = 1;
	HostLetterNotices(true);
	CTR_TEST_CHECK_EQ(s_ap.feed.qcount, 0, "hold the set behind a hub gate");
	venue.keys = 0;
	HostLetterNotices(false);
	HostLetterNotices(false);
	CTR_TEST_CHECK_EQ(s_ap.feed.qcount, 1, "announce complete set once when reachable");
	game.levelID = 3;
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&player, STATIC_R), 0, "wrong level refuses contact");
	game.levelID = 10;
	CTR_TEST_CHECK_EQ(ArchipelagoSession_CollectLetter(&player, STATIC_R), 1, "R contact");
	CTR_TEST_CHECK_EQ(s_ap.letters, 7, "three physical contacts for race settlement");
	CTR_TEST_CHECK_EQ(sends, 2, "only new checks sent");
	CTR_TEST_CHECK_EQ(lastCode, 35012541, "R location");
	TestSettings();
	TestPickupColours();
	return CtrTest_Summary();
}
