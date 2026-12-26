#pragma once
#include <stdbool.h>

struct Driver;
struct Instance;
struct APBoxSpot
{
	long long code;
	int number, x, y, z, yaw, color;
	bool ghost;
	struct Instance *crate; // the weapon crate this box replaces, or NULL
};

// Picks the weapon crates the boxes of a track without authored spots replace.
void ArchipelagoSession_SeatBoxes(void);
// Presentation only. A remembered attempt can never authorize a pickup.
unsigned ArchipelagoSession_BoxAttempt(void);
const char *ArchipelagoSession_RaceNotice(void);
const char *ArchipelagoSession_PauseProgress(char *line, int capacity);
int ArchipelagoSession_BoxCount(void);
bool ArchipelagoSession_Box(int index, struct APBoxSpot *spot);
bool ArchipelagoSession_BreakBox(int index, long long code);

void ArchipelagoBoxes_Reset(void);
// Each standing box's number, as in its check name. Off unless the player asks for it.
bool ArchipelagoSession_BoxNumbers(void);
void ArchipelagoBoxes_DrawNumbers(void);
void ArchipelagoBoxes_Frame(void);
// Called only by Expanded's unfrozen Vacuum tick. Retail pickup callbacks
// must never run for AP instances.
typedef bool (*APBoxVacuumPull)(struct Instance *, const struct Driver *);
void ArchipelagoBoxes_Vacuum(APBoxVacuumPull pull);
bool ArchipelagoBoxes_Weapon(struct Instance *weapon, struct Driver *owner, int x, int y, int z);
void ArchipelagoBoxes_Blast(struct Instance *weapon, struct Driver *owner, int radius);
