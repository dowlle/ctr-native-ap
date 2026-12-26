// Included by ArchipelagoSession.c. Connects the native time crate rules to this
// session; LOAD_NumberedCrates.c supplies the models.
#include <ap_relic_host.h>
#include <chaos/chaos.h>

bool ArchipelagoSession_NumbersCrates(void)
{
	return ArchipelagoSession_Challenge() == AP_CHALLENGE_RELIC && (ctr_cfg.relic_boxes.mode || ctr_cfg.relic_boxes.levels);
}

const AP_RelicRaceContext *AP_RelicHostRace(const struct GameTracker *g)
{
	static AP_RelicRaceContext race;
	if (ArchipelagoSession_Challenge() != AP_CHALLENGE_RELIC || s_ap.attempt.host_level != g->levelID ||
	    !ap_xroute_is_live(&s_ap.session, &s_ap.attempt)) { return NULL; }
	race = (AP_RelicRaceContext){.trackID = s_ap.attempt.track_id, .seedEpoch = s_ap.attempt.plan_epoch,
	                             .pad = ap_content_plan_pad(s_ap.attempt.physical), .laps = s_ap.attempt.laps,
	                             .racer = GAME_CHARACTER_IDS[0]};
	for (int tier = 0; tier < 3; ++tier) { race.targets[tier] = ArchipelagoSession_RelicTarget(g->levelID, tier); }
	// A report has no field for Chaos or for another number of slide
	// turbos, and none for Blue Fire from super pads alone.
	const int slides = ArchipelagoKart_SlideTurbo(0), boost = ArchipelagoKart_Boost(0);
	if (s_ap.invalidRelicLayout || Chaos_IsRunning(g) || (boost > 0 && slides >= 0 && slides != AP_KART_RETAIL_SLIDES) ||
	    ArchipelagoKart_ReportTier(boost) != (boost < AP_CAP_BOOST_BLUEFIRE ? boost : AP_CAP_BOOST_BLUEFIRE)) { race.pad = NULL; }
	return &race;
}

// Called on every start and restart, once the level's own crates stand.
void ArchipelagoSession_RelicCrates(void)
{
	if (ArchipelagoSession_Challenge() != AP_CHALLENGE_RELIC) { return; }
	const bool prepared = AP_RelicRuntimePrepare();
	if (prepared) { AP_RelicRuntimeStart(GAME_TRACKER); }
	s_ap.invalidRelicLayout = !prepared || ArchipelagoSession_FillFailed() || AP_RelicRuntimeFailed() || s_ap.attempt.host_level != GAME_TRACKER->levelID ||
	    (ArchipelagoSession_NumbersCrates() && !AP_RelicRuntimeActive());
	if (s_ap.invalidRelicLayout) { HostChallengeRefused("AP TIME CRATES UNAVAILABLE", AP_XROUTE_E_ARG); }
}

bool ArchipelagoSession_FreezeLabel(const struct GameTracker *game, const struct Driver *driver, char *text, int size)
{
	return ArchipelagoSession_Challenge() == AP_CHALLENGE_RELIC && (game->gameMode1 & RELIC_RACE) && driver &&
	       !(driver->actionsFlagSet & ACTION_RACE_FINISHED) && AP_RelicFreezeLabel(text, size, game->frozenTimeRemaining);
}

static void HostCrateReceive(long long item)
{
	enum { PROGRESSIVE_TIME_CRATES = AP_ITEM_BASE + 216 };
	ctr_relic_config *cfg = &ctr_cfg.relic_boxes;
	if (item == PROGRESSIVE_TIME_CRATES && cfg->received < cfg->levels) { cfg->received++; }
}
