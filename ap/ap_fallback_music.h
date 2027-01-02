#ifndef AP_FALLBACK_MUSIC_H
#define AP_FALLBACK_MUSIC_H
// The A6-47 pick, shared by the native client and the Expanded host.
// Freestanding: no engine types, no allocation, no IO.
#include <stdint.h>
#include <string.h>
#include "ap_track_key_aliases.hpp"

// The retail race level whose music a custom track without its own verified
// .sca plays. Coco Park 2025 uses the Coco Park theme. Otherwise the level
// is picked deterministically: FNV-1a over the seed's bytes and the
// track key, modulo the 18 retail race tracks (the same 32-bit FNV-1a as
// native_replay_scheduler.c). A seed race passes the room identity as seed and
// the content-plan track ID (ignoring its route prefix); an offline race passes
// 0 and the package pin.
// The pick is stable across retries and sessions of one room, and differs
// between tracks. Boss, menu and cutscene songs are never picked, because the
// candidates are exactly the 18 levels that have a race bank pair
// (data.levBank_FX/levBank_Song), and every such pair fits the SPU budget by
// construction: it is the combination retail itself loads on that level.
#define CTR_CUSTOM_MUSIC_FALLBACK_TRACKS 18

static inline int CustomMusic_IsCocoParkKey(const char *key)
{
	static const char cocoParkKey[] = "coco-park-2025";
	size_t keyLength = strcspn(key, "/");
	size_t i;

	if (keyLength == sizeof cocoParkKey - 1 && !memcmp(key, cocoParkKey, keyLength))
		return 1;
	for (i = 0; i < sizeof kTrackKeyAliases / sizeof kTrackKeyAliases[0]; i++)
	{
		const char *alias = kTrackKeyAliases[i][0];
		if (!strcmp(kTrackKeyAliases[i][1], cocoParkKey) &&
		    strlen(alias) == keyLength && !memcmp(key, alias, keyLength))
			return 1;
	}
	return 0;
}

static inline int CustomMusic_FallbackPick(uint64_t seed, const char *key)
{
	uint32_t h = 2166136261u;
	int i;
	if (key)
	{
		if (!strncmp(key, "package/", 8)) key += 8;
		else if (!strncmp(key, "custom/", 7)) key += 7;
		if (CustomMusic_IsCocoParkKey(key))
			return 14; // COCO_PARK in enum LevelID. This header also builds without engine types.
	}
	for (i = 0; i < 8; i++)
	{
		h ^= (unsigned char)(seed >> (8 * i));
		h *= 16777619u;
	}
	if (key)
		for (; *key; key++)
		{
			h ^= (unsigned char)*key;
			h *= 16777619u;
		}
	return (int)(h % CTR_CUSTOM_MUSIC_FALLBACK_TRACKS);
}

#endif
