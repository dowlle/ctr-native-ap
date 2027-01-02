// Hub gates across a lost connection, and the log lines that place a crash
// between leaving a race and driving in the hub.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
static AP_HubGates gates;
static int ready, messages;
static unsigned history;
static char message[256];
enum { CUPS = ADV_DOOR_GEMSTONE_VALLEY_TO_CUPS, VALLEY = ADV_DOOR_BEACH_TO_GEMSTONE_VALLEY, CUPS_BIT = 8 };

const AP_HubGates *ap_content_plan_hub_gates(void) { return &gates; }
int ap_net_doors_ready(void) { return ready; }
unsigned ap_net_doors_history(void) { return history; }
void ap_net_doors_record(unsigned bit) { history |= bit; }
void ap_xroute_clear(ap_xroute_session *session) { (void)session; }

void AP_LogLine(const char *text)
{
	++messages;
	snprintf(message, sizeof(message), "%s", text);
}

static bool Look(int door, struct AdventureUnlockProgress *keys)
{
	bool open = false;
	CTR_TEST_CHECK(HostDoor(door, keys, &open), "the room knows the gate");
	return open;
}

static void Room(bool online, int keys)
{
	s_ap.ready = ready = online;
	s_ap.counts[AP_IDX_KEY] = keys;
}

static void TestOffline(void)
{
	struct AdventureUnlockProgress keys;
	CTR_TEST_SECTION("A gate the room never answered for stays shut");
	Room(false, 0);
	history = CUPS_BIT;
	CTR_TEST_CHECK(!Look(CUPS, &keys) && keys.owned < keys.needed, "no answer yet");

	CTR_TEST_SECTION("An open gate stays open while the client is offline");
	Room(true, 2);
	CTR_TEST_CHECK(Look(CUPS, &keys) && keys.owned == 2 && keys.needed == 2, "two Keys and the history open it");
	Room(false, 0);
	CTR_TEST_CHECK(Look(CUPS, &keys) && keys.owned >= keys.needed, "the lost connection leaves it open");
	CTR_TEST_CHECK(!Look(VALLEY, &keys), "the other gates keep their own answer");
	s_ap.ready = true; // connected again, items still arriving
	CTR_TEST_CHECK(Look(CUPS, &keys), "the item replay leaves it open");

	CTR_TEST_SECTION("The room's next answer counts");
	Room(true, 1);
	CTR_TEST_CHECK(!Look(CUPS, &keys) && keys.owned == 1, "one Key does not pay for it");
	Room(false, 0);
	CTR_TEST_CHECK(!Look(CUPS, &keys) && keys.owned < keys.needed, "a shut gate stays shut offline");

	CTR_TEST_SECTION("A paid gate can be opened offline");
	history = 0;
	Room(true, 2);
	CTR_TEST_CHECK(!Look(CUPS, &keys) && keys.owned >= keys.needed, "paid for, not opened yet");
	Room(false, 0);
	CTR_TEST_CHECK(!Look(CUPS, &keys) && keys.owned >= keys.needed, "still paid for offline");
	HostOpenDoor(CUPS);
	CTR_TEST_CHECK(Look(CUPS, &keys), "opening it holds");
	Room(true, 2);
	CTR_TEST_CHECK(Look(CUPS, &keys), "also once the room is back");

	CTR_TEST_SECTION("A drawn price follows the same rules");
	gates.present = 1;
	gates.gate[3].mask = 1u << AP_IDX_KEY;
	gates.gate[3].count = 3;
	Room(true, 2);
	CTR_TEST_CHECK(!Look(CUPS, &keys) && keys.needed == 3, "the drawn price is not met");
	Room(true, 3);
	CTR_TEST_CHECK(Look(CUPS, &keys), "the drawn price is met");
	Room(false, 0);
	CTR_TEST_CHECK(Look(CUPS, &keys), "and holds offline");
}

static void TestTrace(void)
{
	static struct GameTracker tracker;
	static struct Level level;
	static struct InstDef objects[3];
	static struct Instance placed;
	CTR_TEST_SECTION("A gate is logged when its answer changes, not every frame");
	struct AdventureUnlockProgress keys;
	memset(&gates, 0, sizeof(gates));
	s_ap.gatesPaid = s_ap.gatesOpen = 0;
	history = CUPS_BIT;
	Room(true, 2);
	messages = 0;
	for (int i = 0; i < 5; ++i) { Look(CUPS, &keys); }
	CTR_TEST_CHECK_EQ(messages, 1, "one line for one change");
	CTR_TEST_CHECK(strstr(message, "[AP TRACE] gate bit=8 owned=2 needed=2 open=1"), "which gate and why");
	Room(false, 0);
	Look(CUPS, &keys);
	CTR_TEST_CHECK_EQ(messages, 1, "offline adds nothing");

	CTR_TEST_SECTION("A load reports the pool, missing objects and the first frame");
	sdata->gGT = &tracker;
	tracker.levelID = GEM_STONE_VALLEY;
	tracker.level1 = &level;
	tracker.JitPools.instance.maxItems = 64;
	level.ptrInstDefs = objects;
	level.numInstances = 3;
	objects[0].ptrInstance = &placed;
	ArchipelagoSession_LevelReady();
	CTR_TEST_CHECK_EQ(messages, 1, "nothing without a room");
	s_ap.attached = true;
	ArchipelagoSession_LevelReady();
	CTR_TEST_CHECK(messages == 2 && strstr(message, "level=25") && strstr(message, "free=0/64 missing=2"), "a full pool shows");
	sdata->Loading.stage = LOAD_REQUESTED;
	for (int i = 0; i < 4; ++i) { HostFirstFrame(); }
	CTR_TEST_CHECK_EQ(messages, 2, "no frame while loading");
	sdata->Loading.stage = LOAD_IDLE;
	HostFirstFrame();
	CTR_TEST_CHECK_EQ(messages, 2, "the first frame may still fail");
	for (int i = 0; i < 4; ++i) { HostFirstFrame(); }
	CTR_TEST_CHECK(messages == 3 && strstr(message, "[AP TRACE] running load="), "the second one is logged once");

	CTR_TEST_SECTION("A return names the pad and whether a cup ended");
	s_ap.cupReturning = true;
	s_ap.cupHub = THE_LOST_RUINS;
	s_ap.cupPad = 101;
	CTR_TEST_CHECK_EQ(HostArrival(THE_LOST_RUINS, 10), 101, "back at the cup's pad");
	CTR_TEST_CHECK(messages == 4 && strstr(message, "return hub=27 from=10 pad=101 cup=1"), "the cup is named");
	CTR_TEST_CHECK_EQ(HostArrival(THE_LOST_RUINS, 10), -1, "a later visit is no return");
	CTR_TEST_CHECK_EQ(messages, 4, "and is not logged");
}

int main(void)
{
	TestOffline();
	TestTrace();
	return CtrTest_Summary();
}
