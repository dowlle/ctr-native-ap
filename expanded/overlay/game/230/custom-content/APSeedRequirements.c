#include "APSeedRequirements.h"
#include "APTrackUses.h"

#include <ap_expanded_venue.h>
#include <../include/platform/native_sha256.h>
#include <../include/platform/native_track_sources.h>
#include <platform/custom-tracks/native_track_library.h>
#include <stdio.h>
#include <string.h>

// The transport calls its venue verifier only after checking room identity.
// A missing track immediately tears down the parsed plan, so copy its edition
// here. Never keep a pointer into slot_data or infer a match from the title.
static struct APSeedRequirement s_pending[AP_XVENUE_SOURCES];
static int s_pendingCount;

void APSeedRequirements_Reset(void)
{
	s_pendingCount = 0;
}

void APSeedRequirements_Capture(const int *sources, int count)
{
	APSeedRequirements_Reset();
	if (!sources || count < 1 || count > AP_XVENUE_SOURCES) { return; }
	int courses = 0;
	for (int i = 0; i < count; ++i)
	{
		const int source = sources[i];
		ap_xvenue_pin pin;
		if (source < 0 || source >= AP_XVENUE_SOURCES || (i && source <= sources[i - 1]) ||
		    !ap_xvenue_pin_of(source, &pin) || !pin.room_identity || (i && pin.room_identity != s_pending[0].room)) { return; }
		if (!i || source / 2 != sources[i - 1] / 2) { ++courses; }
		struct APSeedRequirement *r = &s_pending[i];
		*r = (struct APSeedRequirement){.room = pin.room_identity, .uses = ap_xvenue_file_uses(source),
		                                .levBytes = pin.lev_bytes, .vrmBytes = pin.vrm_bytes,
		                                .course = courses, .index = i, .count = count, .relic = source % 2 != 0};
		memcpy(r->lev, pin.lev_sha256, sizeof r->lev);
		memcpy(r->vrm, pin.vrm_sha256, sizeof r->vrm);
		snprintf(r->title, sizeof r->title, "%s", ap_xvenue_title(ap_xvenue_source(source / 2, 0)));
		if (source >= AP_XVENUE_CORTEX) { continue; }
		const ctr_content_package *p = ap_content_plan_package(source / 2);
		if (!p) { return; }
		if (!r->title[strspn(r->title, " ")]) { snprintf(r->title, sizeof r->title, "%s", p->content_id); }
		snprintf(r->author, sizeof r->author, "%.*s", (int)sizeof r->author - 1, p->author);
		if (!r->author[strspn(r->author, " ")]) { r->author[0] = 0; }
		const char *revision = r->relic ? p->relic_revision : p->revision;
		snprintf(r->revision, sizeof r->revision, "%.*s", (int)sizeof r->revision - 1, revision);
	}
	for (int i = 0; i < count; ++i) { s_pending[i].courses = courses; }
	s_pendingCount = count;
}

bool APSeedRequirements_Read(int index, struct APSeedRequirement *out)
{
	if (index < 0 || index >= s_pendingCount) { return false; }
	*out = s_pending[index];
	return true;
}

// Hash only like-sized files on explicit inspection, with bounded memory.
// The normal admission verifier still checks both files, structure and modes.
static bool APSeedFileMatches(const char *path, uint32_t bytes, const char hash[65])
{
	if (!path || !bytes) { return false; }
	FILE *file = fopen(path, "rb");
	if (!file) { return false; }
	bool ok = !fseek(file, 0, SEEK_END) && ftell(file) == (long)bytes && !fseek(file, 0, SEEK_SET);
	struct NativeSha256Ctx ctx;
	NativeSha256_Init(&ctx);
	unsigned char buffer[8192];
	while (ok && bytes)
	{
		size_t n = bytes < sizeof buffer ? bytes : sizeof buffer;
		ok = fread(buffer, 1, n, file) == n;
		if (ok) { NativeSha256_Update(&ctx, buffer, n); }
		bytes -= (uint32_t)n;
	}
	ok = ok && fgetc(file) == EOF && !ferror(file);
	fclose(file);
	if (!ok) { return false; }
	unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
	char actual[NATIVE_SHA256_HEX_BYTES];
	NativeSha256_Final(&ctx, digest);
	NativeSha256_ToHex(digest, actual);
	return NativeSha256_HexEquals(hash, actual);
}

// The other file set of a split track shares its title, and is not a wrong edition.
static bool APSeedIsOtherHalf(const struct APSeedRequirement *seed, const struct NativeTrackMetadata *track)
{
	for (int i = 0; i < s_pendingCount; ++i)
	{
		const struct APSeedRequirement *r = &s_pending[i];
		if (r->room == seed->room && r->course == seed->course && r->relic != seed->relic &&
		    APSeedFileMatches(track->levPath, r->levBytes, r->lev) &&
		    APSeedFileMatches(track->vrmPath, r->vrmBytes, r->vrm)) { return true; }
	}
	return false;
}

enum APSeedMatch APSeedRequirements_Check(const struct APSeedRequirement *seed, bool enable, char source[128])
{
	// Offline source hints come from the compiled catalogue, never a room URL.
	struct TrackSource known;
	if (TrackSources_Find(seed->lev, seed->vrm, &known) && known.kind == TRACK_SOURCE_SAPHI && known.saphiTrack > 0)
		snprintf(source, 128, "PROJECT SAPHI  #%d", known.saphiTrack);
	else if (TrackSources_FindKind(seed->lev, seed->vrm, TRACK_SOURCE_PATCH, &known))
		snprintf(source, 128, "%s  SLOT %d", known.patchFile, known.slot);
	else
		snprintf(source, 128, "LOCAL TRACK FOLDER");

	const struct NativeTrackRegistry *registry = NativeTrackLibrary_Current();
	const size_t count = registry ? NativeTrackRegistry_Count(registry) : 0;
	const struct NativeTrackMetadata *disabled = NULL;
	enum APSeedMatch result = AP_SEED_MISSING;
	for (size_t i = 0; i < count; ++i)
	{
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(registry, NATIVE_TRACK_CUSTOM_ID_BASE + (int)i);
		if (!track) { continue; }
		if (result == AP_SEED_MISSING && track->title && !strcmp(track->title, seed->title) &&
		    !APSeedIsOtherHalf(seed, track)) { result = AP_SEED_EDITION; }
		if (!APSeedFileMatches(track->levPath, seed->levBytes, seed->lev) ||
		    !APSeedFileMatches(track->vrmPath, seed->vrmBytes, seed->vrm)) { continue; }
		// A live room can supply all required time crates. Only legacy snapshots lack a usage declaration.
		if ((seed->count || seed->uses) ? !APTrackUses_Allowed(track, seed->uses)
		               : !APTrackUses_Allowed(track, AP_XVENUE_RACE) && !APTrackUses_Allowed(track, AP_XVENUE_RELIC))
		{
			result = AP_SEED_NO_AI;
			continue;
		}
		if (NativeTrackLibrary_IsEnabled(track)) { return AP_SEED_INSTALLED; }
		if (!disabled) { disabled = track; }
	}
	if (!disabled) { return result; }
	if (!enable) { return AP_SEED_DISABLED; }
	return NativeTrackLibrary_SetEnabled(disabled, 1) && NativeTrackLibrary_IsEnabled(disabled)
	           ? AP_SEED_INSTALLED : AP_SEED_ENABLE_FAILED;
}
