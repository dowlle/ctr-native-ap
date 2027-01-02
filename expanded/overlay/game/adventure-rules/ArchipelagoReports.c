// Part of ArchipelagoSession.c. The race and the upgrades behind a shared
// report. ap_contribute.cpp decides what is kept and when it is sent.
#include "ArchipelagoReports.h"
#include <ap_logic_reports.h>
#include <ap_lap_upload.h>
#include <platform/archipelago_laps.h>
#include <platform/archipelago_card.h>
#include <platform/native_external_file.h>

// The consent and queue files belong to one program at a time.
static bool s_reports;
static bool s_offerDismissed;
static const char s_offerFile[] = "ctr-sharing-prompt-seen.dat";

// This marker only suppresses the invitation. The two signed consent
// records remain the only source of permission to send new data.
bool ArchipelagoReports_ShouldOffer(void)
{
	return s_reports && !s_offerDismissed && !apShareAI && !apShareRelics &&
	       NativeExternalFile_Inspect(s_offerFile) == NATIVE_PATH_MISSING;
}

void ArchipelagoReports_DismissOffer(void)
{
	if (!s_reports || s_offerDismissed) { return; }
	s_offerDismissed = true;
	FILE *file = NativeExternalFile_CreateExclusive(s_offerFile);
	if (file) { fclose(file); }
}

void ArchipelagoReports_Review(enum APShare share)
{
	if (!s_reports) { return; }
	if (share != AP_SHARE_AI && share != AP_SHARE_RELICS) { return; }
	if (share == AP_SHARE_AI ? apShareAI : apShareRelics)
	{
		ArchipelagoReports_Change(share);
		return;
	}
	AP_ContributionReview(share == AP_SHARE_RELICS);
	if (share == AP_SHARE_AI && apShareAI) { APLaps_Restart(); }
}

void ArchipelagoReports_Init(bool first)
{
	s_reports = first;
	if (first) { AP_ContributionInit(); APLaps_Init(); }
}

// Files and uploads wait for a menu, the hub or the end of a race.
void ArchipelagoReports_Frame(const struct GameTracker *game)
{
	if (!s_reports) { return; }
	if (AP_LapUpload_Frame()) { RECTMENU_ClearInputAndTaps(); }
	AP_ContributionTick(game && (game->gameMode1 & (END_OF_RACE | ADVENTURE_ARENA | MAIN_MENU)) != 0);
}

void ArchipelagoReports_CancelPicker(void)
{
	if (s_reports) { AP_LapUpload_AbandonSelection(); }
}

void ArchipelagoReports_Change(enum APShare share)
{
	if (!s_reports) { return; }
	if (share == AP_SAVE_AI) { APLaps_ToggleSave(); return; }
	if (share == AP_SHARE_AI) { APLaps_ChangeSharing(); return; }
	if (share == AP_UPLOAD_AI) { AP_LapUpload_PickWithPrivacy(APCard_StreamMode()); return; }
	if (share == AP_SHARE_RELICS)
	{
		apShareRelics = !apShareRelics;
		AP_ContributionChange(&apShareRelics, "");
		return;
	}
	if (share == AP_SHARE_RESET_LOGIC) { apResetLogic = true; }
	else { apShareLogic = !apShareLogic; }
	AP_LogicChange();
}

const char *ArchipelagoReports_Value(enum APShare share)
{
	if (share == AP_SHARE_RESET_LOGIC || share == AP_UPLOAD_AI) { return ""; }
	if (share == AP_SAVE_AI) { return APLaps_Saving() ? "ON" : "OFF"; }
	if (share == AP_SHARE_AI) { return APLaps_SharingValue(); }
	return (share == AP_SHARE_RELICS ? apShareRelics : apShareLogic) ? "ON" : "OFF";
}

const char *ArchipelagoReports_Status(enum APShare share)
{
	if (!s_reports) { return "Only the first open game window can share."; }
	if (share == AP_SAVE_AI) { return APLaps_Status(); }
	if (share == AP_SHARE_AI) { return APLaps_SharingStatus(); }
	if (share == AP_UPLOAD_AI) { return AP_LapUpload_Status(); }
	return share == AP_SHARE_RELICS ? AP_ContributionStatus(1) : AP_LogicStatus();
}

// The rank driven with. -1 when the room hands out no such upgrade, unless
// the player lowered the boost themselves.
int AP_RelicHostRank(int chain)
{
	bool perRacer;
	if (chain != AP_CAP_CHAIN_BOOST)
	{
		return ArchipelagoKart_Rule() == AP_KART_RANKS ? ArchipelagoKart_Stat(chain - AP_CAP_CHAIN_TOP_SPEED, 0) : -1;
	}
	const int boost = ArchipelagoKart_Boost(0);
	return ArchipelagoKart_Received(-1, &perRacer) < 0 && boost >= AP_CAP_BOOST_USF ? -1 : ArchipelagoKart_ReportTier(boost);
}

static int ReportRace(const struct GameTracker *game)
{
	// The numbers of the native client's AP_ClassifyRace.
	enum { RACE_TROPHY = 1, RACE_BOSS, RACE_RELIC, RACE_CRYSTAL, RACE_TOKEN };
	if (!game || !(game->gameMode1 & ADVENTURE_MODE) || (game->gameMode1 & (ADVENTURE_ARENA | MAIN_MENU))) { return -1; }
	if (IS_BOSS_RACE(game->gameMode1)) { return RACE_BOSS; }
	if (game->gameMode1 & RELIC_RACE) { return RACE_RELIC; }
	if (game->gameMode1 & CRYSTAL_CHALLENGE) { return RACE_CRYSTAL; }
	return game->gameMode2 & TOKEN_RACE ? RACE_TOKEN : RACE_TROPHY;
}

// A report from the hub describes the current kart, never an earlier race.
void AP_LogicRuntime(struct APLogicEvidence *out)
{
	enum { MASK_WEAPON = 6 }; // its row in the owned weapons
	const struct GameTracker *game = GAME_TRACKER;
	bool perRacer;
	out->mode = ReportRace(game);
	out->racer = ArchipelagoKart_EngineRacer(ArchipelagoKart_Racer()); // reports know the retail racers only
	out->boost = ArchipelagoKart_ReportTier(ArchipelagoKart_Received(-1, &perRacer));
	out->active = AP_RelicHostRank(AP_CAP_CHAIN_BOOST);
	out->speed = AP_RelicHostRank(AP_CAP_CHAIN_TOP_SPEED);
	out->accel = AP_RelicHostRank(AP_CAP_CHAIN_ACCEL);
	out->turn = AP_RelicHostRank(AP_CAP_CHAIN_TURNING);
	if (out->mode >= 0 && game->drivers[0] && AP_TrapWeakenedActive(game->drivers[0]))
	{
		out->active = AP_TrapWeakenBoostTier(out->active);
		if (out->speed > 0) { --out->speed; }
		if (out->accel > 0) { --out->accel; }
		if (out->turn > 0) { --out->turn; }
	}
	out->mask = !s_ap.weapons.enabled || s_ap.weapons.owned[MASK_WEAPON];
}

// Every pickup check leaves through here. The snapshot comes before the send,
// which can change the inventory.
static void HostPickup(int64_t code)
{
	if (apShareLogic && !HostChecked(code)) { AP_LogicPickup((int)code); }
	HostSendCheck(code);
}

// The check a player reports as wrong logic. Its code belongs to this room
// alone, so a new connection drops it.
static struct { int code; unsigned revision; } s_report;

bool APHub_ReportOpen(int hub, int physical, int index)
{
	struct APLogicEvidence evidence;
	const int64_t code = TrackerNodeCode(hub, physical, index);
	s_report.code = 0;
	if (!s_reports || !APHub_Live() || code <= 0 || code > INT_MAX || !ap_net_location_exists(code) || !AP_LogicEvidence((int)code, &evidence)) { return false; }
	s_report.code = (int)code;
	s_report.revision = ctr_cfg_parse_revision();
	return true;
}

bool APHub_ReportSend(enum APHubReport reason)
{
	const int code = s_report.code;
	s_report.code = 0;
	return s_reports && code && APHub_Live() && s_report.revision == ctr_cfg_parse_revision() &&
	       ap_net_location_exists(code) && AP_LogicManual(code, reason);
}
