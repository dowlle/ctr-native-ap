// A whole Play Solo session without the game: the real job code, the bundled
// runtime, the private server and the AP line. Arguments: client folder (with
// solo-runtime and ctr.apworld) and a folder with installed tracks in tracks/.
#define main demo_main
#include "demo_client.c"
#undef main
#include <ctype.h>
#include <dirent.h>
#include <signal.h>
#include <unistd.h>
#include <ap_solo.h>
#include <platform/archipelago_solo.h>

static char s_base[1024], s_assets[1024];
static struct APProfile s_slot;
static bool s_slotSaved, s_badSlot;
const char *NativeAssets_GetBaseDir(void) { return s_base; }
const char *NativeAssets_GetAssetDir(void) { return s_assets; }
enum APProfileStatus APCard_Read(int slot, struct APProfile *out)
{
	if (slot == 2 && s_badSlot) { return AP_PROFILE_INVALID; }
	if (slot || !s_slotSaved) { return AP_PROFILE_EMPTY; }
	*out = s_slot;
	return AP_PROFILE_SAVED;
}
#undef REQUIRE
#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAILED %d: %s (job: %s, session: %s, net: %s)\n", __LINE__, #x, AP_Solo_JobErrorText(), AP_Solo_SessionError(), ap_net_last_error()); AP_Solo_Shutdown(); exit(1); } } while (0)
static void frame(void)
{
	ArchipelagoSolo_Frame();
	ArchipelagoSession_Frame();
	nanosleep(&(struct timespec){0, 5000000}, NULL);
}
#define WAIT(done, seconds) do { const time_t until = time(NULL) + (seconds); while (!(done) && time(NULL) < until) { frame(); } REQUIRE(done); } while (0)
static void job(const char *name, int started)
{
	REQUIRE(started);
	WAIT(AP_Solo_JobState() != AP_SOLO_JOB_RUNNING, 60);
	REQUIRE(AP_Solo_JobState() == AP_SOLO_JOB_DONE);
	printf("%s ok\n", name);
}
static int track(const char *title, struct APSoloTrackInfo *info)
{
	for (int i = 0; i < AP_Solo_TrackCount(); i++)
	{
		if (AP_Solo_TrackGet(i, info) && !strcmp(info->title, title)) { return i; }
	}
	return -1;
}
// The Python server is this process' only child while a room runs.
static int server(void)
{
	int found = 0;
	DIR *proc = opendir("/proc");
	for (struct dirent *e; (e = readdir(proc));)
	{
		char path[300], state = 0, name[64];
		int parent = 0;
		if (!isdigit((unsigned char)e->d_name[0])) { continue; }
		snprintf(path, sizeof(path), "/proc/%s/stat", e->d_name);
		FILE *f = fopen(path, "r");
		if (!f) { continue; }
		if (fscanf(f, "%*d (%63[^)]) %c %d", name, &state, &parent) == 3 && parent == getpid() && state != 'Z') { found = atoi(e->d_name); }
		fclose(f);
	}
	closedir(proc);
	return found;
}
// Looks once: a dying server may be gone by a second look.
static bool server_replaced(int first)
{
	const int now = server();
	return now && now != first;
}
static void play(void)
{
	struct ArchipelagoSoloEndpoint endpoint;
	enum ArchipelagoSoloState state;
	const time_t until = time(NULL) + 60;
	while ((state = ArchipelagoSolo_Start(&s_slot, s_slot.password, &endpoint)) == AP_SOLO_HOST_STARTING && time(NULL) < until) { frame(); }
	if (state != AP_SOLO_HOST_READY) { fprintf(stderr, "%s\n", ArchipelagoSolo_Error()); }
	REQUIRE(state == AP_SOLO_HOST_READY);
	REQUIRE(!ArchipelagoSession_Connect("ctr-expanded-solo-test", endpoint.uri, endpoint.player, endpoint.password, s_base));
	REQUIRE(!ArchipelagoSolo_Port());
	WAIT(ArchipelagoSession_Room() && AP_Solo_SessionState() == AP_SOLO_SESSION_LIVE, 30);
	// The pause menu names the port this game dialed.
	REQUIRE(ArchipelagoSolo_Port() > 0 && ArchipelagoSolo_Port() == atoi(strrchr(endpoint.uri, ':') + 1));
}
static void leave(void)
{
	ArchipelagoSession_Close();
	ArchipelagoSolo_Leave();
	REQUIRE(!ArchipelagoSolo_Port());
	WAIT(!AP_Solo_SessionActive(), 15);
	REQUIRE(!server());
}
static void sees_check(long long location)
{
	WAIT(ap_net_is_connected() && ap_net_location_checked(location), 20);
}

int main(int argc, char **argv)
{
	enum { FIRST = 35011000 };
	const char *custom = argc > 3 ? argv[3] : "Garden Speedway";
	struct NativeTrackScanResult scan;
	struct APSoloStartInfo start;
	struct APSoloTrackInfo info;
	struct APSoloRoomInfo room;
	char tracks[1100], pads[4096], uid[20];
	REQUIRE(argc >= 3);
	setvbuf(stdout, NULL, _IOLBF, 0);
	// This entry point replaces demo_main, including its initial hub setup.
	pad_world_init();
	pad_world_reset(N_SANITY_BEACH, 0);
	snprintf(s_base, sizeof(s_base), "%s/", argv[1]);
	snprintf(s_assets, sizeof(s_assets), "%s", argv[2]);
	snprintf(tracks, sizeof(tracks), "%s/tracks", argv[2]);
	REQUIRE(NativeTrackLibrary_Refresh(tracks, &scan));
	REQUIRE(!AP_Solo_RuntimeProblem());

	job("list", AP_Solo_ListStart());
	REQUIRE(!AP_Solo_RoomCount() && AP_Solo_StartCount() > 1 && AP_Solo_StartGet(0, &start) && start.isPreset);
	job("describe", AP_Solo_DescribeStart(start.path));
	REQUIRE(AP_Solo_OptionCount() > 20 && AP_Solo_OptionsBlocked() < 0);

	job("tracks", AP_Solo_TracksStart(start.path));
	int row = track(custom, &info);
	REQUIRE(row >= 0);
	if (info.needsLaps)
	{
		REQUIRE(AP_Solo_TrackKeepLaps(row));
		job("tracks with laps", AP_Solo_TracksStart(start.path));
		row = track(custom, &info);
		REQUIRE(row >= 0 && !info.needsLaps);
	}
	for (int i = 0; i < AP_Solo_TrackCount(); i++)
	{
		struct APSoloTrackInfo other;
		AP_Solo_TrackGet(i, &other);
		printf("  %s %s | %s | laps %d | %s\n", other.title, other.revision, other.modes, other.needsLaps, other.modeReason);
	}
	AP_Solo_TrackCycle(row);
	AP_Solo_TrackCycle(row);
	REQUIRE(AP_Solo_TrackGet(row, &info) && info.pick == AP_SOLO_TRACK_GUARANTEED);

	const char *yamls[] = {start.path}, *names[] = {"Solo Racer"};
	job("warp pads", AP_Solo_PadPreviewStart(yamls, names, 1, start.presetId, 1));
	AP_Solo_PadPreviewResult(0, 1, pads, sizeof(pads));
	REQUIRE(*pads);
	AP_Solo_JobClear();
	job("generate", AP_Solo_GenerateStart(start.path, names[0], start.presetId, 1));
	snprintf(uid, sizeof(uid), "%s", AP_Solo_JobResultRoom());
	job("list", AP_Solo_ListStart());
	REQUIRE(AP_Solo_RoomCount() == 1 && AP_Solo_RoomGet(0, &room) && !strcmp(room.roomId, uid) && !strcmp(room.slot, names[0]) && room.versionMatches);
	printf("  room %s, %d checks\n", room.roomId, room.checksTotal);

	struct APSoloPreview preview;
	int polled = 0;
	REQUIRE(AP_Solo_PreviewStart(uid));
	for (int i = 0; i < 6000 && !(polled = AP_Solo_PreviewPoll(&preview)); i++) { frame(); }
	REQUIRE(polled == 1 && preview.count == 1 && !preview.rows[0].mainMissing && !preview.rows[0].relicMissing);

	ArchipelagoSolo_Address(s_slot.address, uid);
	snprintf(s_slot.player, sizeof(s_slot.player), "%s", names[0]);
	snprintf(s_slot.password, sizeof(s_slot.password), "secret");
	play();
	s_slotSaved = true;
	REQUIRE(ArchipelagoSolo_FindSlot(uid, names[0]) == 0 && ArchipelagoSolo_FindSlot(uid, "Other") < 0);
	long long location = 0;
	for (long long id = FIRST; id < FIRST + 3000 && !location; id++)
	{
		if (ap_net_location_exists(id)) { location = id; }
	}
	REQUIRE(location && !ap_net_location_checked(location));
	ap_net_send_location(location);
	sees_check(location);
	printf("play ok, check %lld\n", location);

	const unsigned long long identity = ArchipelagoSession_Room();
	// Its server dies under a running game.
	const int first = server();
	REQUIRE(first > 1 && !kill(first, SIGKILL));
	WAIT(server_replaced(first) && AP_Solo_SessionState() == AP_SOLO_SESSION_LIVE, 60);
	sees_check(location);
	REQUIRE(ArchipelagoSession_Room() == identity && ArchipelagoSolo_Port() > 0);
	printf("server restart ok\n");
	leave();

	REQUIRE(!AP_Solo_RoomGet(1, &room));
	play();
	sees_check(location);
	printf("resume ok\n");
	REQUIRE(!AP_Solo_RoomDelete(uid));
	leave();

	snprintf(s_slot.password, sizeof(s_slot.password), "%s", "");
	job("same settings", AP_Solo_RegenerateStart(uid));
	REQUIRE(strcmp(AP_Solo_JobResultRoom(), uid));
	s_slotSaved = false;
	s_badSlot = true;
	REQUIRE(ArchipelagoSolo_UnreadableSlot() == 2 && !AP_Solo_RoomDelete(uid)); // it may play this room
	s_badSlot = false;
	REQUIRE(AP_Solo_RoomDelete(uid));
	job("list", AP_Solo_ListStart());
	REQUIRE(AP_Solo_RoomCount() == 1);
	ArchipelagoSession_Close();
	ArchipelagoSolo_Shutdown();
	NativeTrackLibrary_Shutdown();
	printf("solo session ok\n");
	return 0;
}
