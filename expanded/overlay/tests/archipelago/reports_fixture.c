#include <unistd.h>
#include <ap_logic_reports.h>
#include <ap_lap_upload.h>
#include "../../game/adventure-rules/ArchipelagoReports.h"

// Every pickup check of a room can be described and reported. The
// report waits in its file: nothing in this test runs the sender.
static void run_reports(bool pickups)
{
	int family[8] = {0}, open = 0, pads[AP_HUB_NODES];
	struct APLogicEvidence e;
	ArchipelagoReports_Init(true);
	for (int id = 35010000; id < 35400000; id++)
	{
		if (!ap_net_location_exists(id) || !AP_LogicEvidence(id, &e)) { continue; }
		REQUIRE(e.family > 0 && e.family < 8 && e.ordinal > 0 && *e.track && *e.revision && e.mode < 0);
		family[e.family]++;
	}
	fprintf(stderr, "pickups: %d boxes, %d + %d + %d crates and fruit, %d letters\n", family[1], family[2], family[3], family[4], family[5]);
	REQUIRE(!apShareLogic && !apShareRelics);
	if (!pickups) { return; }
	for (int i = 0; i < 2500 && !APHub_Live(); ++i) { poll(); }
	for (int hub = 0; hub < 5; hub++)
	{
		const int count = APHub_Nodes(hub, pads);
		for (int i = 0; i < count; i++)
		{
			for (int check = 0; check < 300; check++) { open += APHub_ReportOpen(hub, pads[i], check); }
		}
	}
	fprintf(stderr, "tracker rows to report: %d\n", open);
	REQUIRE(open >= family[1] + family[2] + family[3] + family[4] + family[5] && open > 0);
	REQUIRE(!APHub_ReportSend(AP_REPORT_OTHER)); // the last row asked for does not exist
	// The same through the pause menu: tracker, checks, reason, confirm.
	bool sent = false;
	struct GameTracker *const before = sdata->gGT;
	pad_world_reset(N_SANITY_BEACH, 0);
	sdata->gGamepads = &hubPads;
	s_gt.backBuffer = &hubBuffer;
	MM_APHub_Pause();
	for (int i = 0, count = APHub_Nodes(1, pads); i < count && !sent; i++)
	{
		s_hubUI.hub = 1;
		s_hubUI.physical = pads[i];
		s_hubUI.parent = HUB_TRACKER;
		HubPage_Open(HUB_CHECKS, 0);
		const int rows = HubPage_Count();
		for (int check = 0; check < rows && !sent; check++, tap(BTN_DOWN))
		{
			tap(0);
			if (!s_hubUI.reportable) { continue; }
			tap(BTN_SQUARE);
			REQUIRE(s_hubUI.page == HUB_REPORT && s_hubUI.check == check);
			tap(BTN_TRIANGLE);
			REQUIRE(s_hubUI.page == HUB_CHECKS && s_hubUI.cursor == check);
			tap(0);
			tap(BTN_SQUARE);
			tap(BTN_DOWN);
			tap(BTN_CROSS);
			REQUIRE(s_hubUI.page == HUB_REPORT_SEND && s_hubUI.route == 1);
			tap(BTN_CROSS);
			REQUIRE(s_hubUI.page == HUB_REPORT_SEND && access("ctr-logic-consent-v1.dat", F_OK));
			tap(BTN_SQUARE);
			REQUIRE(s_hubUI.page == HUB_CHECKS && s_hubUI.cursor == check && !strcmp(s_hubUI.message, "REPORT QUEUED FOR AP-PIE"));
			sent = true;
			break; // the next row would be open for a report again
		}
	}
	memset(&s_hubUI, 0, sizeof(s_hubUI));
	sdata->gGT = before;
	REQUIRE(sent && !ap_net_send_attempts() && !access("ctr-logic-consent-v1.dat", F_OK) && !APHub_ReportSend(AP_REPORT_EASIER));
	ArchipelagoReports_Init(true);
	REQUIRE(!apShareLogic && !strcmp(ArchipelagoReports_Value(AP_SHARE_LOGIC), "OFF"));
	REQUIRE(!strcmp(ArchipelagoReports_Status(AP_SHARE_LOGIC), "Queued for AP-Pie."));
	REQUIRE(!unlink("ctr-logic-consent-v1.dat"));
	ArchipelagoReports_Init(false);
	ArchipelagoReports_Change(AP_SHARE_LOGIC);
	REQUIRE(!apShareLogic && strstr(ArchipelagoReports_Status(AP_SHARE_LOGIC), "first") && access("ctr-logic-consent-v1.dat", F_OK));
	ArchipelagoReports_Init(true);
}
