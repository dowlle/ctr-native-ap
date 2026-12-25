#include <platform/archipelago_discord.c>
#include <shared/ctr_test.h>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
static bool first, connected;
static int transitions, published;
static ApDiscordActivity last;

bool ArchipelagoLink_First(void) { return first; }
int ap_net_is_connected(void) { return connected; }
int ap_net_checked_count(void) { return 12; }
int ap_net_location_count(void) { return 477; }
int ArchipelagoVenue_Level(int id) { return id == AP_XVENUE_CORTEX_RELIC ? NATIVE_TRACK_CUSTOM_ID_BASE + 1 : -1; }
void ap_discord_shutdown(unsigned timeout) { (void)timeout; }
void ap_discord_configure(int enabled, const char *app)
{
	CTR_TEST_CHECK(app && app[0], "Discord application");
	transitions += enabled ? 1 : -1;
}
void ap_discord_publish(const ApDiscordActivity *activity)
{
	last = *activity;
	published++;
}

int main(void)
{
	static struct GameTracker game;
	sdata->Loading.stage = LOAD_IDLE;
	game.levelID = AP_DISCORD_LEVEL_MAIN_MENU;
	first = true;
	ArchipelagoDiscord_Frame(&game);
	CTR_TEST_CHECK(!published && !transitions, "off at startup");
	first = false;
	g_config.discordStatus = true;
	ArchipelagoDiscord_Frame(&game);
	CTR_TEST_CHECK(!published && !transitions, "secondary window silent");
	first = true;
	ArchipelagoDiscord_Frame(&game);
	CTR_TEST_CHECK(published == 1 && transitions == 1 && !last.state[0] && !last.startEpoch, "menu offline");
	game.levelID = NATIVE_TRACK_CUSTOM_ID_BASE;
	game.gameMode1 = RELIC_RACE;
	for (int i = 0; i < PRESENCE_SAMPLE_FRAMES; ++i) { ArchipelagoDiscord_Frame(&game); }
	CTR_TEST_CHECK(published == 2 && !strcmp(last.details, "Custom track, Relic Race") && last.startEpoch > 0, "private import");
	connected = true;
	game.levelID++;
	for (int i = 0; i < PRESENCE_SAMPLE_FRAMES; ++i) { ArchipelagoDiscord_Frame(&game); }
	CTR_TEST_CHECK(!strcmp(last.details, "Cortex Vortex, Relic Race") && !strcmp(last.state, "Checks: 12/477"), "AP venue");
	g_config.discordStatus = false;
	ArchipelagoDiscord_Frame(NULL);
	CTR_TEST_CHECK(!transitions && published == 3, "turning off disconnects immediately");
	return CtrTest_Summary();
}
