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
// Why the last resolve refused, for the menu and the log.
const char *ArchipelagoVenue_Error(void);
// The last check, on the bytes the loader is about to consume. The files or the
// library may have changed since the resolve.
bool ArchipelagoVenue_LoadAllowed(int level, bool vram, const void *data, size_t size);
