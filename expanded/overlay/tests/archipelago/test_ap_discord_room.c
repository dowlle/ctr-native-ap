// Discord Status across a room: the real settings policy, frame hook and IPC
// worker against a fake Discord socket in the scratch folder. The game state
// and the room connection are simulated. The real Discord is never contacted.
#include <shared/ctr_test_scratch.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <platform/archipelago_discord.c>

struct sData sdata_static;
struct Data data;
static char s_dir[320];
const char *NativeAssets_GetBaseDir(void) { return s_dir; }
int NativeTextRuntime_LanguageSlot(const char *id) { (void)id; return -1; }
const char *NativeTextRuntime_LanguageId(int slot) { (void)slot; return NULL; }
#include <platform/config/native_config_ini.c>
#include <platform/config/native_config.c>

static bool s_connected;
static int s_checked = 12;
bool ArchipelagoLink_First(void) { return true; }
int ap_net_is_connected(void) { return s_connected; }
int ap_net_checked_count(void) { return s_checked; }
int ap_net_location_count(void) { return 477; }
int ArchipelagoVenue_Level(int id) { (void)id; return -1; }

static pthread_mutex_t s_lock = PTHREAD_MUTEX_INITIALIZER;
static int s_listener, s_accepts, s_open, s_clears;
static char s_last[2048];

static bool ReadAll(int fd, void *bytes, size_t size)
{
	for (char *p = bytes; size;)
	{
		const ssize_t got = recv(fd, p, size, 0);
		if (got <= 0) { return false; }
		p += got;
		size -= (size_t)got;
	}
	return true;
}

static void *FakeDiscord(void *unused)
{
	(void)unused;
	int fd;
	while ((fd = accept(s_listener, NULL, NULL)) >= 0)
	{
		pthread_mutex_lock(&s_lock);
		s_accepts++;
		s_open = 1;
		pthread_mutex_unlock(&s_lock);
		unsigned char header[AP_DISCORD_FRAME_HEADER];
		uint32_t op, length;
		static char body[2048];
		while (ReadAll(fd, header, sizeof(header)) && AP_Discord_GetHeader(header, &op, &length) && length < sizeof(body) && ReadAll(fd, body, length))
		{
			body[length] = 0;
			const char *reply = op == AP_DISCORD_OP_HANDSHAKE ? "{\"cmd\":\"DISPATCH\",\"evt\":\"READY\"}" : "{\"cmd\":\"SET_ACTIVITY\",\"evt\":null}";
			pthread_mutex_lock(&s_lock);
			if (op == AP_DISCORD_OP_FRAME)
			{
				if (strstr(body, "\"activity\":null")) { s_clears++; }
				strcpy(s_last, body);
			}
			pthread_mutex_unlock(&s_lock);
			AP_Discord_PutHeader(header, AP_DISCORD_OP_FRAME, (uint32_t)strlen(reply));
			send(fd, header, sizeof(header), MSG_NOSIGNAL);
			send(fd, reply, strlen(reply), MSG_NOSIGNAL);
		}
		close(fd);
		pthread_mutex_lock(&s_lock);
		s_open = 0;
		pthread_mutex_unlock(&s_lock);
	}
	return NULL;
}

static struct GameTracker s_game;

// Run the per-frame hook for a while, or until the last activity contains the text.
static bool Frames(const char *text, int ms)
{
	for (int i = 0; i < ms; i++)
	{
		ArchipelagoDiscord_Frame(&s_game);
		pthread_mutex_lock(&s_lock);
		const bool found = text && strstr(s_last, text);
		pthread_mutex_unlock(&s_lock);
		if (found) { return true; }
		usleep(1000);
	}
	return !text;
}

static void CheckState(int accepts, int open, int clears, const char *what)
{
	pthread_mutex_lock(&s_lock);
	const bool same = s_accepts == accepts && s_open == open && s_clears == clears;
	if (!same) { printf("accepts=%d open=%d clears=%d last=%s\n", s_accepts, s_open, s_clears, s_last); }
	pthread_mutex_unlock(&s_lock);
	CTR_TEST_CHECK(same, what);
}

int main(void)
{
	CtrTestScratch_Open(s_dir, sizeof(s_dir), "ap-discord-room", NULL);
	// Relative, since a socket path holds at most 107 characters.
	if (chdir(s_dir) != 0) { CtrTest_Bail("scratch folder"); }
	struct sockaddr_un address = {.sun_family = AF_UNIX, .sun_path = "discord-ipc-0"};
	unlink(address.sun_path);
	s_listener = socket(AF_UNIX, SOCK_STREAM, 0);
	pthread_t thread;
	if (bind(s_listener, (const void *)&address, sizeof(address)) || listen(s_listener, 4) || pthread_create(&thread, NULL, FakeDiscord, NULL))
	{
		CtrTest_Bail("fake Discord socket");
	}
	ap_discord_test_set_socket_dir(".");
	ap_discord_test_set_timing(20, 20, 1, 5);
	sdata->Loading.stage = LOAD_IDLE;
	s_game.levelID = AP_DISCORD_LEVEL_MAIN_MENU;

	CTR_TEST_SECTION("off by default, also in a room");
	Frames(NULL, 100);
	NativeConfig_EnterAP();
	s_connected = true;
	Frames(NULL, 100);
	NativeConfig_LeaveAP();
	s_connected = false;
	Frames(NULL, 100);
	CheckState(0, 0, 0, "never connects without the opt-in");

	CTR_TEST_SECTION("an opt-in survives opening and closing a room");
	g_config.discordStatus = true;
	CTR_TEST_CHECK(Frames("\"activity\":{", 3000), "activity outside a room");
	CTR_TEST_CHECK(!strstr(s_last, "Checks:"), "no check count outside a room");
	NativeConfig_EnterAP();
	s_connected = true;
	CTR_TEST_CHECK(Frames("Checks: 12/477", 1500), "the room's check count is shown");
	s_checked = 13;
	CTR_TEST_CHECK(Frames("Checks: 13/477", 1500), "the count follows the room");
	CheckState(1, 1, 0, "opening the room neither cleared the status nor reconnected");
	NativeConfig_LeaveAP();
	s_connected = false;
	Frames(NULL, 200);
	CTR_TEST_CHECK(!strstr(s_last, "Checks:"), "closing the room drops the check count");
	CheckState(1, 1, 0, "closing the room keeps the status");

	CTR_TEST_SECTION("turned off and on inside a room");
	NativeConfig_EnterAP();
	s_connected = true;
	Frames("Checks: 13/477", 1500);
	g_config.discordStatus = false;
	Frames(NULL, 500);
	CheckState(1, 0, 1, "turning it off clears the status and disconnects");
	NativeConfig_LeaveAP();
	s_connected = false;
	Frames(NULL, 200);
	CTR_TEST_CHECK(!g_config.discordStatus, "leaving the room does not turn it back on");
	CheckState(1, 0, 1, "and nothing more is sent");
	NativeConfig_EnterAP();
	g_config.discordStatus = true;
	CTR_TEST_CHECK(Frames("\"activity\":{", 1500), "it can be turned on inside a room");
	NativeConfig_LeaveAP();
	Frames(NULL, 100);
	CTR_TEST_CHECK(g_config.discordStatus, "and stays on after it");
	ap_discord_shutdown(500);
	unlink(address.sun_path);
	CtrTestScratch_Remove("ap-discord-room", NULL);
	return CtrTest_Summary();
}
