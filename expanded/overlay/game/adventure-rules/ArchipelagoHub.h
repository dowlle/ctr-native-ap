#pragma once
#include <common.h>

// All rows are snapshots. A launch always looks up the current route again.
enum { AP_HUB_GARAGE = -1, AP_HUB_NODES = 32 };
struct APHubRow
{
	int physical, remaining, total, shared, sharedLeft, destination, activities;
	int hits, hitsLeft; // Included in shared. The rest are weapon uses.
	bool launch, complete, supported, choose;
	int preferred, mode;
	int node; // AP_TRACKER_NODE_*: the logic of its open checks
	char rewards[56], title[160], reason[160], activity[32];
};

int APHub_Nodes(int hub, int *physical);
bool APHub_Row(int hub, int physical, int activity, struct APHubRow *row);
bool APHub_AtPad(int hub, int physical, int activity, struct APHubRow *row);
bool APHub_SelectPad(int hub, int physical, int activity);
int APHub_Selector(bool advance);
enum APPadDecision { AP_PAD_RELEASE, AP_PAD_WAIT, AP_PAD_COMMIT };
enum APPadDecision MM_APHub_PadReady(int physical, bool prompted);
// The check list names its track once. Report previews retain the full context.
const char *APHub_CheckTrack(int physical);
const char *APHub_CheckLabel(int hub, int physical, int index, bool *done);
const char *APHub_ReportLabel(int hub, int physical, int index, bool *done);
// Translate a visible local check back to the original plan index.
int APHub_LocalIndex(int hub, int physical, int index);
int APHub_HitIndex(int hub, int physical, int index);
// Like CheckLabel, takes the original plan index, not the sorted row.
const char *APHub_HitLabel(int hub, int physical, int index);
const char *APHub_Check(int hub, int physical, int index, bool *done);
enum APHubCheckState { AP_CHECK_OUT, AP_CHECK_IN, AP_CHECK_UNKNOWN, AP_CHECK_DONE, AP_CHECK_ABSENT };
enum APHubCheckState APHub_CheckState(int hub, int physical, int index);
// What a check outside logic still needs, "" for any other.
void APHub_CheckReason(int hub, int physical, int index, char *line, int size);
// Tell AP-Pie that this check's logic looks wrong. Open keeps the check, and
// refuses one that is no pickup. Send queues one report and forgets it.
enum APHubReport { AP_REPORT_UNREACHABLE = 1, AP_REPORT_EASIER, AP_REPORT_OTHER };
bool APHub_ReportOpen(int hub, int physical, int index);
bool APHub_ReportSend(enum APHubReport reason);
// One route to a hinted or 10 Wumpa check on the matching page. Returns how many it has.
enum { AP_ROUTES_HINTS, AP_ROUTES_WUMPA, AP_ROUTES_WEAPONS };
int APHub_Route(int page, int index, int route, char *line, int size, enum APHubCheckState *state);
int APHub_HitRoute(int hub, int physical, int index, int route, char *line, int size);
// The same for every other check of a pad. The way in that opened the list comes first.
int APHub_CheckRoute(int hub, int physical, int index, int route, char *line, int size);
enum APGuideKind { AP_GUIDE_LETTERS, AP_GUIDE_RELICS, AP_GUIDE_RIVALS };
struct APHubGuide
{
	// Accommodates both the 105 physical entrance IDs and the full custom roster.
	int ids[128], count, joined;
	enum APGuideKind kind;
	bool filtered, valid;
	unsigned generation;
	uint64_t epoch;
};
int APHub_Guide(struct APHubGuide *guide, enum APGuideKind kind, bool filtered);
bool APHub_GuideRow(const struct APHubGuide *guide, int index, char *label, int ls, char *value, int vs, char *detail, int ds);
int APHub_WeaponRow(int index, char *label, int ls, char *value, int vs, enum APHubCheckState *state);
// Received items and driving upgrades. Returns the row count.
int APHub_ItemRow(int index, char *label, int labelSize, char *value, int valueSize, enum APHubCheckState *state);
// The Hit Character check of a racer and the pads that ask for that racer.
void APHub_RacerDetail(int racer, char *line, int size);
bool APHub_LaunchesEnabled(void);
bool APHub_Live(void);
enum { AP_PAD_PRIZES = 3 };
struct APPadPrize
{
	struct Model *model;
	u32 tint;
	int kind;
	bool ghost;
};
struct APPadDisplay
{
	struct APPadPrize prizes[AP_PAD_PRIZES];
	int count;
	bool trophyPending, challengePending;
	struct Model *beam, *wisp, *filter;
	int beamAlpha, filterAlpha;
};
const char *APHub_PadTitle(int physical);
// Call while the name of a pad or of an open garage is on screen. With Pad
// Approach Hints the room hints the open checks behind it, each one once.
void APHub_PadNamed(int physical);
void APHub_GarageNamed(void);
// The racer a locked pad asks for and seats, or NULL.
const char *APHub_PadRacer(int physical, bool *ready);
// What stage 2 of the pad asks for, and its font color. False without a line to show.
bool APHub_PadStage2(int physical, char *line, int size, int *color);
// AP item boxes left behind a race whose own check is done, 0 for none.
int APHub_PadBoxes(int physical);
void APHub_PadDisplay(int physical, bool complete, struct APPadDisplay *out);
const char *APHub_Entrance(int physical);
// The line that tells where a pad is, "LOST RUINS PAD" until Hidden Mode lets its entrance be named.
const char *APHub_Where(int physical);
bool APHub_Launch(int hub, int physical, int activity);
// Fills in what the way there asks for, "3 KEYS".
bool APHub_CanTravel(int hub, char *price, int size);
bool APHub_Travel(int hub);
bool APHub_Select(int racer);
bool APHub_SelectLook(int racer, int look);
bool APHub_Pending(void);
void APHub_Tick(void);
bool APHub_TakePad(int pad, const int *position, struct Driver *driver);
bool APHub_TakeGarage(void);
const char *APHub_OxideLocked(void);
// The small line at the garage of this hub: what Oxide still asks for, or the weapons a drawn kit brings.
const char *APHub_GarageLine(bool open);
// "<racer>'s Boss Cup" at a garage that holds four races, or NULL.
const char *APHub_GarageTitle(void);
// Hidden Mode keeps who waits here off the door.
bool APHub_GarageSecret(void);
bool APHub_Spawn(struct Level *level, int levelID, SVec3 *bottom, s16 *heading);
struct RectMenu *MM_APHub_Pause(void);
struct RectMenu *MM_APHub_RacePause(struct RectMenu *menu);
void MM_APHub_OpenKartSetup(struct RectMenu *parent);
bool MM_APHub_InKartSetup(void);
void MM_APHub_Save(void);
bool APHub_CanSave(void);
int APHub_ItemCount(int index);
int APHub_BossGoal(int *won);
// Goals, Wumpa and remaining checks. Pass NULL outputs to count rows.
int APHub_Summary(int page, int i, char *label, int labelSize, char *value, int valueSize);
int APHub_Hints(void);
bool APHub_Hint(int index, char *line, size_t capacity, bool *found);
