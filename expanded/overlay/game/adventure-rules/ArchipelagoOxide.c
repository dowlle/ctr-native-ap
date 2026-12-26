// Part of ArchipelagoSession.c. N. Oxide's two races and the room goal they can finish.
#include <ap_oxide_encounter.h>
#include <ap_relic_goal.h>

static bool HostGoalMet(void)
{
	// Released locations do not count as personal wins.
	const unsigned won = ap_net_boss_won_bits();
	const bool first = s_ap.oxide.first || (won & AP_BOSS_WON_OXIDE_FIRST);
	const bool final = s_ap.oxide.final || ap_net_final_won();
	return !ctr_cfg.schema_newer && (ctr_cfg.goal_bosses <= 0 || ap_net_boss_won_known()) &&
	       AP_ComposedGoalMet(ctr_cfg.goal_oxide, first, final, ctr_cfg.goal_bosses, AP_BossWonCount(won), 0, 0) &&
	       ap_content_plan_goal(&s_ap.counts[AP_IDX_GEM_RED]) &&
	       AP_WumpaGoalMet(ctr_wumpa_shop.goal, ap_net_wumpa_lifetime());
}

static void HostGoal(void)
{
	// A reconnect may restore completion or need to resend a lost StatusUpdate.
	// Only a transition from a synced, incomplete room earns new credits.
	const int status = ap_net_slot_goal();
	if (status == 1) { s_ap.goalSent = true; }
	if (!s_ap.goalSent)
	{
		if (status < 0 || !s_ap.feedLive || !ap_net_boss_won_known() ||
		    (ctr_wumpa_shop.goal && !ap_net_wumpa_ready())) { return; }
		if (!HostGoalMet())
		{
			s_ap.goalArmed = true;
			s_ap.goalGemsReady = ap_content_plan_goal(&s_ap.counts[AP_IDX_GEM_RED]);
			return;
		}
		if (ap_net_checks_in_flight()) { return; }
		ap_net_send_goal();
		s_ap.goalSent = true;
		// A server release or collect can supply the last gems without a play.
		// A later personal boss win or Wumpa deposit still earns its ending.
		s_ap.creditsPending = s_ap.goalArmed && (s_ap.goalGemsReady || !ap_net_goal_cleanup()) &&
		    (ctr_cfg.goal_oxide == AP_OXIDE_GOAL_OPTIONAL || ctr_cfg.goal_oxide == AP_OXIDE_GOAL_DISABLED);
	}
	if (s_ap.creditsPending && !APHub_Pending() && APHub_Idle() && GAME_TRACKER->podiumRewardID == NOFUNC)
	{
		s_ap.creditsPending = false;
		MainRaceTrack_RequestLoad(CREDITS_CRASH);
	}
}

static void HostOxideWon(const ap_xroute_award *award)
{
	if (!award->oxide_first && !award->oxide_final) { return; }
	const bool newFirst = award->oxide_first && !(ap_net_boss_won_bits() & AP_BOSS_WON_OXIDE_FIRST) && !s_ap.oxide.first;
	const bool newFinal = award->oxide_final && !ap_net_final_won() && !s_ap.oxide.final;
	s_ap.oxide.first |= award->oxide_first > 0;
	s_ap.oxide.final |= award->oxide_final > 0;
	if (award->oxide_first) { ap_net_boss_won_record(AP_BOSS_WON_OXIDE_FIRST); }
	if (award->oxide_final) { ap_net_record_final_win(); }
	// His ending belongs to the win that completes the room, never to a rematch.
	const bool finishingRace = (ctr_cfg.goal_oxide == AP_OXIDE_GOAL_ANY && newFirst) ||
	                           (ctr_cfg.goal_oxide == AP_OXIDE_GOAL_FINAL && newFinal);
	s_ap.oxide.ending = finishingRace && !s_ap.goalSent && ap_net_slot_goal() == 0 && HostGoalMet();
}

int ArchipelagoSession_TakeOxideEnding(void)
{
	const bool ending = s_ap.oxide.ending;
	s_ap.oxide.ending = false;
	return ending;
}

// Whether the surprise finalists may be named: once they stood on the starting grid.
static bool HostFinalSeen(void)
{
	return ap_net_boss_won_known() && (ap_net_boss_won_bits() & AP_BOSS_WON_FINAL_SEEN);
}

static void HostFinalShown(void)
{
	const ctr_content_final *final = &ap_content_plan_bosses()->final;
	bool hidden = false;
	// The room stores one reveal bit for all surprise seats.
	for (int i = 0; i < final->rival_count; ++i)
	{
		if (!final->hidden[i]) { continue; }
		if (i >= GAME_TRACKER->numBotsNextGame) { return; }
		hidden = true;
	}
	if (hidden && !HostFinalSeen()) { ap_net_boss_won_record(AP_BOSS_WON_FINAL_SEEN); }
}

// The final's field and format. False for the plain race against the garage's racer.
static bool HostFinalLine(char *line, size_t size)
{
	const ctr_content_bosses *b = ap_content_plan_bosses();
	const ctr_content_final *final = &b->final;
	const char *format = final->leg_count > 1 ? ", TWO RACES" : "";
	if (final->rival_count < 1) { return false; }
	if (!b->final_record)
	{
		if (final->rival_count < 2) { return false; }
		snprintf(line, size, "FINAL CHALLENGE: %d RIVALS", final->rival_count);
		return true;
	}
	int used = snprintf(line, size, "FINAL CHALLENGE: "), hidden = 0;
	const char *next = "";
	for (int i = 0; i < final->rival_count && used < (int)size; ++i)
	{
		const char *name = ArchipelagoKart_RacerName(final->rivals[i]);
		if (final->hidden[i] && !HostFinalSeen()) { hidden++; continue; }
		used += snprintf(line + used, size - used, "%s%s", next, name ? name : "RIVAL");
		next = ", ";
	}
	if (hidden && used < (int)size) { used += snprintf(line + used, size - used, "%s%d SURPRISE%s", *next ? " + " : "", hidden, hidden > 1 ? "S" : ""); }
	if (used < (int)size) { snprintf(line + used, size - used, "%s", format); }
	return true;
}

// The door's title when a surprise finalist leads the final, else NULL.
static const char *HostFinalTitle(void)
{
	static char title[96];
	if (!s_ap.ready || !ap_content_plan_active() || !AdventureSession_FinaleOffered()) { return NULL; }
	const ctr_content_final *final = &ap_content_plan_bosses()->final;
	if (final->rival_count < 1 || !final->hidden[0]) { return NULL; }
	const char *name = HostFinalSeen() ? ArchipelagoKart_RacerName(final->rivals[0]) : NULL;
	if (!name) { return "Final Challenge"; }
	snprintf(title, sizeof(title), "%s's Final Challenge", name);
	return title;
}

const char *ArchipelagoSession_FinalTitle(const char *title)
{
	static char line[128];
	if (!s_ap.attached || s_ap.attempt.kind != AP_XROUTE_BOSS || s_ap.attempt.route_code != AP_BOSS_VENUE_LOCATION_BASE + 5) { return title; }
	const char *own = HostFinalTitle();
	if (own) { title = own; }
	if (s_ap.attempt.leg < 0) { return title; }
	snprintf(line, sizeof(line), "%s %d/%d", title, s_ap.attempt.leg + 1, ap_content_plan_bosses()->final.leg_count);
	return line;
}

// Received relic items only. Perfect checks do not advance this gate.
static int HostRelicProgress(const char **name)
{
	const ctr_content_bosses *b = ap_content_plan_bosses();
	const int sapphire = s_ap.counts[AP_IDX_SAPPHIRE], gold = s_ap.counts[AP_IDX_GOLD], platinum = s_ap.counts[AP_IDX_PLATINUM];
	static const char *names[] = {"SAPPHIRE", "GOLD", "PLATINUM", "RELICS OF ONE KIND", "RELICS"};
	int best = sapphire > gold ? sapphire : gold;
	if (platinum > best) { best = platinum; }
	const int have[] = {sapphire, gold, platinum, best, sapphire + gold + platinum};
	const int mode = (unsigned)b->final_unlock < len(have) ? b->final_unlock : 0;
	*name = names[mode];
	return have[mode];
}

// What the race his garage offers still asks for.
static void APHub_OxideNeeds(struct APHubRow *row, bool final)
{
	const ctr_content_bosses *b = ap_content_plan_bosses();
	APHub_Need(row, "KEYS", s_ap.counts[AP_IDX_KEY], ctr_cfg.boss_req[AP_XROUTE_OXIDE].count);
	if (final)
	{
		const char *name;
		const int owned = HostRelicProgress(&name);
		APHub_Need(row, name, owned, b->final_count);
	}
	// The other goals wait only at the race that finishes the room.
	if (b->oxide_goal != (final ? AP_OXIDE_GOAL_FINAL : AP_OXIDE_GOAL_ANY)) { return; }
	APHub_Need(row, "BOSSES", AP_BossWonCount(ap_net_boss_won_bits()), b->bosses_required);
	APHub_Need(row, "GEMS", ap_content_plan_gems_held(&s_ap.counts[AP_IDX_GEM_RED]), ctr_cfg.goal_gems);
	if (!AP_WumpaGoalMet(ctr_wumpa_shop.goal, ap_net_wumpa_lifetime()))
	{
		APHub_Need(row, "WUMPA", (int)ap_net_wumpa_lifetime(), ctr_wumpa_shop.goal);
	}
}

static void APHub_OxideRow(struct APHubRow *row, const struct AdventureGarageView *garage)
{
	strcpy(row->title, "OXIDE GARAGE");
	const int rivals = ap_content_plan_bosses()->final.rival_count;
	if (!garage->final) { strcpy(row->activity, "OXIDE'S CHALLENGE"); }
	else if (rivals > 1) { snprintf(row->activity, sizeof(row->activity), "FINAL CHALLENGE, %d RIVALS", rivals); }
	else { strcpy(row->activity, "FINAL CHALLENGE"); }
	if (!garage->available) { return; }
	if (!ap_net_boss_won_known()) { APHub_Reason(row, "SYNCING"); }
	APHub_OxideNeeds(row, garage->final);
}

// The line under the title at his closed garage. NULL when it is open.
const char *APHub_OxideLocked(void)
{
	static struct APHubRow row;
	if (!APHub_AtGarage(0, &row) || row.launch) { return NULL; }
	return row.reason;
}
