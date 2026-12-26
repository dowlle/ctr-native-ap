// Included by ArchipelagoSession.c. Supplies the options, the item feed and the
// stakes of the running race to the DeathLink rules shared with the native client.
#include "ArchipelagoDeathLink.h"
#include <ap_boss_won_flags.h>
#include <ap_deathlink.h>
#include <ap_deathlink_host.h>
#include <ap_win_logic.h>

static struct
{
	AP_ItemIdTally items; // every received item, starting copies included
	AP_WinStakesLatch latch;
	unsigned revision; // moves with every received item and replay
} s_stakes;

// ---- Options ----

static const int s_receiveRow[AP_DEATH_RECEIVE_CHOICES] = {-1, CTR_DL_OFF, CTR_DL_MASK_RESET, CTR_DL_RACE_LOSS, CTR_DL_WEAPON_HIT};

int AP_DeathLinkHostRow(int row)
{
	const struct APOptions *p = &s_ap.options;
	switch (row)
	{
	case AP_DEATH_ROW_RECEIVE: return s_receiveRow[p->deathLink];
	case AP_DEATH_ROW_FALL: return p->sendFall - 1;
	case AP_DEATH_ROW_HIT: return p->sendHit - 1;
	case AP_DEATH_ROW_LOSS: return p->sendLoss - 1;
	default: return -1;
	}
}

static const char *ReceiveName(int mode)
{
	switch (mode)
	{
	case CTR_DL_OFF: return "OFF";
	case CTR_DL_RACE_LOSS: return "RACE LOSS";
	case CTR_DL_WEAPON_HIT: return "WEAPON HIT";
	default: return "MASK RESET"; // the removed ANY HIT received like this too
	}
}

void ArchipelagoDeathLink_RowText(int row, int choice, char *text, int size)
{
	const bool room = s_ap.attached && ctr_cfg_active();
	const APDeathLinkState seed = AP_DeathLinkResolve(ctr_cfg.death_link, ctr_cfg.death_link_send, -1, -1, -1, -1);
	if (row == AP_DEATH_ROW_RECEIVE)
	{
		const int shown = room && !choice ? AP_DeathLinkRowValue(-1) : s_receiveRow[choice];
		if (shown >= 0) { snprintf(text, size, "%s", ReceiveName(shown)); }
		else if (room) { snprintf(text, size, "SEED: %s", ReceiveName(seed.recv)); }
		else { snprintf(text, size, "SEED"); }
		return;
	}
	const int trigger = row == AP_DEATH_ROW_FALL ? AP_DL_TRIG_FALL : row == AP_DEATH_ROW_HIT ? AP_DL_TRIG_HIT : AP_DL_TRIG_LOSS;
	if (choice) { snprintf(text, size, "%s", choice == 2 ? "ON" : "OFF"); }
	else if (room) { snprintf(text, size, "SEED: %s", seed.send & trigger ? "ON" : "OFF"); }
	else { snprintf(text, size, "SEED"); }
}

void AP_FeedDeathLinkLine(const char *text, int ignored)
{
	char line[AP_FEED_TEXT_CAP];
	if (!ArchipelagoSession_FeedEnabled() || !AP_RewardTextName(text, line, sizeof(line) - 1)) { return; }
	AP_FeedLinesEnqueue(&s_ap.feed, line, ignored ? HOST_FEED_IGNORED : AP_ITEM_CLASS_TRAP, 0);
}

// ---- Stakes: is a win of this race still open, and in logic? ----

static int StakesItemCount(void *user, long id) { (void)user; return AP_ItemIdTallyCount(&s_stakes.items, id); }
static int StakesBossesWon(void *user) { (void)user; return AP_BossWonCount(ap_net_boss_won_bits()); }
static int StakesCollected(void *user, long code) { (void)user; return HostChecked(code); }

static int StakesAdd(long *set, int count, int64_t code)
{
	if (code > 0 && code <= INT_MAX && count < AP_WS_WINSET_MAX) { set[count++] = (long)code; }
	return count;
}

// The checks the native client counts as this race's win (AP_ContentWinSet).
static int StakesWins(long set[AP_WS_WINSET_MAX])
{
	const bool cup = s_ap.cup.armed;
	const ap_xroute *route = cup ? &s_ap.cup.route : &s_ap.attempt;
	if (!route->attempt || !ap_content_plan_active()) { return 0; }
	if (route->kind == AP_XROUTE_BOSS) { return StakesAdd(set, 0, route->route_code); }
	const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
	if (!pad) { return 0; }
	if (cup)
	{
		const int count = StakesAdd(set, 0, pad->trophy_location);
		return route->garage >= 0 ? count : StakesAdd(set, count, pad->sweep_location);
	}
	if (route->kind == AP_XROUTE_ARENA || route->mode == AP_CONTENT_MODE_TROPHY) { return StakesAdd(set, 0, pad->trophy_location); }
	int count = 0;
	if (route->mode == AP_CONTENT_MODE_CTR)
	{
		count = StakesAdd(set, count, pad->ctr_location);
		return StakesAdd(set, count, ap_content_mode_paired_trophy(pad, route->mode));
	}
	for (int i = 0; i < 3; ++i) { count = StakesAdd(set, count, pad->relic_locations[i]); }
	return count;
}

static AP_WinLogicEnv StakesEnv(void)
{
	return (AP_WinLogicEnv){
		.item_count = StakesItemCount, .item_count_includes_start = 1, .bosses_won = StakesBossesWon, .collected = StakesCollected,
		.boost_mode = ctr_cfg.boost_mode, .boost_tree = ctr_cfg.boost_tree, .starting_character = ctr_cfg.starting_character,
		.character_unlocks = ctr_cfg.character_unlocks != 0, .racer_team = ctr_cfg.racer_team,
		.combined_racers = ctr_cfg.combined_racers, .start_rank = ctr_cfg.start_rank, .unreliable = s_stakes.items.overflow,
		.custom_racers = ctr_cfg.custom_racer_count, .custom_rivals = ctr_cfg.custom_rival_count, .custom_racer_item = ctr_cfg.custom_racer_item,
	};
}

static AP_WinStakes StakesNow(void)
{
	long set[AP_WS_WINSET_MAX];
	const int count = StakesWins(set);
	const AP_WinLogicEnv env = StakesEnv();
	const AP_WinStakes stakes = AP_WinStakesDecide(&ctr_win_logic, &env, set, count);
	char line[160];
	snprintf(line, sizeof(line), "[AP DEATH] race stakes level=%d wins=%d first=%ld -> %s (%s)\n", GAME_TRACKER->levelID, count,
	         count ? set[0] : 0, stakes.stakes ? "a loss sends" : "exempt", AP_WinStakesWhyText(stakes.why));
	AP_LogLine(line);
	return stakes;
}

void AP_WinStakesOnLevelStart(struct GameTracker *game, int racingLevel)
{
	const bool race = game && racingLevel && s_ap.attached && ctr_cfg_active() &&
	                  (game->gameMode1 & (ADVENTURE_MODE | ADVENTURE_ARENA)) == ADVENTURE_MODE;
	const bool cup = race && (game->gameMode1 & ADVENTURE_CUP);
	const int need = AP_WinStakesLevelStart(&s_stakes.latch, race, cup);
	if (need != AP_WS_NEED_NONE) { AP_WinStakesRecord(&s_stakes.latch, need, StakesNow()); }
}

int AP_WinStakesAllowLossSend(struct GameTracker *game, int inCup, const char *cause)
{
	AP_WinStakes stakes;
	if (!game) { return 1; }
	if (!AP_WinStakesCurrent(&s_stakes.latch, inCup, &stakes))
	{
		// Connected during the race, so nothing was decided at its start.
		stakes = StakesNow();
		AP_WinStakesRecord(&s_stakes.latch, inCup ? AP_WS_NEED_CUP : AP_WS_NEED_RACE, stakes);
	}
	if (!stakes.stakes)
	{
		char line[160];
		snprintf(line, sizeof(line), "[AP DEATH] race_loss not sent (%s): %s\n", cause ? cause : "?", AP_WinStakesWhyText(stakes.why));
		AP_LogLine(line);
	}
	return stakes.stakes;
}

// ---- Session ----

static void HostDeathReceive(long long item)
{
	AP_ItemIdTallyAdd(&s_stakes.items, item);
	s_stakes.revision++;
}
static void HostDeathCupEntered(void) { AP_WinStakesCupEntered(&s_stakes.latch); }

// Each connection replays every receipt and needs its own DeathLink tag.
static void HostDeathConnected(void)
{
	unsigned long long identity = 0;
	const int known = ap_net_identity_hash(&identity);
	AP_ItemIdTallyReset(&s_stakes.items);
	s_stakes.revision++;
	AP_WinStakesConnectHash(&s_stakes.latch, known, identity);
	AP_DeathLinkConnectReset();
}

static void HostDeathFrame(void) { AP_DeathLinkTick(GAME_TRACKER); }

// Called after the connection closed, so no tag is sent.
static void HostDeathClose(void)
{
	AP_DeathLinkConnectReset();
	memset(&s_stakes, 0, sizeof(s_stakes));
}
