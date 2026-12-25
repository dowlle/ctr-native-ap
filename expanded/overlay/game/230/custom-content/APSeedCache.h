#pragma once

#include <platform/archipelago_card.h>
#include <platform/native_ini.h>
#include <platform/native_memcard.h>
#include "APSeedRequirements.h"

// A disposable, room-bound display snapshot. It never grants admission,
// changes an AP profile or selects a file to load.
static bool APSeedCache_Path(int slot, char path[AP_CARD_PATH], bool create)
{
	if (!APCard_Active() || (unsigned)slot >= MEMCARD_ADV_PROFILE_COUNT) { return false; }
	char device[48];
	snprintf(device, sizeof device, "bu00:ap-seed-%d", slot + 1);
	return NativeMemcard_BuildPathFromDeviceName(path, AP_CARD_PATH, device, create) != 0;
}

static bool APSeedCache_Valid(const struct APSeedRequirement *r)
{
	if (!r->room) { return false; }
	if (!r->levBytes && !r->vrmBytes)
		return !*r->title && !*r->author && !*r->revision && !*r->lev && !*r->vrm;
	const char *hex = "0123456789abcdefABCDEF";
	return r->levBytes && r->vrmBytes && strspn(r->lev, hex) == 64 && strspn(r->vrm, hex) == 64 &&
	       NativeIni_ValidText(r->title, sizeof r->title, false) &&
	       NativeIni_ValidText(r->author, sizeof r->author, true) &&
	       NativeIni_ValidText(r->revision, sizeof r->revision, true);
}

static bool APSeedCache_Write(FILE *file, const void *context)
{
	const struct APSeedRequirement *r = context;
	return fprintf(file, "AP040S2 %016llx %08x %08x %x\n%s\n%s\n%s\n%s\n%s\n", r->room,
	               (unsigned)r->levBytes, (unsigned)r->vrmBytes, r->uses, r->lev, r->vrm, r->title, r->author, r->revision) > 0;
}

static bool APSeedCache_Store(int slot, const struct APSeedRequirement *r)
{
	char path[AP_CARD_PATH];
	return APSeedCache_Valid(r) && APSeedCache_Path(slot, path, true) && NativeIni_Save(path, APSeedCache_Write, r);
}

static void APSeedCache_Clear(int slot)
{
	char path[AP_CARD_PATH];
	if (APSeedCache_Path(slot, path, false)) { remove(path); }
}

static bool APSeedCache_Line(FILE *file, char *out, size_t capacity)
{
	for (size_t i = 0; i < capacity; ++i)
	{
		int c = fgetc(file);
		if (c == '\n') { out[i] = 0; return true; }
		if (c < 32 || c == 127) { return false; }
		out[i] = (char)c;
	}
	return false;
}

static bool APSeedCache_Load(int slot, unsigned long long room, struct APSeedRequirement *out)
{
	char path[AP_CARD_PATH], header[48], extra;
	if (!room || !APSeedCache_Path(slot, path, false)) { return false; }
	FILE *file = fopen(path, "rb");
	if (!file) { return false; }
	struct APSeedRequirement r = {0};
	unsigned lev, vrm;
	bool valid = APSeedCache_Line(file, header, sizeof header) &&
	             (sscanf(header, "AP040S2 %16llx %8x %8x %8x%c", &r.room, &lev, &vrm, &r.uses, &extra) == 4 ||
	              sscanf(header, "AP040S1 %16llx %8x %8x%c", &r.room, &lev, &vrm, &extra) == 3) && r.room == room &&
	             APSeedCache_Line(file, r.lev, sizeof r.lev) && APSeedCache_Line(file, r.vrm, sizeof r.vrm) &&
	             APSeedCache_Line(file, r.title, sizeof r.title) && APSeedCache_Line(file, r.author, sizeof r.author) &&
	             APSeedCache_Line(file, r.revision, sizeof r.revision) && fgetc(file) == EOF && !ferror(file);
	fclose(file);
	if (!valid) { return false; }
	r.levBytes = lev;
	r.vrmBytes = vrm;
	if (!APSeedCache_Valid(&r)) { return false; }
	*out = r;
	return true;
}
