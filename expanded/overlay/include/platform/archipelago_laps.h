#pragma once
#include <stdbool.h>
#include <stddef.h>

struct GameTracker;
struct Driver;
void APLaps_Init(void);
bool APLaps_Saving(void);
void APLaps_ToggleSave(void);
const char *APLaps_Status(void);
void APLaps_ChangeSharing(void);
void APLaps_TrackFile(int level, bool vram, const void *bytes, size_t size);
void APLaps_Restart(void);
void APLaps_LeaveTrack(void);
void APLaps_Frame(struct GameTracker *game);
void APLaps_Item(struct Driver *driver, int weapon);
