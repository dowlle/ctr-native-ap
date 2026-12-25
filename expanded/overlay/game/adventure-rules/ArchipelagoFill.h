#pragma once
#include <common.h>

// Crates a room adds to a custom track that has none (ArchipelagoFill.c).
#if defined(CTR_EXPANDED_AP)
enum APFill { AP_FILL_NONE, AP_FILL_TIME_CRATES, AP_FILL_PICKUPS };
// What the race being loaded on this level needs.
enum APFill ArchipelagoSession_Fill(int level);
void ArchipelagoSession_SpawnFill(void);
// The crates could not all be placed, so none stand.
bool ArchipelagoSession_FillFailed(void);
void AP_TrackFillTick(struct GameTracker *gGT);
void ArchipelagoSession_SearchFill(const struct BSP *root, CollBspLeafCallback callback, struct ScratchpadStruct *sps);
#else
static inline void ArchipelagoSession_SpawnFill(void) {}
static inline void AP_TrackFillTick(struct GameTracker *gGT) { (void)gGT; }
static inline void ArchipelagoSession_SearchFill(const struct BSP *root, CollBspLeafCallback callback, struct ScratchpadStruct *sps) { (void)root; (void)callback; (void)sps; }
#endif
