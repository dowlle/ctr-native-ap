#include "ArchipelagoVenue.h"
#include <game/230/custom-content/APTrackUses.h>

#include <platform/custom-tracks/native_track_library.h>
#include <platform/native_external_file.h>
#include <ap_expanded_venue.h>

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { AP_VENUE_NONE = -1, AP_VENUE_ERROR_BYTES = 256 };

// Each source's level + 1 while its files are verified for the bound room.
static struct
{
	int levels[AP_XVENUE_SOURCES];
	int songLevels[AP_XVENUE_SOURCES / 2]; // main level + 1 per main/Relic pair
	uint64_t epoch, room;
	int missing[AP_XVENUE_SOURCES], missingCount;
	char error[AP_VENUE_ERROR_BYTES];
} s_venue;

void ArchipelagoVenue_Reset(void)
{
	memset(&s_venue, 0, sizeof(s_venue));
}

static size_t FileSize(const char *path)
{
	struct NativeExternalFile *file = path ? NativeExternalFile_Open(path) : NULL;
	const size_t size = file ? NativeExternalFile_Size(file) : 0;
	NativeExternalFile_Close(file);
	return size;
}

struct InstalledSize { size_t lev, vrm; };

static int FindInstalled(const struct NativeTrackRegistry *registry, const struct InstalledSize *sizes, size_t count, const ap_xvenue_pin *pin, unsigned uses,
                         char *reason, size_t reasonSize)
{
	for (size_t i = 0; i < count; i++)
	{
		const int level = NATIVE_TRACK_CUSTOM_ID_BASE + (int)i;
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(registry, level);
		if (track == NULL || sizes[i].lev != pin->lev_bytes || sizes[i].vrm != pin->vrm_bytes || !NativeTrackLibrary_IsEnabled(track)) { continue; }
		// Copies of the same edition are interchangeable: the first one wins.
		if (!ap_xvenue_check_files(pin, track->levPath, track->vrmPath, reason, reasonSize)) { continue; }
		if (APTrackUses_Allowed(track, uses)) { return level; }
		snprintf(reason, reasonSize, "could not be verified for its races");
	}
	return AP_VENUE_NONE;
}

static void Missing(int source, const char *reason)
{
	// Resolve visits each source once, with a course's two file sets adjacent.
	s_venue.missing[s_venue.missingCount++] = source;
	if (s_venue.missingCount == 1)
	{
		snprintf(s_venue.error, sizeof(s_venue.error), "%.60s%s%s.", ap_xvenue_title(source), *reason ? ": " : " is not installed", reason);
	}
}

bool ArchipelagoVenue_Resolve(const struct NativeTrackRegistry *registry)
{
	ArchipelagoVenue_Reset();
	if (!ap_xvenue_plan_supported(s_venue.error, sizeof(s_venue.error))) { return false; }
	const size_t count = registry != NULL ? NativeTrackRegistry_Count(registry) : 0;
	struct InstalledSize *sizes = calloc(count + 1, sizeof(*sizes));
	if (!sizes)
	{
		snprintf(s_venue.error, sizeof(s_venue.error), "Not enough memory to check the custom tracks.");
		return false;
	}
	for (size_t i = 0; i < count; i++)
	{
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE + (int)i);
		if (track) { sizes[i] = (struct InstalledSize){FileSize(track->levPath), FileSize(track->vrmPath)}; }
	}
	for (int source = 0; source < AP_XVENUE_SOURCES; source++)
	{
		const unsigned uses = ap_xvenue_uses(source);
		ap_xvenue_pin pin;
		if (!uses || !ap_xvenue_pin_of(source, &pin)) { continue; }
		s_venue.epoch = pin.plan_epoch;
		s_venue.room = pin.room_identity;
		char reason[AP_VENUE_ERROR_BYTES - 64] = "";
		s_venue.levels[source] = FindInstalled(registry, sizes, count, &pin, ap_xvenue_file_uses(source), reason, sizeof(reason)) + 1;
		if (!s_venue.levels[source]) { Missing(source, reason); }
	}
	// Each package and Cortex Vortex use adjacent main and Relic sources.
	// Looking up a song must never require the main track or open it for racing.
	for (int main = 0; main < AP_XVENUE_SOURCES; main += 2)
	{
		const int relic = s_venue.levels[main + 1];
		if (!relic) { continue; }
		int song = s_venue.levels[main];
		ap_xvenue_pin pin;
		if (!song && ap_xvenue_pin_of(main, &pin))
		{
			char reason[AP_VENUE_ERROR_BYTES - 64] = "";
			song = FindInstalled(registry, sizes, count, &pin, 0, reason, sizeof(reason)) + 1;
		}
		if (song != relic) { s_venue.songLevels[main / 2] = song; }
	}
	free(sizes);
	if (s_venue.missingCount > 1)
	{
		const size_t used = strlen(s_venue.error);
		snprintf(s_venue.error + used, sizeof(s_venue.error) - used, " %d more missing.", s_venue.missingCount - 1);
	}
	return s_venue.missingCount == 0;
}

const int *ArchipelagoVenue_Missing(int *count)
{
	*count = s_venue.missingCount;
	return s_venue.missing;
}

int ArchipelagoVenue_Level(int source)
{
	return source >= 0 && source < AP_XVENUE_SOURCES && ap_content_plan_active() && s_venue.epoch == ap_content_plan_epoch() &&
	       s_venue.room == ap_content_plan_room_identity() ? s_venue.levels[source] - 1 : AP_VENUE_NONE;
}

int ArchipelagoVenue_FallbackMusic(int level, bool oxideFinal)
{
	for (int source = 0; source < AP_XVENUE_SOURCES && level >= NATIVE_TRACK_CUSTOM_ID_BASE; source++)
	{
		if (level == ArchipelagoVenue_Level(source)) { return ap_xvenue_fallback_music(source, oxideFinal); }
	}
	return AP_VENUE_NONE;
}

int ArchipelagoVenue_OfflineMusic(const char *identity)
{
	return ap_xvenue_offline_music(identity);
}

int ArchipelagoVenue_PairedSong(int level)
{
	for (int relic = 1; relic < AP_XVENUE_SOURCES && level >= NATIVE_TRACK_CUSTOM_ID_BASE; relic += 2)
	{
		if (level == ArchipelagoVenue_Level(relic)) { return s_venue.songLevels[relic / 2] - 1; }
	}
	return AP_VENUE_NONE;
}

const char *ArchipelagoVenue_Error(void)
{
	return s_venue.error;
}

bool ArchipelagoVenue_LoadAllowed(int level, bool vram, const void *data, size_t size)
{
	for (int source = 0; source < AP_XVENUE_SOURCES && level >= NATIVE_TRACK_CUSTOM_ID_BASE; source++)
	{
		ap_xvenue_pin pin;
		if (level == ArchipelagoVenue_Level(source) && ap_xvenue_pin_of(source, &pin) &&
		    ap_xvenue_check_bytes(&pin, vram ? AP_XVENUE_VRM : AP_XVENUE_LEV, data, size)) { return true; }
	}
	return false;
}
