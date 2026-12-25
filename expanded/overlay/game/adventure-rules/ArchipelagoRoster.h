#pragma once

#include <character_reference.h>
#include <platform/custom-characters/native_character_library.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// In-memory roster, not a wire format. Retail rows retain engine IDs 0..15
// (not AP item offsets). Additional parents follow in immutable room order.
// Neither library indices nor family indices are stable across library scans.
enum { AP_ROSTER_RETAIL = 16 };

struct APRosterParent
{
	char identity[NATIVE_CHARACTER_TEXT_BYTES];
	int fallback; // retail presentation when this character is unavailable
};

struct APRoster
{
	const struct APRosterParent *parents;
	int count;
	int (*baseID)(const char *name);
};

enum APRosterArt
{
	AP_ROSTER_RETAIL_ART,
	AP_ROSTER_FALLBACK,
	AP_ROSTER_CUSTOM,
	AP_ROSTER_SKIN,
};

struct APRosterChoice
{
	int racer; // sole key for unlocks, progression and room logic
	enum APRosterArt art;
	int baseID; // presentation only, including for skins built on another base
	char identity[NATIVE_CHARACTER_TEXT_BYTES];
};

static inline int APRoster_CompareParents(const void *left, const void *right)
{
	return strcmp(*(const char *const *)left, *(const char *const *)right);
}

// Bind once per room, before filtering the list for drivers or opponents.
// The room owns the parent array until unbound. Pass CustomCharacter_GetBaseID
// as baseID. Failed validation leaves no usable rows from the previous room.
static inline bool APRoster_Bind(struct APRoster *out, const struct APRosterParent *parents, size_t count,
                                 int (*baseID)(const char *))
{
	*out = (struct APRoster){0};
	// Expanded's menu cursor is signed 16-bit. No grid-size limit here.
	if (!baseID || (count && !parents) || count > INT16_MAX + 1u - AP_ROSTER_RETAIL) { return false; }
	const char **ids = count ? malloc(count * sizeof(*ids)) : NULL;
	if (count && !ids) { return false; }
	bool valid = true;
	for (size_t i = 0; i < count; ++i)
	{
		const struct APRosterParent *row = &parents[i];
		ids[i] = row->identity;
		// NativeCharacterLibrary_ResolveSkin prioritises a custom identity
		// over a retail name. Reject such ambiguous room parents up front.
		if (!ids[i][0] || !memchr(ids[i], 0, sizeof(row->identity)) || baseID(ids[i]) >= 0 ||
		    row->fallback < 0 || row->fallback >= AP_ROSTER_RETAIL)
		{
			valid = false;
			break;
		}
	}
	if (valid && count > 1)
	{
		qsort(ids, count, sizeof(*ids), APRoster_CompareParents);
		for (size_t i = 1; i < count; ++i)
		{
			if (strcmp(ids[i - 1], ids[i]) == 0) { valid = false; break; }
		}
	}
	free(ids);
	if (valid) { *out = (struct APRoster){parents, AP_ROSTER_RETAIL + (int)count, baseID}; }
	return valid;
}

// Resolve against the already prepared Expanded library. The caller passes
// only skins allowed by the room. No file I/O, activation or save changes.
// Re-resolve after library changes. No library pointer escapes this function.
static inline bool APRoster_Resolve(const struct APRoster *roster, int racer, const char *skinIdentity,
                                    struct APRosterChoice *out)
{
	*out = (struct APRosterChoice){.racer = -1, .baseID = -1};
	if (racer < 0 || racer >= roster->count) { return false; }
	out->racer = racer;
	const struct NativeCharacterMetadata *parent = NULL;
	if (racer < AP_ROSTER_RETAIL)
	{
		out->baseID = racer;
		out->art = AP_ROSTER_RETAIL_ART;
	}
	else
	{
		const struct APRosterParent *row = &roster->parents[racer - AP_ROSTER_RETAIL];
		out->baseID = row->fallback;
		out->art = AP_ROSTER_FALLBACK;
		parent = NativeCharacterLibrary_Find(row->identity);
		// Even an orphaned skin remains a skin in AP. Missing art must
		// never promote that skin or grant skins of the fallback racer.
		if (!parent || !parent->active || parent->skinOf[0] || roster->baseID(parent->base) != row->fallback)
		{
			return true;
		}
		out->art = AP_ROSTER_CUSTOM;
		strcpy(out->identity, parent->identity);
	}
	if (!skinIdentity || !skinIdentity[0]) { return true; }
	const struct NativeCharacterMetadata *skin = NativeCharacterLibrary_Find(skinIdentity);
	const struct NativeCharacterMetadata *custom;
	int retail;
	if (!skin || !skin->active || !NativeCharacterLibrary_SkinParent(skin, &retail, &custom) ||
	    custom != parent || (!custom && retail != racer)) { return true; }
	const int base = roster->baseID(skin->base);
	if (base < 0 || base >= AP_ROSTER_RETAIL) { return true; }
	out->art = AP_ROSTER_SKIN;
	out->baseID = base;
	strcpy(out->identity, skin->identity);
	return true;
}

// e.g. LOAD_GetCharacterIcon(APRoster_Reference(&choice)). The reference
// borrows the choice's copy, independent of any subsequent library scan.
static inline struct CharacterReference APRoster_Reference(const struct APRosterChoice *choice)
{
	return (struct CharacterReference){.baseID = choice->baseID, .identity = choice->identity[0] ? choice->identity : NULL};
}
