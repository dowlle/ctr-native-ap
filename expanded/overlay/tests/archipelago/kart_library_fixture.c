// The portal fixture has no asset directory. Supply the prepared metadata
// queries used by Expanded's real family and selection helpers.
#include <platform/custom-characters/native_character_library.h>

static struct NativeCharacterMetadata s_apSkins[5];
static size_t s_apSkinCount;
static int (*s_apBaseID)(const char *);

void NativeCharacterLibrary_PrepareActive(int (*baseID)(const char *))
{
	s_apBaseID = baseID;
}

const struct NativeCharacterMetadata *NativeCharacterLibrary_Find(const char *id)
{
	for (size_t i = 0; i < s_apSkinCount; ++i)
	{
		if (!strcmp(id, s_apSkins[i].identity)) { return &s_apSkins[i]; }
	}
	return NULL;
}

size_t NativeCharacterLibrary_IndexOf(const struct NativeCharacterMetadata *entry)
{
	for (size_t i = 0; i < s_apSkinCount; ++i) { if (entry == &s_apSkins[i]) { return i; } }
	return SIZE_MAX;
}

size_t NativeCharacterLibrary_ActiveCount(void)
{
	size_t count = 0;
	for (size_t i = 0; i < s_apSkinCount; ++i) { if (s_apSkins[i].active) { count++; } }
	return count;
}

const struct NativeCharacterMetadata *NativeCharacterLibrary_GetActive(size_t index)
{
	for (size_t i = 0; i < s_apSkinCount; ++i)
	{
		if (s_apSkins[i].active && !index--) { return &s_apSkins[i]; }
	}
	return NULL;
}

bool NativeCharacterLibrary_SkinParent(const struct NativeCharacterMetadata *entry, int *retail,
                                       const struct NativeCharacterMetadata **custom)
{
	*retail = -1;
	*custom = NULL;
	if (!entry || !entry->active || !entry->skinOf[0] || !s_apBaseID) { return false; }
	*custom = NativeCharacterLibrary_Find(entry->skinOf);
	if (*custom) { return (*custom)->active && !(*custom)->skinOf[0]; }
	*retail = s_apBaseID(entry->skinOf);
	return *retail >= 0;
}

const char *NativeCharacterLibrary_ModelPath(const struct NativeCharacterMetadata *entry, int detail)
{
	return entry->models[detail][0] ? entry->models[detail] : NULL;
}
