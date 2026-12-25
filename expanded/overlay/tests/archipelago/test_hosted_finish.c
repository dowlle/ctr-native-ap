// When a hosted Trophy Race reports its win. Runs the real finish line, early
// ending and end-of-race code; the pad host and everything around are doubles.
#include <shared/ctr_test.h>
#include <common.h>
#include <string.h>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;

#include "finish_fixture.c"

static bool hosted;
static int reports;
static int reportedLevel;
static int localResults;
static int bossReports;
static int reportedBoss;

bool AdventureSession_HasPadHost(void) { return hosted; }
bool AdventureSession_HostedTrophyWin(int level)
{
	reports++;
	reportedLevel = level;
	return hosted;
}
bool AdventureSession_HostedBossWin(int bossID, int level)
{
	bossReports++;
	reportedBoss = bossID;
	reportedLevel = level;
	return hosted;
}
void AdventureSession_RecordRace(int level, bool won) { (void)level; (void)won; localResults++; }

static void Reset(bool attach)
{
	hosted = attach;
	reports = 0;
	reportedLevel = -1;
	localResults = 0;
	bossReports = 0;
	reportedBoss = -1;
}

int main(void)
{
	CTR_TEST_SECTION("a win is reported at the finish");
	Reset(true);
	StartRace(0, 1);
	Cross(0);
	CTR_TEST_CHECK_EQ(reports, 0, "the line alone does not report before the race ends");
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(reports, 1, "a first place reports without a results confirmation");
	CTR_TEST_CHECK_EQ(reportedLevel, TIGER_TEMPLE, "the report names the raced level");
	MainGameEnd_Initialize();
	CTR_TEST_CHECK_EQ(reports, 1, "ending the same race again reports nothing more");
	CTR_TEST_CHECK_EQ(localResults, 0, "a hosted race leaves the local loss counter alone");

	CTR_TEST_SECTION("a loss reports nothing and its retry can win");
	Reset(true);
	StartRace(0, 1);
	Cross(RIVAL);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(drivers[0].driverRank, 1, "the player finished second");
	CTR_TEST_CHECK_EQ(reports, 0, "a completed race in second place is no win");
	StartRace(0, 1);
	CTR_TEST_CHECK_EQ(reports, 0, "restarting reports nothing");
	Cross(0);
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(reports, 1, "the won retry reports once");

	CTR_TEST_SECTION("an early ending is no finish");
	// Dropping the lap check from MainGameEnd_ReportHostedWin fails here.
	Reset(true);
	StartRace(0, 1);
	drivers[0].lapIndex = TEST_LAPS - 1;
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK(MainGameEnd_AdventureRaceWon(&game), "a leader keeps first place when the race is cut short");
	CTR_TEST_CHECK_EQ(reports, 0, "a forced end in first place reports nothing");
	StartRace(0, 1);
	Cross(RIVAL);
	drivers[0].driverRank = 1;
	PlayLevel_EndRace(&game, true);
	CTR_TEST_CHECK_EQ(reports, 0, "a race ended because the others arrived reports nothing");

	CTR_TEST_SECTION("other events report nothing");
	const u32 otherModes[] = {ADVENTURE_CUP, RELIC_RACE};
	for (int i = 0; i < (int)len(otherModes); i++)
	{
		Reset(true);
		StartRace(otherModes[i], 1);
		Cross(0);
		PlayLevel_EndRace(&game, false);
		CTR_TEST_CHECK_EQ(reports, 0, "a cup or relic win is no Trophy win");
		CTR_TEST_CHECK_EQ(bossReports, 0, "and no boss win");
	}
	Reset(true);
	StartRace(0, 1);
	game.gameMode2 = TOKEN_RACE;
	Cross(0);
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(reports, 0, "a token race is no Trophy win");

	CTR_TEST_SECTION("a boss race reports its own win");
	Reset(true);
	StartRace(ADVENTURE_BOSS, 1);
	game.bossID = 2;
	Cross(RIVAL);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(bossReports, 0, "second place behind the boss reports nothing");
	StartRace(ADVENTURE_BOSS, 1);
	game.bossID = 2;
	drivers[0].lapIndex = TEST_LAPS - 1;
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(bossReports, 0, "nor does an early ending in front");
	StartRace(ADVENTURE_BOSS, 1);
	game.bossID = 2;
	Cross(0);
	PlayLevel_EndRace(&game, false);
	MainGameEnd_Initialize();
	CTR_TEST_CHECK(bossReports == 1 && reportedBoss == 2 && reportedLevel == TIGER_TEMPLE, "the won retry names its garage and track once");
	CTR_TEST_CHECK(reports == 0 && localResults == 0, "it is no Trophy win and stays out of the local counters");

	CTR_TEST_SECTION("a co-op pair needs two real finishes");
	Reset(true);
	StartRace(0, 2);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(reports, 0, "a partner still driving blocks the report");
	StartRace(0, 2);
	Cross(1);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(reports, 1, "first and second together report once");

	CTR_TEST_SECTION("local play");
	Reset(false);
	StartRace(0, 1);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	CTR_TEST_CHECK_EQ(reports, 0, "without a host nothing is reported");
	CTR_TEST_CHECK_EQ(localResults, 1, "the local result is still recorded once");
	return CtrTest_Summary();
}
