// Included by ArchipelagoSession.c. Resolve against the live attempt on every
// pickup. The rendered instance cannot authorize its own location check.
#include "ArchipelagoBoxes.h"
#include "ArchipelagoHub.h"
#include <ap_box_colour_logic.h>
#include <ap_box_spot_logic.h>
#include <ap_cup_box_policy.h>
#include <ap_spoiler_items_logic.h>
#include <ap_trap_display_logic.h>
#include <ap_wumpa_shop.h>

const char *ArchipelagoSession_RaceNotice(void)
{
	if (!s_ap.attached || APHub_Live()) { return NULL; }
	if (s_ap.serverDown) { return "SOLO SERVER STOPPED  REOPEN SLOT"; }
	if (ArchipelagoSession_Error()) { return "AP OFFLINE  REOPEN SLOT"; }
	return "AP RECONNECTING  AP BOXES INACTIVE";
}

unsigned ArchipelagoSession_BoxAttempt(void)
{
	const struct GameTracker *game = GAME_TRACKER;
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	if (!s_ap.attached || !game || !game->drivers[0] || game->numPlyrCurrGame != 1 ||
	    !(game->gameMode1 & ADVENTURE_MODE) || !AP_WumpaBankRaceMode(game->gameMode1) ||
	    (game->gameMode1 & (ADVENTURE_ARENA | CRYSTAL_CHALLENGE | MAIN_MENU |
	                        GAME_CUTSCENE | END_OF_RACE | LOADING)) ||
	    route->host_level != game->levelID || s_ap.session.leg_taken) { return 0; }
	return route->attempt;
}

static const ctr_content_pad *BoxRoute(bool *ghost)
{
	if (!ArchipelagoSession_BoxAttempt() || !APHub_Live()) { return NULL; }
	const struct GameTracker *game = GAME_TRACKER;
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;

	// Match the hosted challenge's exact flags, laps and live attempt. All
	// three standalone races share the pad's authored spots and checked IDs.
	if (route->kind == AP_XROUTE_STANDALONE && route->mode != AP_CONTENT_MODE_TROPHY)
	{
		if (s_ap.cup.armed || s_ap.challengeFinished || HostChallengeIssue(ArchipelagoSession_Challenge(), false))
		{
			return NULL;
		}
	}
	else if ((game->gameMode1 & RELIC_RACE) || (game->gameMode2 & TOKEN_RACE) ||
	         !ap_xroute_is_live(&s_ap.session, route)) { return NULL; }

	const unsigned mode = game->gameMode1 & (ADVENTURE_CUP | ADVENTURE_BOSS);
	int physical = route->physical;
	int policy = AP_BOX_ROUTE_OWN_PAD;
	switch (route->kind)
	{
	case AP_XROUTE_STANDALONE:
		if (mode) { return NULL; }
		break;
	case AP_XROUTE_CUP_LEG:
	{
		const ctr_content_pad *cup = ap_content_plan_pad(physical);
		if (!HostCupMode(game, route) || !s_ap.cup.armed || !s_ap.cup.started || s_ap.cup.finished ||
		    s_ap.cup.result_taken || s_ap.cup.aborted || s_ap.cup.returning ||
		    !cup || !cup->occupied || !cup->cup || (unsigned)route->leg >= AP_CONTENT_CUP_LEGS ||
		    route->leg != game->cup.trackIndex)
			{ return NULL; }
		physical = cup->legs[route->leg].track_pad;
		policy = AP_BOX_ROUTE_CUP_LEG;
		break;
	}
	case AP_XROUTE_BOSS:
		if (mode != ADVENTURE_BOSS || ap_xroute_boss_id(route) != game->bossID) { return NULL; }
		physical = BoxBossPad(route);
		policy = AP_BOX_ROUTE_BOSS;
		break;
	default: return NULL;
	}

	if (physical < 0) { return NULL; }
	const ctr_content_pad *pad = ap_content_plan_pad(physical);
	if (!pad || !pad->occupied || pad->physical != physical || pad->cup || pad->crystal ||
	    pad->box_count < 1 || pad->box_count > AP_BOX_SPOT_MAX_NUMBER || !BoxSeatsReady(route, pad) ||
	    strcmp(pad->track_id, route->track_id))
		{ return NULL; }

	const bool racer = pad->racer_lock < 0 || HostRacer(pad->racer_lock);
	if (policy == AP_BOX_ROUTE_OWN_PAD &&
	    (!racer || !ap_content_mode_open(pad, route->mode, s_ap.counts, HostChecked))) { return NULL; }
	// A garage or cup grants a visit, not access to a locked individual pad.
	*ghost = !AP_BoxPresentationCollectable(AP_BoxPresentationFor(policy, physical, s_ap.counts[AP_IDX_KEY],
	                                                             ap_content_pad_open(pad, s_ap.counts), racer));
	return pad;
}

int ArchipelagoSession_BoxCount(void)
{
	bool ghost;
	const ctr_content_pad *pad = BoxRoute(&ghost);
	return pad ? pad->box_count : 0;
}

// Use the very same pad as pickups (including the current cup leg). Box
// checks persist across retries, but a letter must be driven through again.
const char *ArchipelagoSession_PauseProgress(char *line, int capacity)
{
	if (!s_ap.attached) { return NULL; }
	const char *notice = ArchipelagoSession_RaceNotice();
	if (notice)
	{
		snprintf(line, capacity, "%s", notice);
		return "ARCHIPELAGO";
	}
	if (!ArchipelagoSession_BoxAttempt()) { return NULL; }
	bool ghost;
	const ctr_content_pad *pad = BoxRoute(&ghost);
	char boxes[40] = "";
	if (pad)
	{
		int done = 0;
		for (int i = 0; i < pad->box_count; ++i) { done += !!HostChecked(pad->box_locations[i]); }
		snprintf(boxes, sizeof(boxes), "AP BOXES %d/%d%s", done, pad->box_count, ghost ? " LOCKED" : "");
	}
	if (!s_ap.cup.armed && ArchipelagoSession_Challenge() == AP_CHALLENGE_CTR &&
	    !HostChallengeIssue(AP_CHALLENGE_CTR, false))
	{
		pad = ap_content_plan_pad(s_ap.attempt.physical);
		if (!pad) { return NULL; }
		const char *state[3];
		for (int i = 0; i < 3; ++i)
		{
			state[i] = (s_ap.letters & (1u << i)) ? "GOT" : HostLetterAvailable(pad, i) ? "READY" :
			           pad->letter_locations[i] <= 0 && ap_content_plan_checks()->lettersanity == 2 ? "-" : "NEED ITEM";
		}
		snprintf(line, capacity, "%s%s%c %s   %c %s   %c %s", boxes, boxes[0] ? "   " : "",
		         ap_content_letter_glyph(pad, 0), state[0], ap_content_letter_glyph(pad, 1), state[1], ap_content_letter_glyph(pad, 2), state[2]);
	}
	else
	{
		// A Relic Race has its three times to show, also without boxes.
		if (!pad && ArchipelagoSession_Challenge() == AP_CHALLENGE_RELIC) { pad = ap_content_plan_pad(s_ap.attempt.physical); }
		if (!pad) { return NULL; }
		snprintf(line, capacity, "%s", boxes);
	}
	if (HostHiddenNode(pad->physical)) { return "CURRENT TRACK"; }
	return pad->room_title[0] ? pad->room_title : pad->display_name;
}

static bool BoxColorsUnlocked(void)
{
	const ctr_content_reveal *reveal = ap_content_plan_reveal();
	const bool waits = reveal->present ? reveal->boxes == AP_REVEAL_AFTER_UNLOCK : ctr_cfg.spoiler_items;
	return AP_Spoiler_BoxColoursUnlocked(waits, s_ap.boxColors);
}

bool ArchipelagoSession_Box(int index, struct APBoxSpot *spot)
{
	bool ghost;
	const ctr_content_pad *pad = BoxRoute(&ghost);
	if (!spot || !pad || index < 0 || index >= pad->box_count) { return false; }
	const int64_t code = pad->box_locations[index];
	if (code <= 0 || !ap_net_location_exists(code) || HostChecked(code)) { return false; }

	int color = AP_BOX_COLOUR_PINK;
	if (!ghost && !s_ap.options.plainBoxes && ctr_cfg.color_boxes_by_item && BoxColorsUnlocked())
	{
		unsigned flags = 0;
		const int known = ap_net_scout_known(code, NULL, NULL, &flags);
		flags = AP_TrapDisplayFlags(ctr_cfg.trap_display, ctr_cfg.trap_display_salt, code, flags);
		color = AP_BoxColour_Pick(1, known, flags);
	}
	*spot = (struct APBoxSpot){
		.code = code, .number = pad->box_spots ? pad->box_number[index] : index + 1,
		.color = color, .ghost = ghost,
	};
	BoxPlace(pad, index, spot);
	return true;
}

bool ArchipelagoSession_BreakBox(int index, long long code)
{
	struct APBoxSpot spot;
	if (!ArchipelagoSession_Box(index, &spot) || spot.ghost || spot.code != code) { return false; }
	const struct GameTracker *game = GAME_TRACKER;
	if (sdata->Loading.stage != LOAD_IDLE || (game->gameMode1 & (PAUSE_ALL | START_OF_RACE)) ||
	    game->trafficLightsTimer > 0 || (game->drivers[0]->actionsFlagSet & (ACTION_RACE_FINISHED | ACTION_BOT)))
		{ return false; }
	// The hosted journal marks sent checks immediately and replays unconfirmed
	// ones on reconnect. A failed or suppressed send leaves the box standing.
	HostSentAdd(spot.code);
	HostPickup(spot.code);
	return HostChecked(spot.code);
}
