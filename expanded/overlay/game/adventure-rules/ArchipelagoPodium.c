// Included by ArchipelagoSession.c. Checks a race pays while it runs: one lap,
// ten Wumpa Fruit and the podium. Podium checks: the live position held for a
// moment, the finishing place, and rungs owed for a win from another session.
#include <ap_held_race_rearm.h>

// Native AP's AP_HELD_DEBOUNCE_MS. An overtake that lasts a frame or two is no hold.
#define AP_HOST_HELD_MS 500

static void HostRungs(int place, int finished)
{
	// A place forced by a received death is no finish.
	if (AP_RaceAttemptIsForcedLoss()) { return; }
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	ap_xroute_award award;
	if (ap_xroute_rungs(&s_ap.session, &s_io, route, place, finished, &award) == AP_XROUTE_OK) { HostSend(&award); }
}

static void HostTrackCheck(const struct Driver *driver, int check)
{
	const struct GameTracker *g = GAME_TRACKER;
	if (!s_ap.attached || !g || !driver || driver != g->drivers[0] || (driver->actionsFlagSet & ACTION_BOT) ||
	    g->numPlyrCurrGame != 1 || g->boolDemoMode || !APWeapons_LiveRoute(g)) { return; }
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	ap_xroute_award award;
	if (ap_xroute_track_check(&s_ap.session, &s_io, route, check, &award) == AP_XROUTE_OK) { HostSend(&award); }
}

void ArchipelagoSession_LapCompleted(const struct Driver *driver)
{
	if (driver && driver->lapIndex >= 1) { HostTrackCheck(driver, AP_XROUTE_CHECK_LAP); }
}

void ArchipelagoSession_TenWumpa(const struct Driver *driver)
{
	HostTrackCheck(driver, AP_XROUTE_CHECK_WUMPA);
}

// A lost Trophy Race keeps its route, so a retry can still win it.
void ArchipelagoSession_TrophyLost(int level, int rank)
{
	const ap_xroute *route = &s_ap.attempt;
	if (s_ap.attached && !s_ap.cup.armed && route->attempt && route->kind == AP_XROUTE_STANDALONE &&
	    route->mode == AP_CONTENT_MODE_TROPHY && route->host_level == level && rank > 0) { HostRungs(rank + 1, 1); }
}

static void HostPodiumFrame(bool baseline)
{
	const struct GameTracker *g = GAME_TRACKER;
	// A Collect or an earlier session can check a win without its rungs.
	const int checked = ap_net_checked_count();
	if (baseline || checked != s_ap.held.checked)
	{
		s_ap.held.checked = checked;
		for (int pad = 0; pad <= 110; ++pad)
		{
			ap_xroute_award award;
			if (ap_xroute_won_rungs(&s_io, pad, &award) == AP_XROUTE_OK) { HostSend(&award); }
		}
	}
	if (!g) { return; }
	const int onTrack = LOAD_IsOpen_RacingOrBattle();
	if (AP_HeldRaceRearmStep(onTrack, sdata->Loading.stage == LOAD_IDLE, (g->gameMode1 & END_OF_RACE) != 0,
	                         g->trafficLightsTimer, &s_ap.held.countdown))
	{
		s_ap.held.best = 99;
		s_ap.held.place = -1;
	}
	const struct Driver *driver = g->drivers[0];
	if (!s_ap.held.countdown || g->trafficLightsTimer >= 1 || !driver || driver->driverRank < 0 ||
	    (g->gameMode1 & (START_OF_RACE | PAUSE_ALL)) || !APWeapons_LiveRoute(g))
	{
		s_ap.held.place = -1;
		return;
	}
	const int place = driver->driverRank + 1;
	if (place != s_ap.held.place)
	{
		s_ap.held.place = place;
		s_ap.held.ms = 0;
		return;
	}
	s_ap.held.ms += g->elapsedTimeMS > 0 ? g->elapsedTimeMS : 32;
	if (s_ap.held.ms >= AP_HOST_HELD_MS && place < s_ap.held.best)
	{
		s_ap.held.best = place;
		HostRungs(place, 0);
	}
}
