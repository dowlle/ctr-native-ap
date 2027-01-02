// The native client's DeathLink rules on Expanded's session, options and races.
// The pure decisions are covered by tools/test-deathlink-race-loss.c in the AP checkout.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
ctr_seed_config ctr_cfg;
AP_WinLogic ctr_win_logic;
int g_dbg_wireframeMode;

enum { WIN = 35020001, TRACK = TIGER_TEMPLE, SENT_WAIT = 60, RECEIVED_WAIT = 150 };
static struct GameTracker game;
static struct Driver drivers[RACE_FIELD_CONFIG_MAX_RACERS];
static ctr_content_pad pad;
static bool connected, tagged, collected, lands;
static int sent, hits, ends, converted;
static bool forcedAtEnd;
static char cause[128];
static struct { char cause[64], source[32]; } inbox[4];
static int inboxCount;

void AP_LogLine(const char *msg) { (void)msg; }
int ctr_cfg_active(void) { return 1; }
int ap_net_is_connected(void) { return connected; }
int ap_net_identity_hash(unsigned long long *out) { *out = 7; return 1; }
int ap_net_location_checked(long long code) { return code == WIN && collected; }
unsigned ap_net_boss_won_bits(void) { return 0; }
int ap_content_plan_active(void) { return 1; }
const ctr_content_pad *ap_content_plan_pad(int physical) { return physical == TRACK ? &pad : NULL; }
void ap_net_deathlink_enable(void) { tagged = true; }
void ap_net_deathlink_disable(void) { tagged = false; }
void ap_net_deathlink_send(const char *text) { sent++; snprintf(cause, sizeof(cause), "%s", text); }
int ap_net_deathlink_take_dropped(void) { return 0; }
int ap_net_deathlink_take(char *causeText, int causeSize, char *source, int sourceSize)
{
	if (!inboxCount) { return 0; }
	snprintf(causeText, causeSize, "%s", inbox[0].cause);
	snprintf(source, sourceSize, "%s", inbox[0].source);
	memmove(inbox, inbox + 1, sizeof(inbox) - sizeof(inbox[0]));
	inboxCount--;
	return 1;
}
b32 LOAD_IsOpen_RacingOrBattle(void) { return game.overlayIndex_Threads == OVERLAY_INDEX_RACING_OR_BATTLE; }
void BOTS_Driver_Convert(struct Driver *driver) { CTR_TEST_CHECK(driver == &drivers[0], "only the player's kart stops"); converted++; }
void MainGameEnd_Initialize(void)
{
	ends++;
	forcedAtEnd = AP_RaceAttemptIsForcedLoss();
	AP_DeathLinkOnRaceEnd(&game, &drivers[0]);
	game.gameMode1 |= END_OF_RACE;
}
int RB_Hazard_HurtDriver(struct Driver *victim, int type, struct Driver *attacker, int reason)
{
	(void)attacker;
	hits++;
	if (lands) { AP_DeathLinkOnHit(victim, type, reason); }
	return lands;
}

static int rungs;
int ap_xroute_rungs(ap_xroute_session *session, const ap_xroute_io *io, const ap_xroute *route, int place, int finished, ap_xroute_award *award)
{
	(void)session; (void)io; (void)route; (void)place; (void)finished; (void)award;
	rungs++;
	return AP_XROUTE_E_STALE;
}
static struct { int calls, rank, leader, forced; } cupResult;
int ap_xcup_leg_result(ap_xcup *cup, const ap_xroute_io *io, int level, int leg, int rank, int leader, int forced, ap_xroute_award *award)
{
	(void)cup; (void)io; (void)level; (void)leg; (void)award;
	cupResult.calls++;
	cupResult.rank = rank;
	cupResult.leader = leader;
	cupResult.forced = forced;
	return AP_XCUP_E_NONE; // what a result pays is covered by tools/test-expanded-cup.cpp
}
void ap_net_boss_won_record(unsigned bit) { (void)bit; abort(); }
int ap_net_location_exists(long long code) { (void)code; abort(); }
// The session's route table names these. No test here asks the route.
int ap_net_boss_won_known(void) { abort(); }
long long ap_net_wumpa_lifetime(void) { abort(); }
void ap_net_send_location(long long code) { (void)code; abort(); }
int ArchipelagoVenue_Level(int source) { (void)source; abort(); }
enum ArchipelagoRacerState ArchipelagoKart_RacerState(int racer) { (void)racer; abort(); }
AP_WumpaShopConfig ctr_wumpa_shop;

static void Frames(int count) { while (count--) { HostDeathFrame(); } }

static void Receive(const char *source, const char *text)
{
	snprintf(inbox[inboxCount].source, sizeof(inbox[0].source), "%s", source);
	snprintf(inbox[inboxCount++].cause, sizeof(inbox[0].cause), "%s", text);
}

static void StartRace(void)
{
	game.gameMode1 = ADVENTURE_MODE;
	game.overlayIndex_Threads = OVERLAY_INDEX_RACING_OR_BATTLE;
	game.trafficLightsTimer = -960;
	for (int i = 0; i < game.numPlyrCurrGame + game.numBotsNextGame; ++i)
	{
		drivers[i] = (struct Driver){.driverID = (u8)i, .driverRank = (s16)i, .kartState = KS_NORMAL};
		game.drivers[i] = game.driversInRaceOrder[i] = &drivers[i];
	}
	drivers[0].lastValid = (struct QuadBlock *)&pad;
	AP_RaceAttempt_OnLevelStart(&game);
}

static void Begin(int receive, int send)
{
	memset(&s_ap, 0, sizeof(s_ap));
	memset(&ctr_cfg, 0, sizeof(ctr_cfg));
	memset(&game, 0, sizeof(game));
	ctr_cfg.death_link = receive;
	ctr_cfg.death_link_send = send;
	ctr_cfg.deathlink_amnesty = 1;
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.levelID = TRACK;
	game.numPlyrCurrGame = 1;
	game.numBotsNextGame = 7;
	pad = (ctr_content_pad){.occupied = 1, .trophy_location = WIN};
	s_ap.attached = connected = lands = true;
	s_ap.attempt = (ap_xroute){.attempt = 1, .kind = AP_XROUTE_STANDALONE, .physical = TRACK, .mode = AP_CONTENT_MODE_TROPHY, .host_level = TRACK};
	tagged = collected = forcedAtEnd = false;
	sent = hits = ends = converted = inboxCount = 0;
	HostDeathConnected();
	StartRace();
	Frames(RECEIVED_WAIT); // the wait after a death outlives a connection
}

static const AP_FeedLine *Line(int back)
{
	const AP_FeedLines *feed = &s_ap.feed;
	return back < feed->qcount ? &feed->queue[(feed->qhead + feed->qcount - 1 - back) % AP_FEED_QUEUE_MAX] : NULL;
}

static void Fall(void)
{
	drivers[0].kartState = KS_MASK_GRABBED;
	Frames(1);
	drivers[0].kartState = KS_NORMAL;
	Frames(1);
}

static void TestOptions(void)
{
	char text[32];
	CTR_TEST_SECTION("the options override the room, and joining the group follows them");
	Begin(CTR_DL_OFF, -1);
	CTR_TEST_CHECK(!tagged && !AP_DeathLinkActive(), "a room without DeathLink stays out");
	ArchipelagoDeathLink_RowText(AP_DEATH_ROW_RECEIVE, 0, text, sizeof(text));
	CTR_TEST_CHECK(!strcmp(text, "SEED: OFF"), text);
	s_ap.options.sendLoss = 2;
	Frames(1);
	CTR_TEST_CHECK(tagged, "a send row alone joins, because a sender also receives");
	ArchipelagoDeathLink_RowText(AP_DEATH_ROW_RECEIVE, 0, text, sizeof(text));
	CTR_TEST_CHECK(!strcmp(text, "MASK RESET"), text);
	s_ap.options.deathLink = 1;
	Frames(1);
	CTR_TEST_CHECK(!tagged, "OFF wins over the send rows");
	Begin(CTR_DL_RACE_LOSS, -1);
	ArchipelagoDeathLink_RowText(AP_DEATH_ROW_LOSS, 0, text, sizeof(text));
	CTR_TEST_CHECK(!strcmp(text, "SEED: ON"), text);
	ArchipelagoDeathLink_RowText(AP_DEATH_ROW_HIT, 2, text, sizeof(text));
	CTR_TEST_CHECK(!strcmp(text, "ON"), text);
}

static void TestMaskReset(void)
{
	CTR_TEST_SECTION("a received death resets the kart once and never bounces back");
	Begin(CTR_DL_MASK_RESET, -1);
	Receive("BOB", "BOB fell");
	Frames(1);
	CTR_TEST_CHECK(!AP_DeathLinkForceReset(&drivers[1]), "rivals are left alone");
	CTR_TEST_CHECK(AP_DeathLinkForceReset(&drivers[0]) && !AP_DeathLinkForceReset(&drivers[0]), "one death, one reset");
	CTR_TEST_CHECK(Line(1) && !strcmp(Line(1)->text, "DEATHLINK: BOB") && !strcmp(Line(0)->text, "FELL") &&
	               Line(0)->color == AP_ITEM_CLASS_TRAP, "the feed names the player and the cause");
	Fall();
	Fall();
	CTR_TEST_CHECK_EQ(sent, 0, "the forced fall and its echoes are not sent");
	Frames(RECEIVED_WAIT);
	Fall();
	CTR_TEST_CHECK_EQ(sent, 1, "a later fall is");
	Fall();
	CTR_TEST_CHECK_EQ(sent, 1, "but not twice within two seconds");
	Frames(SENT_WAIT);
	connected = false;
	Fall();
	CTR_TEST_CHECK_EQ(sent, 1, "nor while disconnected");
}

static void TestWindow(void)
{
	CTR_TEST_SECTION("a death lands in a live race, waits for a pause and is dropped elsewhere");
	Begin(CTR_DL_MASK_RESET, -1);
	game.gameMode1 |= PAUSE_1;
	Receive("BOB", "BOB fell");
	Frames(100);
	CTR_TEST_CHECK(!AP_DeathLinkForceReset(&drivers[0]), "held while paused");
	game.gameMode1 &= ~PAUSE_1;
	Frames(1);
	CTR_TEST_CHECK(AP_DeathLinkForceReset(&drivers[0]), "and applied afterwards");
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	game.overlayIndex_Threads = 2;
	Receive("ALICE", "ALICE fell");
	Frames(1);
	CTR_TEST_CHECK(Line(0) && !strcmp(Line(1)->text, "DEATHLINK IGNORED") && !strcmp(Line(0)->text, "ALICE: NOT IN A RACE") &&
	               Line(0)->color == HOST_FEED_IGNORED, "a hub drops it and says so");
	StartRace();
	Frames(1);
	CTR_TEST_CHECK(!AP_DeathLinkForceReset(&drivers[0]), "it is not saved for the next race");
}

static void TestHits(void)
{
	CTR_TEST_SECTION("hits: received, landed and dealt by a trap");
	Begin(CTR_DL_WEAPON_HIT, AP_DL_TRIG_HIT);
	Receive("BOB", "BOB fell");
	Frames(1);
	CTR_TEST_CHECK(hits == 1 && sent == 0, "the received spin is not sent back");
	AP_DeathLinkOnHit(&drivers[0], 2, 3);
	CTR_TEST_CHECK_EQ(sent, 0, "and mutes sends for five seconds");
	Frames(RECEIVED_WAIT);
	AP_DeathLinkOnHit(&drivers[1], 2, 3);
	AP_DeathLinkSuppressSelfInflicted(1);
	AP_DeathLinkOnHit(&drivers[0], 3, 0);
	AP_DeathLinkSuppressSelfInflicted(0);
	CTR_TEST_CHECK_EQ(sent, 0, "a rival's hit and a trap's hit are not the player's death");
	AP_DeathLinkOnHit(&drivers[0], 2, 3);
	CTR_TEST_CHECK(sent == 1 && !strcmp(cause, "was hit by a missile"), cause);

	Begin(CTR_DL_WEAPON_HIT, AP_DL_TRIG_HIT);
	ctr_cfg.deathlink_amnesty = 3;
	for (int i = 0; i < 3; ++i) { CTR_TEST_CHECK_EQ(sent, 0, "amnesty counts first"); AP_DeathLinkOnHit(&drivers[0], 1, 0); }
	CTR_TEST_CHECK_EQ(sent, 1, "one death for every three");
}

static void TestRaceLoss(void)
{
	CTR_TEST_SECTION("a received race loss ends the race in last place and pays nothing");
	Begin(CTR_DL_RACE_LOSS, -1);
	Receive("BOB", "BOB lost the race");
	Frames(1);
	CTR_TEST_CHECK(ends == 1 && converted == 1 && forcedAtEnd, "one ending, marked before its results run");
	CTR_TEST_CHECK_EQ(drivers[0].driverRank, 7, "the leader drops to last");
	unsigned seen = 0;
	for (int i = 0; i < 8; ++i)
	{
		CTR_TEST_CHECK(game.driversInRaceOrder[i]->driverRank == i && (game.driversInRaceOrder[i]->actionsFlagSet & ACTION_RACE_FINISHED), "everyone has one place and has finished");
		seen |= 1u << game.driversInRaceOrder[i]->driverID;
	}
	CTR_TEST_CHECK_EQ(seen, 0xffu, "nobody is lost in the swap");
	CTR_TEST_CHECK_EQ(sent, 0, "its own result is not sent back");
	rungs = 0;
	HostRungs(1, 1);
	CTR_TEST_CHECK_EQ(rungs, 0, "no podium place is paid");
	HostDeathConnected();
	CTR_TEST_CHECK(AP_RaceAttemptIsForcedLoss(), "a reconnect on the results screen does not lift it");
	StartRace();
	HostRungs(1, 1);
	CTR_TEST_CHECK(!AP_RaceAttemptIsForcedLoss() && rungs == 1, "the next race starts clean");

	Begin(CTR_DL_RACE_LOSS, -1);
	game.gameMode1 |= RELIC_RACE;
	game.numBotsNextGame = 0;
	Receive("BOB", "BOB fell");
	Frames(1);
	CTR_TEST_CHECK(ends == 1 && forcedAtEnd && drivers[0].driverRank == 0, "a Relic Race just ends");
	CTR_TEST_CHECK_EQ(game.newHighScoreIndex, -1, "without a high score");

	Begin(CTR_DL_RACE_LOSS, -1);
	game.driversInRaceOrder[3] = NULL;
	Receive("BOB", "BOB fell");
	Frames(20);
	CTR_TEST_CHECK(!ends && !AP_RaceAttemptIsForcedLoss() && Line(0) && !strcmp(Line(0)->text, "BOB: COULD NOT APPLY"), "an unusable order drops the death");
}

static void TestLargeGridLoss(void)
{
	CTR_TEST_SECTION("a forced loss uses every live racer, including seats above eight");
	for (int racers = RACE_FIELD_CONFIG_DEFAULT_RACERS + 1; racers <= RACE_FIELD_CONFIG_MAX_RACERS; ++racers)
	{
		for (int rank = 0; rank < racers; ++rank)
		{
			Begin(CTR_DL_RACE_LOSS, -1);
			game.numBotsNextGame = racers - 1;
			StartRace();
			// A high driver ID at the front catches validation against the original eight slots.
			game.driversInRaceOrder[0] = &drivers[rank];
			game.driversInRaceOrder[rank] = &drivers[0];
			drivers[rank].driverRank = 0;
			drivers[0].driverRank = rank;
			Receive("BOB", "BOB fell");
			Frames(1);
			CTR_TEST_CHECK(ends == 1 && converted == 1 && forcedAtEnd, "the race ends once with a forced result");
			CTR_TEST_CHECK_EQ(drivers[0].driverRank, racers - 1, "the local player takes the last live seat");
			CTR_TEST_CHECK_EQ(sdata->numPlayersFinishedRace, racers, "all live karts have finished");
			CTR_TEST_CHECK_EQ(sent, 0, "a received death is never echoed");
			rungs = 0;
			HostRungs(racers, 1);
			CTR_TEST_CHECK_EQ(rungs, 0, "a forced last place never pays Finish");
			for (int i = 0; i < racers; ++i)
			{
				const struct Driver *driver = game.driversInRaceOrder[i];
				CTR_TEST_CHECK(driver && driver->driverRank == i && (driver->actionsFlagSet & ACTION_RACE_FINISHED),
				               "every rank has a distinct finished driver");
			}
		}
	}

	Begin(CTR_DL_RACE_LOSS, -1);
	game.numBotsNextGame = RACE_FIELD_CONFIG_MAX_RACERS - 1;
	StartRace();
	game.driversInRaceOrder[RACE_FIELD_CONFIG_MAX_RACERS - 1] = &drivers[1];
	Receive("BOB", "BOB fell");
	Frames(20);
	CTR_TEST_CHECK(!ends && !AP_RaceAttemptIsForcedLoss(), "a duplicate at the end of the field defers without a partial finish");
}

static void Lose(void)
{
	drivers[0].driverRank = 2;
	AP_DeathLinkOnRaceEnd(&game, &drivers[0]);
	Frames(SENT_WAIT + 1);
}

static void TestStakes(void)
{
	CTR_TEST_SECTION("a lost race is only sent while its win is open and in logic");
	Begin(CTR_DL_RACE_LOSS, -1);
	Lose();
	CTR_TEST_CHECK(sent == 1 && !strcmp(cause, "lost the race"), "a room without logic data sends every loss");

	ctr_win_logic.state = AP_WL_VALID;
	ctr_win_logic.check_count = 1;
	Begin(CTR_DL_RACE_LOSS, -1);
	ctr_win_logic.checks[0].code = WIN;
	collected = true;
	StartRace();
	collected = false;
	Lose();
	CTR_TEST_CHECK_EQ(sent, 0, "won before the start: exempt, whatever changes during the race");
	collected = true;
	StartRace();
	AP_DeathLinkOnPauseLeave(1);
	CTR_TEST_CHECK_EQ(sent, 0, "leaving it is free too");

	Begin(CTR_DL_RACE_LOSS, -1);
	pad.trophy_location = WIN + 1;
	StartRace();
	Lose();
	CTR_TEST_CHECK_EQ(sent, 0, "a race without a win check is exempt");
	memset(&ctr_win_logic, 0, sizeof(ctr_win_logic));

	Begin(CTR_DL_RACE_LOSS, -1);
	AP_DeathLinkOnPauseLeave(0);
	CTR_TEST_CHECK(sent == 1 && !strcmp(cause, "restarted the race"), cause);
	Frames(SENT_WAIT + 1);
	game.gameMode1 |= END_OF_RACE;
	AP_DeathLinkOnPauseLeave(1);
	CTR_TEST_CHECK_EQ(sent, 1, "leaving the results screen is not a loss");
	StartRace();
	game.gameMode1 |= ADVENTURE_CUP;
	Lose();
	CTR_TEST_CHECK_EQ(sent, 1, "nor is one cup race");
	AP_DeathLinkOnCupLost();
	CTR_TEST_CHECK(sent == 2 && !strcmp(cause, "lost the gem cup"), cause);
}

static void StartCupRace(int leg)
{
	StartRace();
	game.gameMode1 |= ADVENTURE_CUP;
	s_ap.cup.armed = s_ap.cup.started = 1;
	s_ap.cup.route = (ap_xroute){.attempt = 1, .kind = AP_XROUTE_CUP_LEG, .physical = TRACK, .leg = leg, .host_level = TRACK, .garage = -1};
	rungs = 0;
	memset(&cupResult, 0, sizeof(cupResult));
}

static void TestCupLoss(void)
{
	CTR_TEST_SECTION("a received race loss costs one cup race, not the cup, and is never sent back");
	Begin(CTR_DL_RACE_LOSS, -1);
	StartCupRace(1);
	Receive("BOB", "BOB lost the race");
	Frames(1);
	const int rank = drivers[0].driverRank;
	CTR_TEST_CHECK(ends == 1 && forcedAtEnd && rank == 7, "the cup race ends in last place");
	ArchipelagoSession_CupResult(TRACK, 1, rank, 0, 0);
	CTR_TEST_CHECK(cupResult.calls == 1 && cupResult.rank == 7 && cupResult.forced && !rungs, "it counts as a forced last place and pays no finish");
	// The AI drives the kart on, and can complete the lap count behind the results.
	ArchipelagoSession_CupResult(TRACK, 1, rank, 0, 1);
	CTR_TEST_CHECK(cupResult.rank == 7 && !rungs, "nor does a line crossed after it");

	StartCupRace(2);
	CTR_TEST_CHECK(!AP_RaceAttemptIsForcedLoss(), "the next cup race starts clean");
	ArchipelagoSession_CupResult(TRACK, 2, 7, 0, 1);
	CTR_TEST_CHECK(!cupResult.forced && rungs == 1, "and an ordinary last place pays its finish");

	StartCupRace(3);
	Receive("BOB", "BOB lost the race");
	Frames(1);
	ArchipelagoSession_CupResult(TRACK, 3, 7, 1, 0);
	CTR_TEST_CHECK(cupResult.leader && cupResult.forced, "points still win the cup after a forced last race");
	Frames(RECEIVED_WAIT + 1);
	AP_DeathLinkOnCupLost();
	CTR_TEST_CHECK_EQ(sent, 0, "a cup lost with the forced race is not sent, however long the standings stay open");

	StartCupRace(3);
	ArchipelagoSession_CupResult(TRACK, 3, 7, 1, 0);
	CTR_TEST_CHECK(!cupResult.leader, "a race left unfinished in any other way does not win the cup");
	AP_DeathLinkOnCupLost();
	CTR_TEST_CHECK(sent == 1 && !strcmp(cause, "lost the gem cup"), "the next cup lost in the ordinary way is sent");
}

static void TestWins(void)
{
	long set[AP_WS_WINSET_MAX];
	CTR_TEST_SECTION("the checks that count as the race's win");
	Begin(CTR_DL_RACE_LOSS, -1);
	pad = (ctr_content_pad){.occupied = 1, .trophy_location = 11, .ctr_location = 12, .sweep_location = 13, .relic_locations = {21, 22, 23}};
	CTR_TEST_CHECK(StakesWins(set) == 1 && set[0] == 11, "Trophy Race");
	s_ap.attempt.mode = AP_CONTENT_MODE_CTR;
	CTR_TEST_CHECK(StakesWins(set) >= 1 && set[0] == 12, "CTR Challenge");
	s_ap.attempt.mode = AP_CONTENT_MODE_RELIC;
	CTR_TEST_CHECK(StakesWins(set) == 3 && set[0] == 21 && set[2] == 23, "all three relics");
	s_ap.attempt.kind = AP_XROUTE_ARENA;
	s_ap.attempt.mode = -1;
	CTR_TEST_CHECK(StakesWins(set) == 1 && set[0] == 11, "Crystal Challenge");
	s_ap.attempt.kind = AP_XROUTE_BOSS;
	s_ap.attempt.route_code = 99;
	CTR_TEST_CHECK(StakesWins(set) == 1 && set[0] == 99, "boss");
	s_ap.cup.armed = 1;
	s_ap.cup.route = (ap_xroute){.attempt = 1, .physical = TRACK, .garage = -1};
	CTR_TEST_CHECK(StakesWins(set) == 2 && set[1] == 13, "cup win and sweep");
}

int main(void)
{
	TestOptions();
	TestMaskReset();
	TestWindow();
	TestHits();
	TestRaceLoss();
	TestLargeGridLoss();
	TestStakes();
	TestCupLoss();
	TestWins();
	return CtrTest_Summary();
}
