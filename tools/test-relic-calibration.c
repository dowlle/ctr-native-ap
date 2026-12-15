// cc -std=gnu99 -Wall -Wextra tools/test-relic-calibration.c -o /tmp/relic-test
// Run from an empty scratch directory so no player report is ever used.
#include <assert.h>
#include <unistd.h>
#include "../ap/ap_content_modes.h"
#include "../ap/ap_relic_config.h"
enum { LOAD_IDLE, ACTION_BOT = 1, ADVENTURE_MODE = 2, RELIC_RACE = 4,
       END_OF_RACE = 8, PAUSE_ALL = 16, DEBUG_MENU = 32 };
typedef unsigned u32;
struct Driver { int actionsFlagSet, timeElapsedInRace, numTimeCrates; } driver;
struct GameTracker {
    int gameMode1, levelID, elapsedTimeMS, timeCratesInLEV, frozenTimeRemaining;
    int trafficLightsTimer, timer, elapsedEventTime;
    struct Driver *drivers[1];
} game;
struct { struct GameTracker *gGT; struct { int stage; } Loading; } state, *sdata = &state;
struct { int characterIDs[1]; } data;
struct CustomTrackRaceContext { int mode, laps; } race = {2,3};
static ctr_content_pad pad;
static ctr_content_package pkg;
static ctr_relic_config apRelicSettings;
static struct {
    int rank, last, count;
    struct { struct { int value; } cycle; int quarter; } boxes[2];
} apRelicRun;
static int boost = 1, warnings;
#define CustomTrack_StandaloneContext(id) (&race)
#define AP_StandaloneRoutePad(ctx) (&pad)
#define AP_StandaloneRelicTarget(i) (57600 - 14400 * (i))
#define AP_TrackFillFailed(g) 0
#define AP_TrackFillRaceActive(g) 0
#define AP_RelicRuntimeFailed() 0
#define AP_RelicRuntimeActive() 1
#define AP_CapabilityAppliedStatRankFor(i) ((i)-1)
#define AP_CapabilityAppliedBoostTier() boost
#define AP_TrapWeakenedActive(d) 0
#define AP_LogLine(msg) (++warnings)
#define ctr_cfg_active() 1
#define OtherFX_Play_LowLevel(x,y,z) ((void)0)
const ctr_content_package *ap_content_plan_package(int index) { (void)index; return &pkg; }
#include "../ap/ap_relic_calibration.h"
#define CTR_AP_RELIC_CALIBRATION
#include "../game/MAIN/MainFrame_RaceClock.h"
int main(void)
{
    char dir[] = "relic-test-XXXXXX";
    assert(mkdtemp(dir) && !chdir(dir));
    sdata->gGT = &game;
    game.drivers[0] = &driver;
    game.elapsedTimeMS = 32;
    game.timeCratesInLEV = 2;
    game.gameMode1 = RELIC_RACE;
    MainFrame_AdvanceRaceClock(&game);
    assert(!apCalibration.active);
    game.gameMode1 |= ADVENTURE_MODE;
    game.trafficLightsTimer = 1;
    MainFrame_AdvanceRaceClock(&game);
    assert(!apCalibration.active);
    game.trafficLightsTimer = 0;
    apRelicSettings.seed = 123456789;
    apRelicSettings.mode = CTR_RELIC_CYCLING;
    pad.retail_id = -1;
    pkg.has_relic_files = 1;
    memset(pkg.relic_lev_sha256, 'a', 64);
    char invalid[65] = {0};
    AP_CalibrationHash(invalid, "DO_NOT_SHARE");
    assert(!invalid[0]);
    memset(pkg.relic_vrm_sha256, 'b', 64);
    strcpy(pkg.author, "DO_NOT_SHARE");
    MainFrame_AdvanceRaceClock(&game);
    AP_CalibrationHit(1);
    game.frozenTimeRemaining = 960;
    boost = 2;
    for (int i=0; i<30; ++i) MainFrame_AdvanceRaceClock(&game);
    AP_CalibrationHit(-2);
    driver.numTimeCrates = 2;
    driver.timeElapsedInRace = game.elapsedEventTime + 1920;
    assert(apCalibration.ticks == 992 && apCalibration.frozen == 960 && apCalibration.changed);
    AP_CalibrationEnd(1, 0);
    AP_CalibrationEnd(1, 0);
    AP_CalibrationEnd(0, 0);
    pad.retail_id = 3;
    driver.numTimeCrates = 0;
    driver.timeElapsedInRace = 59000;
    MainFrame_AdvanceRaceClock(&game);
    AP_CalibrationEnd(1, 59000);
    AP_CalibrationEnd(0, 0);
    MainFrame_AdvanceRaceClock(&game);
    AP_CalibrationRestart();
    MainFrame_AdvanceRaceClock(&game);
    AP_CalibrationRestore();
    MainFrame_AdvanceRaceClock(&game);
    assert(!apCalibration.active);
    AP_CalibrationEnd(0, 0);
    assert(!warnings);
    FILE *f = fopen("relic-calibration-v1.jsonl", "rb");
    char line[8192];
    int count = 0;
    assert(f);
    while (fgets(line, sizeof line, f)) {
        assert(!strstr(line,"DO_NOT_SHARE") && !strstr(line,"123456789"));
        fputs(line, stdout);
        if (count == 2) assert(strstr(line, "\"restart\""));
        if (count == 3) assert(strstr(line, "\"interrupted\""));
        ++count;
    }
    assert(count == 4 && !fclose(f));
    assert(!unlink("relic-calibration-v1.jsonl"));
    // At level 3 a penalty becomes neutral. The second pickup freezes
    // through the finish at ranks 1..5 and expires at rank 0.
    apRelicSettings.levels = 5;
    apRelicRun.rank = 3;
    apRelicRun.count = 2;
    apRelicRun.boxes[0].cycle.value = -1;
    apRelicRun.boxes[1].cycle.value = 1;
    game.elapsedEventTime = game.frozenTimeRemaining = 0;
    MainFrame_AdvanceRaceClock(&game);
    AP_CalibrationHit(0);
    apRelicRun.last = 1;
    AP_CalibrationHit(2);
    game.frozenTimeRemaining = 1920;
    for (int i=0; i<31; ++i) MainFrame_AdvanceRaceClock(&game);
    driver.numTimeCrates = 2;
    driver.timeElapsedInRace = game.elapsedEventTime;
    assert(apCalibration.simulated[0] == 1024);
    for (int k=1; k<=5; ++k) assert(apCalibration.simulated[k] == game.elapsedEventTime);
    AP_CalibrationEnd(1, game.elapsedEventTime);
    f = fopen("relic-calibration-v2.jsonl", "rb");
    assert(f && fgets(line, sizeof line, f) && strstr(line, "\"schema\":2"));
    fputs(line, stdout);
    assert(!fclose(f) && !unlink("relic-calibration-v2.jsonl"));
    apRelicSettings.levels = 0;
    assert(!setenv("CTR_DISABLE_RELIC_REPORT","1",1));
    MainFrame_AdvanceRaceClock(&game);
    assert(!apCalibration.active);
    AP_CalibrationEnd(0, 0);
    assert(!unsetenv("CTR_DISABLE_RELIC_REPORT"));
    assert(!symlink("/dev/full", "relic-calibration-v1.jsonl"));
    MainFrame_AdvanceRaceClock(&game);
    AP_CalibrationEnd(1, 59000);
    assert(warnings == 1 && !apCalibration.active);
    assert(!unlink("relic-calibration-v1.jsonl") && !chdir("..") && !rmdir(dir));
    return 0;
}
