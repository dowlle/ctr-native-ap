// Hidden Mode: what may be named before the player has raced there.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;

static ctr_content_hidden hidden;
static bool found[2000];
static int sent;
static ctr_content_pad pad = {
	.physical = 3, .occupied = 1, .hub = N_SANITY_BEACH,
	.room_title = "Dragon: Mines", .display_name = "Other Revision",
	.letter_locations = {8}, .box_count = 1, .box_locations = {9}, .relic_locations = {10},
};
int ap_net_is_connected(void) { return 1; }
int ap_net_doors_ready(void) { return 1; }
int ap_net_location_checked(long long id) { return id == 10; }
int ap_content_plan_active(void) { return 1; }
static const ctr_content_pad cup = {.physical = 101, .occupied = 1, .cup = 1, .hub = N_SANITY_BEACH, .room_title = "Room Cup"};
const ctr_content_pad *ap_content_plan_pad(int id) { return id == pad.physical ? &pad : id == cup.physical ? &cup : NULL; }
const char *LANG_GetString(s32 id) { return id == 1 ? "N. SANITY BEACH" : id == 2 ? "CRASH COVE" : id == 3 ? "GEM CUP" : ""; }
const ctr_content_checks *ap_content_plan_checks(void) { return NULL; }
const int64_t *ap_content_plan_tracker_locations(int node, int *count)
{
	static const int64_t ids[] = {7, 8, 9, 10, 11, 12};
	*count = node == pad.physical ? len(ids) : 0;
	return *count ? ids : NULL;
}
const char *ap_content_plan_check_title(int64_t id)
{
	static const char *const names[] = {
		"Dragon: Mines: Finish (Any Position)", "Dragon: Mines: Letter C", "Dragon: Mines: Item Box 11",
		"Dragon: Mines: Sapphire Time Trial", "Dragon: Mines II: Trophy Race", "Hit Crash Bandicoot",
	};
	return id >= 7 && id <= 12 ? names[id - 7] : NULL;
}
const ctr_content_hidden *ap_content_plan_hidden(void) { return &hidden; }
int ap_net_discovered(int id) { return found[id]; }
void ap_net_discover(int id)
{
	found[id] = true;
	sent = id;
}

// Check 7 is on pad 3 and on the second leg of cup 101, 8 on both of its first
// legs, 9 is the cup's own, 10 is the third leg of the second garage's cup.
static const ctr_tracker_route box[] = {{.node = 3}, {.node = 101, .leg = 2}}, twice[] = {{.node = 101, .leg = 1}, {.node = 101, .leg = 2}},
                               gem[] = {{.node = 101}}, boss[] = {{.node = 1001, .leg = 3}};
const ctr_tracker_route *ap_content_plan_routes(int64_t code, int *count)
{
	*count = code == 7 || code == 8 ? 2 : code == 9 || code == 10 ? 1 : 0;
	return code == 7 ? box : code == 8 ? twice : code == 9 ? gem : code == 10 ? boss : NULL;
}

int main(void)
{
	CTR_TEST_CHECK(!HostHiddenNode(3) && !APHidden_Check(3, 7), "a room without Hidden Mode names everything");
	HostFoundNode(3);
	CTR_TEST_CHECK_EQ(sent, 0, "and keeps no record");
	hidden = (ctr_content_hidden){.present = 1};
	hidden.pad[3] = hidden.pad[101] = hidden.leg[101] = hidden.garage[1] = hidden.garage_leg[1] = 1;

	CTR_TEST_CHECK(HostHiddenNode(3) && !HostHiddenNode(4), "only the listed pads are secret");
	CTR_TEST_CHECK(HostHiddenNode(1001) && !HostHiddenNode(1000) && !HostHiddenNode(1004), "and the listed garages, never N. Oxide's");
	CTR_TEST_CHECK(!HostHiddenNode(-1) && !HostHiddenLeg(-1, 1), "no pad at all is not a secret");
	CTR_TEST_CHECK(APHidden_Check(101, 9), "a cup that was not entered hides its own check");

	HostFoundNode(101);
	CTR_TEST_CHECK_EQ(sent, 101, "entering a cup is remembered");
	HostFoundLeg(101, 1);
	CTR_TEST_CHECK_EQ(sent, 2011, "and so is its first leg");
	CTR_TEST_CHECK(!APHidden_Check(101, 9), "the cup's own check has a name now");
	CTR_TEST_CHECK(APHidden_Check(101, 7), "the second leg is still a secret");
	CTR_TEST_CHECK(!APHidden_Check(101, 8), "a check the first leg can pay is not");
	HostFoundLeg(101, 2);
	CTR_TEST_CHECK(!APHidden_Check(101, 7), "the second leg started");
	CTR_TEST_CHECK(HostHiddenNode(3) && APHidden_Check(3, 7), "racing a track in a cup does not give its own pad away");

	HostFoundNode(1001);
	CTR_TEST_CHECK_EQ(sent, 201, "a garage has a number of its own");
	CTR_TEST_CHECK(APHidden_Check(1001, 10), "a boss cup hides its legs as well");
	HostFoundLeg(1001, 3);
	CTR_TEST_CHECK_EQ(sent, 3013, "a boss cup's leg");
	CTR_TEST_CHECK(!APHidden_Check(1001, 10), "until they start");
	sent = 0;
	HostFoundLeg(1001, 3);
	HostFoundNode(4);
	CTR_TEST_CHECK_EQ(sent, 0, "nothing is recorded twice, or for an open pad");

	CTR_TEST_CHECK(!strcmp(HostHiddenCheck("Crash Cove: Item Box 3"), "??????: Item Box 3"), "the kind of check stays readable");
	CTR_TEST_CHECK(!strcmp(HostHiddenCheck("Dragon: Mines: Trophy Race"), "??????: Trophy Race"), "also with a colon in the track's name");
	CTR_TEST_CHECK(!strcmp(HostHiddenCheck("Hit Ripper Roo"), "HIDDEN CHECK"), "a name without a track part is replaced whole");
	CTR_TEST_CHECK(!strcmp(HostHiddenCheck(NULL), "HIDDEN CHECK"), "no name");

	CTR_TEST_SECTION("Track-specific check labels");
	data.metaDataLEV[N_SANITY_BEACH].name_LNG = 1;
	data.metaDataLEV[3].name_LNG = 2;
	data.AdvCups[1].lngIndex_CupName = 3;
	s_ap.ready = true;
	bool done = false;
	CTR_TEST_CHECK(!strcmp(APHub_CheckTrack(3), "??????"), "a hidden heading never exposes its destination");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 0, &done), "Finish (Any Position)"), "hide the track once and keep the objective");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 1, &done), "Letter 1 (NEED ITEM)"), "a letter of another game would name the track");
	CTR_TEST_CHECK(!strcmp(APHub_Where(3), "N. SANITY BEACH PAD"), "the entrance has a track's name, so only the hub is told");
	CTR_TEST_CHECK(!strcmp(APHub_Where(AP_HUB_GARAGE), "BOSS GARAGE"), "a garage is no track");
	char way[160];
	found[101] = found[2012] = true; // the other way, a cup and its second leg, is known
	for (int i = 0; i < 2; ++i)
	{
		CTR_TEST_CHECK(APHub_CheckRoute(1, 3, 0, i, way, sizeof(way)) == 2 && !strcmp(way, "HIDDEN"),
		               "a known way to a hidden pad's check would name the track on the pad");
	}
	CTR_TEST_CHECK(TrackerRoute(7, -1, 0, way, sizeof(way)) == 2 && !strcmp(way, "HIDDEN"), "a hinted check has two ways, and the first is a secret");
	CTR_TEST_CHECK(TrackerRoute(7, -1, 1, way, sizeof(way)) == 2 && !strcmp(way, "N. SANITY BEACH / GEM CUP / Room Cup, LEG 2"), "a hinted check still tells the known way");
	CTR_TEST_CHECK(!strcmp(APHub_ReportLabel(1, 3, 0, &done), "??????: Finish (Any Position)"), "report remains masked");
	HostFoundNode(3);
	CTR_TEST_CHECK(!strcmp(APHub_Where(3), "CRASH COVE"), "a found pad has its entrance back");
	CTR_TEST_CHECK(APHub_CheckRoute(1, 3, 0, 0, way, sizeof(way)) == 2 && !strcmp(way, "N. SANITY BEACH / CRASH COVE"), "this pad comes first");
	CTR_TEST_CHECK(APHub_CheckRoute(1, 3, 0, 1, way, sizeof(way)) == 2 && !strcmp(way, "N. SANITY BEACH / GEM CUP / Room Cup, LEG 2"), "then the cup and its leg");
	CTR_TEST_CHECK(APHub_CheckRoute(1, 3, 3, 0, way, sizeof(way)) == 1, "a check with one way");
	CTR_TEST_CHECK(!strcmp(APHub_CheckTrack(3), "Dragon: Mines"), "the heading uses the discovered room title");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 0, &done), "Finish (Any Position)"), "a colon in the title survives matching");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 1, &done), "Letter C (NEED ITEM)"), "preserve the letter and lock");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 2, &done), "AP BOX 1"), "retain the selected spot's local number");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 3, &done), "RELIC RACE - SAPPHIRE") && done, "retain the relic tier and completion");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 4, &done), "Dragon: Mines II: Trophy Race"), "ignore a partial title match");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 5, &done), "Hit Crash Bandicoot"), "a global check retains its whole name");
	CTR_TEST_CHECK(!strcmp(APHub_ReportLabel(1, 3, 0, &done), ap_content_plan_check_title(7)), "reports keep the track");
	pad.cup = true;
	CTR_TEST_CHECK(!APHub_CheckTrack(3) && !APHub_CheckTrack(AP_HUB_GARAGE), "multi-track pages have no shared name");
	CTR_TEST_CHECK(!strcmp(APHub_CheckLabel(1, 3, 0, &done), ap_content_plan_check_title(7)), "cup legs retain their tracks");
	return CtrTest_Summary();
}
