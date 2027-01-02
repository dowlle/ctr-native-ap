#pragma once

#include <stdbool.h>
#include <stddef.h>

struct NativeTrackRegistry;

// The room's custom tracks in Expanded's own track library, by their
// ap_expanded_venue.h source. Resolving hashes files, so do it once per bound
// plan, never while drawing a pad.
bool ArchipelagoVenue_Resolve(const struct NativeTrackRegistry *registry);
void ArchipelagoVenue_Reset(void);
// Missing sources in plan order, valid until reset or another resolve.
const int *ArchipelagoVenue_Missing(int *count);
// The library level of a source, or -1 when it has no verified track.
int ArchipelagoVenue_Level(int source);
// The original race track whose bank and song this level plays when it has no
// song of its own, or -1 when the room does not race it.
int ArchipelagoVenue_FallbackMusic(int level, bool oxideFinal);
// The same for a race outside a room, by the track's identity.
int ArchipelagoVenue_OfflineMusic(const char *identity);
// The verified main track for a separate Relic Race, or -1 without a pair.
int ArchipelagoVenue_PairedSong(int level);
// Why the last resolve refused, for the menu and the log.
const char *ArchipelagoVenue_Error(void);
// The last check, on the bytes the loader is about to consume. The files or the
// library may have changed since the resolve.
bool ArchipelagoVenue_LoadAllowed(int level, bool vram, const void *data, size_t size);
