// The port the hub pause menu shows beside Resume: only while the room this
// game opened is live. The Solo job code and the network are doubles.
#include <shared/ctr_test.h>
#include <platform/archipelago_solo.c>

static int state, livePort, starts;
static bool active;

int AP_Solo_LivePort(void) { return livePort; }
int AP_Solo_SessionState(void) { return state; }
int AP_Solo_SessionActive(void) { return active; }
int AP_Solo_SetPassword(const char *password) { (void)password; return 1; }
int AP_Solo_SessionStartPlayer(const char *room, const char *player)
{
	(void)room; (void)player;
	++starts;
	active = true;
	state = AP_SOLO_SESSION_STARTING;
	livePort = 0;
	return 1;
}
const char *AP_Solo_SessionError(void) { return ""; }
const char *AP_Solo_RuntimeProblem(void) { return NULL; }
void AP_Solo_BeforeReconnect(void) { active = false; state = AP_SOLO_SESSION_STOPPING; }
void AP_Solo_Tick(void) {}
void AP_Solo_Shutdown(void) { active = false; state = AP_SOLO_SESSION_NONE; }
int ap_net_dial_blocked(void) { return 0; }
void ap_net_shutdown(void) {}
void ArchipelagoSession_Redial(const char *uri, const char *player, const char *password) { (void)uri; (void)player; (void)password; }
void ArchipelagoSession_ServerDown(bool down) { (void)down; }
enum APProfileStatus APCard_Read(int slot, struct APProfile *out) { (void)slot; (void)out; return AP_PROFILE_EMPTY; }
const struct NativeTrackRegistry *NativeTrackLibrary_Current(void) { return NULL; }
size_t NativeTrackRegistry_Count(const struct NativeTrackRegistry *registry) { (void)registry; return 0; }
const struct NativeTrackMetadata *NativeTrackRegistry_Get(const struct NativeTrackRegistry *registry, int id) { (void)registry; (void)id; return NULL; }
int NativeTrackLibrary_IsEnabled(const struct NativeTrackMetadata *track) { (void)track; return 0; }
int NativeTrackLibrary_AllowsDetectedMode(const struct NativeTrackMetadata *track, unsigned int mode) { (void)track; (void)mode; return 0; }
int NativeTrackLibrary_RelicTargetTime(const struct NativeTrackMetadata *track, int tier) { (void)track; (void)tier; return 0; }

static void Live(int port)
{
	state = AP_SOLO_SESSION_LIVE;
	livePort = port;
}

// The room as the menu opens it. Returns once the game may dial.
static void Open(const char *uri)
{
	struct APProfile slot = {.address = "solo:0123456789abcdef", .player = "Solo"};
	struct ArchipelagoSoloEndpoint endpoint;
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Start(&slot, "", &endpoint), AP_SOLO_HOST_STARTING, "the server starts");
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 0, "no port while it starts");
	state = AP_SOLO_SESSION_CONNECTING;
	AP_Net_Reconnect(uri, "Solo", "");
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Start(&slot, "", &endpoint), AP_SOLO_HOST_READY, "the server answered");
	CTR_TEST_CHECK(!strcmp(endpoint.uri, uri), "the game dials the reported address");
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 0, "no port before the room is live");
}

int main(void)
{
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 0, "no port without a room");

	Open("ws://127.0.0.1:58636");
	Live(58636);
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 58636, "the live port");

	// The server died: its successor may get another port.
	state = AP_SOLO_SESSION_FAILED;
	livePort = 0;
	starts = 0;
	ArchipelagoSolo_Frame();
	CTR_TEST_CHECK_EQ(starts, 1, "a dead server restarts");
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 0, "the old port is gone during the restart");
	Live(58674);
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 58674, "the new port replaces it");

	// A hosted room calls this first. A server that is still saving shows nothing.
	ArchipelagoSolo_Leave();
	livePort = 58674;
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 0, "no port in a hosted room");

	active = false;
	Open("ws://127.0.0.1:38301");
	Live(38301);
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 38301, "a fixed port shows the same way");
	ArchipelagoSolo_Shutdown();
	CTR_TEST_CHECK_EQ(ArchipelagoSolo_Port(), 0, "no port after shutdown");
	return CtrTest_Summary();
}
