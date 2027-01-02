#pragma once
#include <common.h>

// What a player may choose to share with AP-Pie. Everything starts off, and
// only the player's answer in the consent dialog turns it on. Queues, dialogs
// and uploads are the native client's own ap_contribute.cpp.
enum APShare { AP_SHARE_LOGIC, AP_SHARE_RELICS, AP_SHARE_RESET_LOGIC, AP_SAVE_AI, AP_SHARE_AI, AP_UPLOAD_AI, AP_SHARE_COUNT };

#if defined(CTR_EXPANDED_AP)
void ArchipelagoReports_Init(bool first); // once, in the game's own folder. A second window never shares
bool ArchipelagoReports_ShouldOffer(void);
void ArchipelagoReports_DismissOffer(void);
void ArchipelagoReports_Review(enum APShare share);
void ArchipelagoReports_Frame(const struct GameTracker *game);
void ArchipelagoReports_Change(enum APShare share); // opens the dialog
void ArchipelagoReports_CancelPicker(void);
const char *ArchipelagoReports_Value(enum APShare share);
const char *ArchipelagoReports_Status(enum APShare share);
// Relic attempts: see ap_relic_runtime.h for when to call them.
void AP_RelicReportClock(struct GameTracker *game);
void AP_RelicReportHit(struct GameTracker *game, const struct Driver *driver);
void AP_RelicReportFinish(int finalTime);
void AP_RelicReportRestart(void);
#else
static inline void AP_RelicReportClock(struct GameTracker *game) { (void)game; }
static inline void AP_RelicReportHit(struct GameTracker *game, const struct Driver *driver) { (void)game; (void)driver; }
static inline void AP_RelicReportRestart(void) {}
#endif
