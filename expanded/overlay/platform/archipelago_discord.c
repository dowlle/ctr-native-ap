// Expanded supplies the game state. Reuse CTR AP's privacy rules and IPC worker.
#include <common.h>
#include <platform/archipelago_discord.h>
#include <platform/archipelago_link.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <game/adventure-rules/ArchipelagoVenue.h>
#include <ap_discord_ipc.h>
#include <ap_expanded_venue.h>
#include <ap_net.h>
#include <stdlib.h>
#include <time.h>

enum { PRESENCE_SAMPLE_FRAMES = 30, PRESENCE_STOP_MS = 500 };

static void Discord_Shutdown(void)
{
	ap_discord_shutdown(PRESENCE_STOP_MS);
}

void ArchipelagoDiscord_Frame(const struct GameTracker *game)
{
	static bool enabled, registered;
	static unsigned sample;
	static ApDiscordRaceClock clock;
	const bool requested = g_config.discordStatus && ArchipelagoLink_First();
	if (enabled != requested)
	{
		if (!registered)
		{
			if (atexit(Discord_Shutdown) != 0) { return; }
			registered = true;
		}
		ap_discord_configure(requested, AP_DISCORD_APPLICATION_ID);
		enabled = requested;
		sample = 0;
		clock = (ApDiscordRaceClock){0};
	}
	if (!enabled || !game || !sdata || sample++ % PRESENCE_SAMPLE_FRAMES) { return; }

	// The native classifier knows the retail level range. An imported track
	// uses a larger ID, but its game mode still describes the actual race.
	const int level = game->levelID;
	const bool custom = level >= NATIVE_TRACK_CUSTOM_ID_BASE;
	const ApDiscordGameFacts facts = {
	    .gameMode1 = game->gameMode1, .gameMode2 = game->gameMode2,
	    .levelID = custom ? CRASH_COVE : level, .loading = sdata->Loading.stage != LOAD_IDLE};
	ApDiscordInput input = {0};
	input.view = AP_Discord_ClassifyView(&facts);
	if (input.view == AP_DISCORD_VIEW_NONE) { return; }
	input.levelID = level;
	input.cupID = game->cup.cupID;
	input.customTrack = custom;
	input.apConnected = ap_net_is_connected();
	if (input.apConnected)
	{
		input.checked = ap_net_checked_count();
		input.total = ap_net_location_count();
		input.cortexVortex = custom && (level == ArchipelagoVenue_Level(AP_XVENUE_CORTEX) ||
		                               level == ArchipelagoVenue_Level(AP_XVENUE_CORTEX_RELIC));
	}
	input.startEpoch = AP_Discord_RaceClockUpdate(&clock, input.view, level, (long long)time(NULL));
	ApDiscordActivity activity;
	if (AP_Discord_Compose(&input, &activity)) { ap_discord_publish(&activity); }
}
