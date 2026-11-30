#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdbool.h>
#include <platform/native_config.h>
#include <platform/native_render_scale.h>
#include <platform/native_window_geometry.h>
#ifdef CTR_AP_LAP_UPLOAD
#include <errno.h>
#include <platform/native_fs_utf8.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif
#endif

// Options live in "config.ini" in the working directory -- the same place the AP
// layer reads "ap-config.txt" from (see ap/ap_hooks.c AP_ReadConfig). Ported from
// thecodingbob/ctr-native (branch modularize-improve-config); his code wrote
// build/config.ini, changed here to a cwd-relative path so the menu and the AP
// config sit side by side.

NativeConfig g_config = {
	false, // skipIntro
	false, // increaseDrawDistance
	false, // disableSplitScreenLod
	false, // fullscreen (default windowed)
	0,     // aspectRatio (0 = 4:3, vanilla)
	true,  // dithering (default on: PSX-authentic)
	1,     // renderScale (1 = original PSX raster, the shipped default)
	true,  // smoothScaling (default on: linear presentation at scaled modes)
	false, // textureFiltering (default off: PSX-authentic point sampling)
	0,     // vsync (0 = Off, default: avoid double-throttling the retail draw-sync path)
	false, // muteWhenUnfocused (default off: a single-game setup keeps today's behaviour)
	NATIVE_WINDOW_GEOMETRY_POS_UNSET, // windowX  (unset = never saved)
	NATIVE_WINDOW_GEOMETRY_POS_UNSET, // windowY
	0,     // windowWidth  (0 = never saved)
	0,     // windowHeight
	false, // windowMaximized
	-1,    // volFx    (-1 = audio not captured; card / boot defaults stand)
	-1,    // volMusic
	-1,    // volVoice
	-1,    // stereo
#ifdef CTR_AP
	true,  // deviceAwareLabels (off forces PlayStation symbols)
	false, // skipHints
	false, // skipPodium (default off: ceremonies play unless the player opts out)
	false, // skipCutscenes (default off: boss and Oxide scenes play unless the player opts out)
	true,  // mapFlash (default on: vanilla-style Raceable flicker)
	false, // trackerPartialColour
	true,  // itemBoxColours (default on: follow the seed's item box colours)
	true,  // itemBoxNumbers (default on: show the authored location number)
	false, // sanityNumbers (default off: ordinary check object ordinals)
	AP_ITEM_FEED_ALL, // itemFeed
	0,     // aiDifficulty (0 = vanilla)
	-1,    // deathLink (-1 = follow the seed option)
	-1,    // dlSendFall (-1 = follow the seed's send triggers)
	-1,    // dlSendHit
	-1,    // dlSendLoss
	15,    // trapDuration (recommended default, seconds; 0 = full race)
	-1,    // raceTypeSelector (-1 = follow the seed's race_type_selector)
	0,     // bossMusic (0 = BOSS THEME, the behaviour every build had)
	0,     // lookJoe (0 = ORIGINAL: Komodo Joe's own model)
	"",    // uri      (empty = no saved room; startup skips the auto-dial)
	"",    // slot
	"",    // password
	true,  // updateCheck (default on: the pair-version notice is informational)
	"",    // updateLastSeen (empty = the title notice has never been shown)
	"",    // updateDeclined (empty = no updater offer declined)
	false, // boxAuthor (off: an authoring tool, not a player option)
	false, // navRecord (off: this one writes files to the player's disk)
	false, // navUseRecorded (off: changes how the AI drives)
	false, // navRepeatLaps (off: one recorded lap per contributor)
	false, // navOnlyMine
	"",    // navDriverName (empty = fall back to the Archipelago slot name)
	false, // discordStatus (off: nothing is opened or sent unless the player opts in)
	"",    // discordAppId (empty = the built-in AP_DISCORD_APPLICATION_ID)
#else
#ifdef CTR_BOX_AUTHORING
	false, // boxAuthor
#endif
#ifdef CTR_AI_LAP_RECORDER
	false, // navRecord
	false, // navUseRecorded
	false, // navRepeatLaps
	false, // navOnlyMine
	"",    // navDriverName (empty = recordings carry no name)
#endif
#endif
};

#ifdef CTR_AP_LAP_UPLOAD
static char g_lapUploadKey[66];
#endif

const ConfigEntry g_configEntries[] = {
#ifdef CTR_AP_LAP_UPLOAD
	{"Lap Upload", "lap_upload_key", "", CFG_STRING, g_lapUploadKey, 0, sizeof g_lapUploadKey, 0},
#endif
#ifdef CTR_AP
	{"Video & QoL", "device_aware_labels", "Button Prompts", CFG_BOOL, &g_config.deviceAwareLabels},
#endif
	{"Video & QoL", "skip_intro",               "Skip Intros",                  CFG_BOOL, &g_config.skipIntro},
	{"Video & QoL", "increase_draw_distance",   "Increase Draw Distance",       CFG_BOOL, &g_config.increaseDrawDistance},
	{"Video & QoL", "disable_split_screen_lod", "Split-Screen Detail", CFG_BOOL, &g_config.disableSplitScreenLod},
	// The three graphics options ported from thecodingbob/ctr-native
	// (widescreen-option / fullscreen-option / dithering-option branches). The
	// aspect_ratio row is CFG_ENUM: 0 = 4:3 (vanilla default), 1 = 16:9,
	// 2 = 16:10, 3 = 21:9, stepped through a fixed ladder and rendered as a name
	// (see the s_aspectValues/s_aspectNames ladders in game/230/MM_ConfigMenu.c).
	// Persists as its raw int value, same as CFG_INT.
	{"Video & QoL", "dithering",                "Dithering",                    CFG_BOOL, &g_config.dithering},
	{"Video & QoL", "fullscreen",               "Fullscreen",                   CFG_BOOL, &g_config.fullscreen},
	{"Video & QoL", "aspect_ratio",             "Aspect Ratio",                 CFG_ENUM, &g_config.aspectRatio},
	// Render-scale ladder (CFG_ENUM): 1 = ORIGINAL (shipped raster + VRAM
	// present, the default), 2/3/4 = fixed multiples, 0 = NATIVE (window-sized
	// raster). Stored as the raw mode value; the renderer clamps out-of-ladder
	// hand edits (NativeRenderScale_ClampMode) and applies edits on the next
	// frame boundary, so none of these rows needs a menu-exit hook.
	{"Video & QoL", "render_scale",             "Render Scale",                 CFG_ENUM, &g_config.renderScale},
	{"Video & QoL", "smooth_scaling",           "Smooth Scaling",               CFG_BOOL, &g_config.smoothScaling},
	{"Video & QoL", "texture_filtering",        "Texture Filtering",            CFG_BOOL, &g_config.textureFiltering},
	// VSync ladder (CFG_ENUM): 0 = Off (default), 1 = On, 2 = Adaptive. See
	// include/platform/native_vsync.h for the option -> SDL swap-interval
	// mapping and NativeRenderer_UpdateSwapIntervalState (platform/
	// native_renderer.c) for where it is applied, cached, and re-applied.
	{"Video & QoL", "vsync",                    "VSync",                        CFG_ENUM, &g_config.vsync},
	// Mute-when-unfocused (CFG_BOOL): off by default. On, the audio output is
	// silenced whenever the game window does not have input focus, for players
	// running several randomizer clients side by side. Decided in
	// include/platform/native_focus_mute.h, applied as an SDL output-stream gain
	// by NativeAudio_UpdateFocusMuteState (platform/native_audio.c) from
	// Platform_BeginScene, so it is picked up on the next frame and needs no
	// menu-exit hook.
	{"Video & QoL", "mute_when_unfocused",      "Mute in Background",          CFG_BOOL, &g_config.muteWhenUnfocused},
#ifdef CTR_AP
	// Skip Podium Ceremonies (issue #285, CFG_BOOL): a LOCAL client option, off
	// by default, that drops the hub podium for an ordinary Trophy, CTR
	// Challenge or ordinary Relic. Boss, Gem Cup and the Oxide relic transition
	// are preserved. Not slot_data: the seed owner must not control each
	// player's presentation preference. Consumed by AP_SkipPodium
	// (ap/ap_hooks.c) after the race's reward notification. Rendered and toggled
	// by the generic section menu with no menu-specific code.
	{"Video & QoL", "skip_podium",              "Skip Podium Ceremonies",       CFG_BOOL, &g_config.skipPodium},
	// Skip Cutscenes (issue #377, CFG_BOOL): a LOCAL client option, off by
	// default, that skips the adventure-hub boss and Oxide scenes a podium
	// leads into: a boss intro after a hub's last Trophy, a boss outro after
	// its Key, and the Oxide Final Challenge scene (which still counts as seen
	// for the once-per-seed flag). The skip takes the ordinary podium exit, the
	// same teardown every other podium uses. Not slot_data. Consumed by
	// AP_SkipCutscenes (ap/ap_podium_skip.c) from CS_Camera_ThTick_Podium.
	{"Video & QoL", "skip_cutscenes",           "Skip Cutscenes",               CFG_BOOL, &g_config.skipCutscenes},
#endif
	// Remembered window geometry: config-file-only, exactly like update_last_seen
	// below (State section, gated out of the in-game menu in BuildSectionMap,
	// game/230/MM_ConfigMenu.c). Gathered/applied in platform/native_renderer.c;
	// decision rules in include/platform/native_window_geometry.h.
	{"State",       "window_x",                 "Window X",                     CFG_INT,  &g_config.windowX},
	{"State",       "window_y",                 "Window Y",                     CFG_INT,  &g_config.windowY},
	{"State",       "window_w",                 "Window Width",                 CFG_INT,  &g_config.windowWidth},
	{"State",       "window_h",                 "Window Height",                CFG_INT,  &g_config.windowHeight},
	{"State",       "window_maximized",         "Window Maximized",             CFG_BOOL, &g_config.windowMaximized},
	// Audio section: config-file-only. Hidden from the in-game options menu (gated
	// out of BuildSectionMap in game/230/MM_ConfigMenu.c) because it is edited
	// through the vanilla audio screen and a CFG_INT would render there as a bare
	// "%d%%". Persisted here so the audio choice survives a launch. min/max/step
	// are unused (the menu never renders these rows), kept for CFG_INT table shape.
	{"Audio",       "vol_fx",                   "FX Volume",                    CFG_INT,  &g_config.volFx,    0, 255, 4},
	{"Audio",       "vol_music",                "Music Volume",                 CFG_INT,  &g_config.volMusic, 0, 255, 4},
	{"Audio",       "vol_voice",                "Voice Volume",                 CFG_INT,  &g_config.volVoice, 0, 255, 4},
	{"Audio",       "stereo",                   "Stereo",                       CFG_INT,  &g_config.stereo,   0, 1,   1},
#ifdef CTR_AP
	// Connection section (before Archipelago): CFG_STRING rows edited in the
	// connection manager. max = buffer capacity (see MM_ConfigMenu.c).
	{"Connection",  "uri",                      "Server",                       CFG_STRING, g_config.uri,      0, (int)sizeof(g_config.uri),      0},
	{"Connection",  "slot",                     "Slot",                         CFG_STRING, g_config.slot,     0, (int)sizeof(g_config.slot),     0},
	{"Connection",  "password",                 "Password",                     CFG_STRING, g_config.password, 0, (int)sizeof(g_config.password), 0},
	{"Archipelago", "skip_hints",               "Skip Aku Aku Hints",              CFG_BOOL, &g_config.skipHints},
	// Race type menu on plan pads (#208, CFG_ENUM SEED / ALWAYS / PRODUCTIVE).
	// SEED follows the seed's race_type_selector. Shown on the Gameplay page.
	{"Archipelago", "race_type_selector",       "Race Type Menu",               CFG_ENUM, &g_config.raceTypeSelector},
	// Boss Music (A4-61, CFG_ENUM BOSS THEME / TRACK): a LOCAL client option,
	// default BOSS THEME, asked for by a player on Discord (2026-11-11). TRACK
	// plays the venue's own music in boss races and boss cup legs instead of
	// the boss theme. Not slot_data: a presentation preference each player
	// picks for themselves. Shown on the Gameplay page.
	{"Archipelago", "boss_music",               "Boss Music",                   CFG_ENUM, &g_config.bossMusic},
	// Joe Look (character looks, JL2, CFG_ENUM): ORIGINAL or a look this seed
	// delivered as a filler item ("Joe Mama" = KOMODO MOE). Saved as the look's
	// item index; ap/ap_looks.c steps and labels it. Local, not slot_data.
	// Shown on the Gameplay page.
	{"Archipelago", "look_joe",                 "Joe Look",                     CFG_ENUM, &g_config.lookJoe},
	{"Archipelago", "map_flash",                "Hub Map Flashing",                    CFG_BOOL, &g_config.mapFlash},
	{"Archipelago", "tracker_partial_colour",   "Tracker: Mark Partial Pads",       CFG_BOOL, &g_config.trackerPartialColour},
	// Item Box Colours: this player's opt-out of the seed's AP item box colours
	// (color_boxes_by_item). Off = pink boxes for this player only. The menu
	// shows "OFF (SEED)" and ignores input while a loaded seed has colours off.
	{"Archipelago", "item_box_colours",         "Item Box Colours",             CFG_BOOL, &g_config.itemBoxColours},
	{"Archipelago", "item_box_numbers",         "Item Box Numbers",             CFG_BOOL, &g_config.itemBoxNumbers},
	{"Archipelago", "sanity_numbers",           "Crate / Fruit Numbers",        CFG_BOOL, &g_config.sanityNumbers},
	{"Archipelago", "item_feed",                "Item Feed",                    CFG_ENUM, &g_config.itemFeed},
	// CFG_ENUM: AI-difficulty preset, stepped through a fixed value ladder and
	// rendered as a preset name (see MM_ConfigMenu.c). Stored as its raw value.
	{"Archipelago", "ai_difficulty",            "AI Difficulty",                CFG_ENUM, &g_config.aiDifficulty},
	{"Archipelago", "death_link",               "DeathLink",                    CFG_ENUM, &g_config.deathLink},
	// DeathLink send triggers, one row each (SEED / OFF / ON), independent of the
	// receive row above. SEED follows slot_data death_link_send, or the legacy
	// coupling from death_link when the seed has no such key.
	{"Archipelago", "dl_send_fall",             "Send When I Fall",                 CFG_ENUM, &g_config.dlSendFall},
	{"Archipelago", "dl_send_hit",              "Send When Hit",                  CFG_ENUM, &g_config.dlSendHit},
	{"Archipelago", "dl_send_loss",             "Send When I Lose",                 CFG_ENUM, &g_config.dlSendLoss},
	{"Archipelago", "trap_duration",            "Trap Duration",                CFG_ENUM, &g_config.trapDuration},
	// Pair-version update notice (issue #150). A plain CFG_BOOL alongside
	// skip_hints/map_flash, so it renders and toggles with no menu changes.
	{"Archipelago", "update_check",             "New Version Notice",                 CFG_BOOL, &g_config.updateCheck},
	// Discord Status (issue #366, CFG_BOOL): a LOCAL option, off by default.
	// On, the Discord client on this machine shows the track, mode and check
	// count (ap/ap_discord.c). No room, slot or seed details are sent. Not
	// slot_data.
	{"Archipelago", "discord_status",           "Discord Status",               CFG_BOOL, &g_config.discordStatus},
	// Discord section: config-file-only (CTR_MenuSectionHidden). An override
	// for the Discord application ID, for testing before the built-in one is
	// set; empty means the built-in AP_DISCORD_APPLICATION_ID.
	{"Discord",     "application_id",           "Discord Application ID",       CFG_STRING, g_config.discordAppId, 0, (int)sizeof(g_config.discordAppId), 0},
	// State section: config-file-only, exactly like [Audio] above -- gated out of
	// BuildSectionMap (game/230/MM_ConfigMenu.c) so it is never a menu section.
	// This is remembered state, not an option, which is the reason it is hidden.
	// (The generic renderer does draw CFG_STRING rows read-only now, so hiding
	// this one is a decision about what it IS, no longer a missing renderer.)
	// Written by the title-screen notice itself, never by a menu row.
	{"State",       "update_last_seen",         "Update Last Seen",             CFG_STRING, g_config.updateLastSeen, 0, (int)sizeof(g_config.updateLastSeen), 0},
	// Signed in-game updater (issue #301): the declined release tag. Written by
	// the main-menu offer only, never by a menu row.
	{"State",       "update_declined_version",  "Update Declined Version",      CFG_STRING, g_config.updateDeclined, 0, (int)sizeof(g_config.updateDeclined), 0},
#endif
	// Box Author Mode is a saved option only in the dedicated authoring builds
	// (CTR_BOX_AUTHORING: the AP box authoring download and the authoring
	// client). The player client has it as a session switch on the Authoring
	// page instead (ap/ap_author_gate.h): keeping the row out of
	// g_configEntries there means NativeConfig_Load cannot revive it from a
	// stale box_author=true and every launch starts with it off.
#ifdef CTR_BOX_AUTHORING
	{"Authoring",   "box_author",               "Box Author Mode",              CFG_BOOL, &g_config.boxAuthor},
#endif
#if defined(CTR_AP) || defined(CTR_AI_LAP_RECORDER)
	// "Save" is in the label deliberately. The one option in this build that
	// writes to the player's disk should say so on the row itself, not only in a
	// manual nobody reads.
	{"Authoring",   "nav_record",               "Save AI Lap Recordings",       CFG_BOOL, &g_config.navRecord},
	{"Authoring",   "nav_use_recorded",         "Use Recorded AI Laps",         CFG_BOOL, &g_config.navUseRecorded},
	{"Authoring",   "nav_repeat_laps",          "Several Laps Per Driver",      CFG_BOOL, &g_config.navRepeatLaps},
	{"Authoring",   "nav_only_mine",            "Only My Recordings",           CFG_BOOL, &g_config.navOnlyMine},
	// Read-only on the menu, edited in config.ini. Empty renders as "-" and, in
	// an AP build, means the Archipelago slot name is used instead.
	{"Authoring",   "nav_driver_name",          "Driver Name",                  CFG_STRING, g_config.navDriverName, 0, (int)sizeof(g_config.navDriverName), 0},
#endif
};

const int g_numConfigEntries = sizeof(g_configEntries) / sizeof(g_configEntries[0]);

static bool g_configIniPresent = false;

bool NativeConfig_HasIni(void)
{
	return g_configIniPresent;
}

#ifdef CTR_AP
int NativeConfig_TrapDurationMs(void)
{
	static const int allowed[] = {10, 15, 20, 25, 30, 45, 60, 90};
	int i;
	if (g_config.trapDuration == 0)
		return 0;
	for (i = 0; i < (int)(sizeof(allowed) / sizeof(allowed[0])); i++)
		if (g_config.trapDuration == allowed[i])
			return allowed[i] * 1000;
	return 15000;
}
#endif

bool NativeConfig_FullscreenToggledFromWindow(bool windowFullscreen)
{
	return !windowFullscreen;
}

bool NativeConfig_FullscreenNeedsReapply(bool want, bool have, int lastRequested)
{
	return want != have && lastRequested != (want ? 1 : 0);
}

static bool ParseBool(const char *s)
{
	return strcmp(s, "true") == 0 || strcmp(s, "1") == 0;
}

static char *trimWhitespace(char *s)
{
	while (isspace((unsigned char)*s))
		s++;
	if (*s == '\0')
		return s;
	char *end = s + strlen(s) - 1;
	while (end > s && isspace((unsigned char)*end))
		end--;
	*(end + 1) = '\0';
	return s;
}

static void NativeConfig_ReadEntries(FILE *f, const ConfigEntry *entries, int count)
{
	char line[256];
	char section[64] = "";

	while (fgets(line, sizeof(line), f))
	{
		char *p = trimWhitespace(line);

		if (*p == '\0' || *p == ';' || *p == '#')
			continue;

		if (*p == '[')
		{
			char *end = strchr(p + 1, ']');
			if (end)
			{
				*end = '\0';
				strncpy(section, p + 1, sizeof(section) - 1);
				section[sizeof(section) - 1] = '\0';
			}
			continue;
		}

		char *eq = strchr(p, '=');
		if (!eq)
			continue;

		*eq = '\0';
		char *key = trimWhitespace(p);
		char *value = trimWhitespace(eq + 1);

		for (int i = 0; i < count; i++)
		{
			const ConfigEntry *e = &entries[i];
			if (strcmp(section, e->section) == 0 &&
			    strcmp(key, e->key) == 0)
			{
#ifdef CTR_AP
				if (e->valuePtr == &g_config.itemFeed)
				{
					// Old configs saved true/false and also accepted 1/0.
					g_config.itemFeed = strcmp(value, "2") == 0 ? AP_ITEM_FEED_IMPORTANT :
					                    ParseBool(value) ? AP_ITEM_FEED_ALL : AP_ITEM_FEED_OFF;
				}
				else
#endif
				if (e->type == CFG_BOOL)
					*(bool *)e->valuePtr = ParseBool(value);
				else if (e->type == CFG_STRING)
				{
					// value is already trimmed; plain key=value, no quoting.
					strncpy((char *)e->valuePtr, value, e->max - 1);
					((char *)e->valuePtr)[e->max - 1] = '\0';
				}
				else
					*(int *)e->valuePtr = atoi(value);
				break;
			}
		}
	}
}

void NativeConfig_Load(void)
{
	FILE *f = fopen("config.ini", "r");
	if (!f)
	{
		g_configIniPresent = false;
		printf("[Config] config.ini not found, using defaults\n");
		return;
	}

	g_configIniPresent = true;
	printf("[Config] loading config.ini\n");
	NativeConfig_ReadEntries(f, g_configEntries, g_numConfigEntries);
	fclose(f);

	// Snap a hand-edited render_scale onto the supported ladder at load, the
	// same clamp the renderer applies every frame. This keeps the menu row and
	// the running renderer in agreement for out-of-ladder values (a persisted
	// 9 would otherwise render at 4x while the row reads ORIGINAL).
	g_config.renderScale = NativeRenderScale_ClampMode(g_config.renderScale);
#ifdef CTR_AP
	// Keep the in-memory/menu value inside the public ladder even when a player
	// hand-edited an unsupported value. Zero is the intentional Full race token.
	if (g_config.trapDuration != 0 &&
	    NativeConfig_TrapDurationMs() != g_config.trapDuration * 1000)
		g_config.trapDuration = 15;
#endif
}

// Look up the entry table row that owns a section/key pair (i.e. one this build
// knows about). Returns false for sections/keys outside the current build's
// table -- those are carried through verbatim on save.
static bool FindConfigEntry(const char *section, const char *key, int *outIndex)
{
	for (int i = 0; i < g_numConfigEntries; i++)
	{
		if (strcmp(section, g_configEntries[i].section) == 0 &&
		    strcmp(key, g_configEntries[i].key) == 0)
		{
			if (outIndex)
				*outIndex = i;
			return true;
		}
	}
	return false;
}

static void WriteEntryLine(FILE *f, const ConfigEntry *e)
{
	if (e->type == CFG_BOOL)
		fprintf(f, "%s = %s\n", e->key, *(bool *)e->valuePtr ? "true" : "false");
	else if (e->type == CFG_STRING)
		fprintf(f, "%s = %s\n", e->key, (const char *)e->valuePtr);
	else
		fprintf(f, "%s = %d\n", e->key, *(int *)e->valuePtr);
}

static bool NativeConfig_FinishWrite(FILE *file, bool durable)
{
	bool ok = !ferror(file);
#ifdef CTR_AP_LAP_UPLOAD
	if (ok && durable)
		ok = NativeFs_FlushToDisk(file);
#else
	(void)durable;
#endif
	return fclose(file) == 0 && ok;
}

static bool NativeConfig_WriteIni(FILE *replacement)
{
	// Read the existing file first (before truncating it): NativeConfig_Save must
	// carry through any section or key this build's entry table does not own.
	// Otherwise saving from a build with a smaller table -- e.g. the vanilla build,
	// which has no [Connection]/[Archipelago] rows -- would silently drop the AP
	// build's sections. Owned keys are rewritten in place with their current value;
	// everything else (unknown sections/keys, comments, blank lines) is preserved.
	char *existing = NULL;
	FILE *rf = fopen("config.ini", "r");
	if (rf)
	{
		fseek(rf, 0, SEEK_END);
		long len = ftell(rf);
		fseek(rf, 0, SEEK_SET);
		if (len > 0)
		{
			existing = (char *)malloc((size_t)len + 1);
			if (existing)
			{
				size_t got = fread(existing, 1, (size_t)len, rf);
				existing[got] = '\0';
			}
		}
		fclose(rf);
	}

	FILE *f = replacement ? replacement : fopen("config.ini", "w");
	if (!f)
	{
		free(existing);
		return false;
	}

	// Writing the file marks config.ini as authoritative from here on, so the AP
	// layer's config.ini-over-ap-config.txt precedence takes effect immediately.
	if (!replacement)
		g_configIniPresent = true;

	if (!existing)
	{
		// No prior file (or empty): write the entry table straight out.
		const char *lastSection = NULL;
		for (int i = 0; i < g_numConfigEntries; i++)
		{
			const ConfigEntry *e = &g_configEntries[i];
			if (lastSection == NULL || strcmp(e->section, lastSection) != 0)
			{
				if (lastSection != NULL)
					fprintf(f, "\n");
				fprintf(f, "[%s]\n", e->section);
				lastSection = e->section;
			}
			WriteEntryLine(f, e);
		}
		return NativeConfig_FinishWrite(f, replacement != NULL);
	}

	bool written[sizeof g_configEntries / sizeof g_configEntries[0]] = {false};

	char section[64] = "";
	char *cursor = existing;
	while (*cursor)
	{
		char *nl = strchr(cursor, '\n');
		size_t lineLen = nl ? (size_t)(nl - cursor) : strlen(cursor);

		char raw[256];
		size_t copyLen = lineLen < sizeof(raw) - 1 ? lineLen : sizeof(raw) - 1;
		memcpy(raw, cursor, copyLen);
		raw[copyLen] = '\0';
		if (copyLen > 0 && raw[copyLen - 1] == '\r') // tolerate CRLF
			raw[copyLen - 1] = '\0';

		char parse[256];
		strncpy(parse, raw, sizeof(parse) - 1);
		parse[sizeof(parse) - 1] = '\0';
		char *p = trimWhitespace(parse);

		if (*p == '[')
		{
			char *end = strchr(p + 1, ']');
			if (end)
			{
				*end = '\0';
				strncpy(section, p + 1, sizeof(section) - 1);
				section[sizeof(section) - 1] = '\0';
			}
			fprintf(f, "%s\n", raw); // section header, preserved verbatim
		}
		else if (*p == '\0' || *p == ';' || *p == '#')
		{
			fprintf(f, "%s\n", raw); // blank line or comment, preserved
		}
		else
		{
			char *eq = strchr(p, '=');
			if (eq)
			{
				*eq = '\0';
				char *key = trimWhitespace(p);
				int idx = -1;
				if (FindConfigEntry(section, key, &idx))
				{
					WriteEntryLine(f, &g_configEntries[idx]); // owned: current value
					written[idx] = true;
				}
				else
				{
					fprintf(f, "%s\n", raw); // unknown key, preserved
				}
			}
			else
			{
				fprintf(f, "%s\n", raw); // not a key=value line, preserved
			}
		}

		if (!nl)
			break;
		cursor = nl + 1;
	}

	free(existing);

	// Append any owned entries that were not already present in the file (e.g. an
	// option added to the table since the config was last written). A section that
	// already appeared but is missing a key gets a repeated header here; the loader
	// resolves keys against the most recent header, so this stays correct.
	const char *lastSection = NULL;
	for (int i = 0; i < g_numConfigEntries; i++)
	{
		if (written[i])
			continue;
		const ConfigEntry *e = &g_configEntries[i];
		if (lastSection == NULL || strcmp(e->section, lastSection) != 0)
		{
			fprintf(f, "\n[%s]\n", e->section);
			lastSection = e->section;
		}
		WriteEntryLine(f, e);
	}

	return NativeConfig_FinishWrite(f, replacement != NULL);
}

#ifdef CTR_AP_LAP_UPLOAD
static bool NativeConfig_RefreshUploadKey(void)
{
	FILE *file = fopen("config.ini", "r");
	if (!file && errno != ENOENT)
		return false;
	g_lapUploadKey[0] = '\0';
	if (!file)
		return true;
	int entry;
	if (FindConfigEntry("Lap Upload", "lap_upload_key", &entry))
		NativeConfig_ReadEntries(file, &g_configEntries[entry], 1);
	const bool ok = !ferror(file);
	fclose(file);
	return ok;
}

// A key already submitted to the service must survive a failed config write.
static bool NativeConfig_WriteUploadIni(void)
{
	char path[72];
	FILE *file = NULL;
	const unsigned long long stamp = (unsigned long long)SDL_GetTicksNS();
	for (int attempt = 0; !file && attempt < 8; attempt++)
	{
		snprintf(path, sizeof path, "config.ini.lap-upload-%llx-%d.tmp", stamp, attempt);
		file = NativeFs_CreateExclusive(path);
	}
	if (!file)
		return false;
#ifndef _WIN32
	if (fchmod(fileno(file), S_IRUSR | S_IWUSR) != 0)
	{
		fclose(file);
		NativeFs_Delete(path);
		return false;
	}
#endif
	if (!NativeConfig_WriteIni(file) || !NativeFs_Replace(path, "config.ini"))
	{
		NativeFs_Delete(path);
		return false;
	}
	NativeFs_FlushDirectory(".");
	g_configIniPresent = true;
	return true;
}
#endif

void NativeConfig_Save(void)
{
#ifdef CTR_AP_LAP_UPLOAD
	NativeFsLock *lock = NativeFs_TryLockFile("lap-upload-config.lock");
	if (!lock)
		return;
	if (NativeConfig_RefreshUploadKey())
	{
		if (g_lapUploadKey[0])
			NativeConfig_WriteUploadIni();
		else
			NativeConfig_WriteIni(NULL);
	}
	NativeFs_UnlockFile(lock);
#else
	NativeConfig_WriteIni(NULL);
#endif
}

#ifdef CTR_AP_LAP_UPLOAD
const char *NativeConfig_LapUploadKey(void)
{
	return g_lapUploadKey;
}

bool NativeConfig_SetLapUploadKey(const char key[65])
{
	NativeFsLock *lock = NativeFs_TryLockFile("lap-upload-config.lock");
	if (!lock)
		return false;
	bool ok = NativeConfig_RefreshUploadKey();
	if (ok && !g_lapUploadKey[0])
	{
		memcpy(g_lapUploadKey, key, 65);
		g_lapUploadKey[65] = '\0';
		ok = NativeConfig_WriteUploadIni();
		if (!ok)
			g_lapUploadKey[0] = '\0';
	}
	NativeFs_UnlockFile(lock);
	return ok;
}
#endif
