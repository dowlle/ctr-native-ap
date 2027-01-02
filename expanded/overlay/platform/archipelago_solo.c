#include <common.h>
#include <platform/archipelago_solo.h>
#include <platform/custom-tracks/native_track_library.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include <ap_solo.h>
#include <ap_solo_expanded.h>
#include <ap_save_room.h>
#include <ap_net.h>
#include <stdio.h>
#include <string.h>

#define SOLO_SCHEME "solo:"
enum { SOLO_RESTARTS = 3 };

static struct
{
	char room[20], player[AP_CARD_PLAYER];
	struct ArchipelagoSoloEndpoint endpoint;
	bool asked, ready, bound;
	int restarts;
} s_solo;

bool ArchipelagoSolo_IsRoom(const char *address)
{
	return !strncmp(address, SOLO_SCHEME, sizeof(SOLO_SCHEME) - 1);
}

void ArchipelagoSolo_Address(char address[AP_CARD_ADDRESS], const char *room)
{
	snprintf(address, AP_CARD_ADDRESS, SOLO_SCHEME "%s", room);
}

int ArchipelagoSolo_FindSlot(const char *room, const char *player)
{
	char address[AP_CARD_ADDRESS];
	ArchipelagoSolo_Address(address, room);
	for (int slot = 0; slot < MEMCARD_ADV_PROFILE_COUNT; slot++)
	{
		struct APProfile p;
		if (APCard_Read(slot, &p) == AP_PROFILE_SAVED && !strcmp(p.address, address) && (!player || !strcmp(p.player, player))) { return slot; }
	}
	return -1;
}

int ArchipelagoSolo_UnreadableSlot(void)
{
	for (int slot = 0; slot < MEMCARD_ADV_PROFILE_COUNT; slot++)
	{
		struct APProfile p;
		if (APCard_Read(slot, &p) == AP_PROFILE_INVALID) { return slot; }
	}
	return -1;
}

int AP_SaveRoom_FindSolo(const char *room, const char *player)
{
	// Asked for any player before a room is deleted. A slot that cannot be read may still play it.
	const int unreadable = player ? -1 : ArchipelagoSolo_UnreadableSlot();
	if (unreadable >= 0) { return unreadable; }
	return ArchipelagoSolo_FindSlot(room, player);
}

int AP_Solo_HostTracks(struct APSoloHostTrack *rows, int max)
{
	const struct NativeTrackRegistry *registry = NativeTrackLibrary_Current();
	const int installed = registry ? (int)NativeTrackRegistry_Count(registry) : 0;
	int count = 0;
	for (int i = 0; i < installed && (!rows || count < max); i++)
	{
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE + i);
		if (!track || !track->levPath || !track->vrmPath || !NativeTrackLibrary_IsEnabled(track)) { continue; }
		if (rows)
		{
			struct APSoloHostTrack *row = &rows[count];
			memset(row, 0, sizeof(*row));
			if (snprintf(row->lev, sizeof(row->lev), "%s", track->levPath) >= (int)sizeof(row->lev) ||
			    snprintf(row->vrm, sizeof(row->vrm), "%s", track->vrmPath) >= (int)sizeof(row->vrm)) { continue; }
			snprintf(row->title, sizeof(row->title), "%s", track->title ? track->title : track->identity);
			snprintf(row->author, sizeof(row->author), "%s", track->author ? track->author : "");
			row->modes = (NativeTrackLibrary_AllowsDetectedMode(track, NATIVE_TRACK_DETECTED_ARCADE) ? AP_SOLO_HOST_ARCADE : 0) |
			             (NativeTrackLibrary_AllowsDetectedMode(track, NATIVE_TRACK_DETECTED_CTR) ? AP_SOLO_HOST_LETTERS : 0) |
			             (NativeTrackLibrary_AllowsDetectedMode(track, NATIVE_TRACK_DETECTED_RELIC) ? AP_SOLO_HOST_RELIC : 0);
			for (int tier = 0; tier < 3; tier++) { row->relic[tier] = NativeTrackLibrary_RelicTargetTime(track, tier); }
		}
		count++;
	}
	return count;
}

// ap_solo.cpp dials here once the server answers. The first time the menu
// connects. After a restart the slot is still open and only its line is renewed.
void AP_Net_Reconnect(const char *uri, const char *player, const char *password)
{
	snprintf(s_solo.endpoint.uri, sizeof(s_solo.endpoint.uri), "%s", uri);
	snprintf(s_solo.endpoint.player, sizeof(s_solo.endpoint.player), "%s", player);
	snprintf(s_solo.endpoint.password, sizeof(s_solo.endpoint.password), "%s", password);
	s_solo.ready = true;
	if (s_solo.bound) { ArchipelagoSession_Redial(uri, player, password); }
}

// Only the line. The menu or the main loop closes the slot itself.
void AP_Net_Shutdown(void)
{
	ap_net_shutdown();
}

enum ArchipelagoSoloState ArchipelagoSolo_Start(const struct APProfile *profile, const char *password, struct ArchipelagoSoloEndpoint *endpoint)
{
	if (!s_solo.asked)
	{
		// The server of the room played before this one saves first.
		if (AP_Solo_SessionActive()) { return AP_SOLO_HOST_STARTING; }
		memset(&s_solo, 0, sizeof(s_solo));
		snprintf(s_solo.room, sizeof(s_solo.room), "%s", profile->address + sizeof(SOLO_SCHEME) - 1);
		snprintf(s_solo.player, sizeof(s_solo.player), "%s", profile->player);
		if (ap_net_dial_blocked() || !AP_Solo_SetPassword(password) || !AP_Solo_SessionStartPlayer(s_solo.room, s_solo.player)) { return AP_SOLO_HOST_FAILED; }
		s_solo.asked = true;
	}
	if (AP_Solo_SessionState() == AP_SOLO_SESSION_FAILED || AP_Solo_SessionState() == AP_SOLO_SESSION_NONE) { return AP_SOLO_HOST_FAILED; }
	if (!s_solo.ready) { return AP_SOLO_HOST_STARTING; }
	s_solo.bound = true;
	*endpoint = s_solo.endpoint;
	return AP_SOLO_HOST_READY;
}

const char *ArchipelagoSolo_Error(void)
{
	const char *problem = AP_Solo_RuntimeProblem();
	if (problem) { return problem; }
	return *AP_Solo_SessionError() ? AP_Solo_SessionError() : "This solo room could not be started.";
}

int ArchipelagoSolo_Port(void)
{
	return s_solo.bound ? AP_Solo_LivePort() : 0;
}

void ArchipelagoSolo_Leave(void)
{
	memset(&s_solo, 0, sizeof(s_solo));
	AP_Solo_BeforeReconnect();
}

void ArchipelagoSolo_Frame(void)
{
	AP_Solo_Tick();
	if (!s_solo.bound) { return; }
	ArchipelagoSession_ServerDown(AP_Solo_SessionState() == AP_SOLO_SESSION_FAILED && s_solo.restarts >= SOLO_RESTARTS);
	if (AP_Solo_SessionState() == AP_SOLO_SESSION_LIVE) { s_solo.restarts = 0; }
	// A server that died under a running game comes back by itself. Checks made
	// meanwhile wait in the room's journal.
	else if (AP_Solo_SessionState() == AP_SOLO_SESSION_FAILED && s_solo.restarts < SOLO_RESTARTS)
	{
		s_solo.restarts++;
		AP_Solo_SessionStartPlayer(s_solo.room, s_solo.player);
	}
}

void ArchipelagoSolo_Shutdown(void)
{
	memset(&s_solo, 0, sizeof(s_solo));
	AP_Solo_Shutdown();
}
