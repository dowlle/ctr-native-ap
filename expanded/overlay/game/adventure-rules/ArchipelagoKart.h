#pragma once

#include <stdbool.h>

// Racer and kart class of the bound AP room. The room's options and received
// items decide; Expanded's local engine selection never does. Presentation,
// input and the hub reload belong to the caller.

enum ArchipelagoRacerState
{
	AP_RACER_AVAILABLE,
	AP_RACER_LOCKED,      // its unlock item has not arrived
	AP_RACER_OUTSIDE,     // the room has a team without them
	AP_RACER_INVALID,     // not a racer, or no room is bound
};

enum ArchipelagoKartRule
{
	AP_KART_FIXED,       // the room uses each racer's own class
	AP_KART_CHOICE,      // editable AP ranks
	AP_KART_RANKS,       // Progressive Stats: received ranks, or a lower choice
};

enum ArchipelagoKartResult
{
	AP_KART_UNCHANGED,
	AP_KART_RELOAD, // committed: request a load of the current hub in this same frame
	AP_KART_OFFLINE,
	AP_KART_BUSY, // not standing in an idle hub, or a portal already took the kart
	AP_KART_COOP,
	AP_KART_BAD_RACER,
};

struct MetaPhys;
struct Driver;
struct CharacterReference;
struct ctr_custom_racer;
void ArchipelagoKart_Frame(void);
void ArchipelagoKart_Reset(void);
// One call per new receipt index. The session filters reconnect replays.
void ArchipelagoKart_Receive(long long item);
bool ArchipelagoKart_CombinedText(long long item, char *text, int size);

// Racers 0 to 15 are the retail character IDs. A room numbers its custom racers
// from 16; EngineRacer gives the retail character they are built on.
int ArchipelagoKart_EngineRacer(int racer);
enum ArchipelagoRacerState ArchipelagoKart_RacerState(int racer);
const char *ArchipelagoKart_RacerName(int racer); // rivals-only racers too
// The room's facts of racer 16 and up, playable or not, or NULL.
const struct ctr_custom_racer *ArchipelagoKart_Custom(int racer);
// The room's name for a custom character, installed or not, or NULL.
const char *ArchipelagoKart_CustomName(const char *identity);
// Racer 16 and up, playable or not: may he race against the player yet?
bool ArchipelagoKart_RivalJoined(int racer);
int ArchipelagoKart_Racer(void);
int ArchipelagoKart_RosterCount(void);
// Fixed first member for the team picker, or -1 in a regular room.
int ArchipelagoKart_TeamStarter(void);
// Local presentation choices. Index 0 is always the parent. Other indices
// are active Expanded skins of an available parent. Names and references
// are borrowed until the library changes. A bad index returns NULL.
int ArchipelagoKart_LookCount(int racer);
int ArchipelagoKart_LookIndex(int racer);
const char *ArchipelagoKart_Look(int racer, int index, struct CharacterReference *out);
// The racer to enter the hub with; saved is the profile's, or -1.
int ArchipelagoKart_ResumeRacer(int saved);
int ArchipelagoKart_PendingRacer(void);
// Puts the resumed racer on the starting line of the first load.
void ArchipelagoKart_Seat(void);
// A racer-locked pad seats its racer for the race. Call Lend when the race is
// requested and Return when the hub is, before the loader reads the character.
void ArchipelagoKart_Lend(int racer);
void ArchipelagoKart_Return(void);
enum ArchipelagoKartRule ArchipelagoKart_Rule(void);
int ArchipelagoKart_Class(int racer);
// Read the highlighted racer's actual driving ranks without selecting them.
struct ArchipelagoKartPreview
{
	int boost, slides;
	int ranks[3];
};
void ArchipelagoKart_Preview(int racer, struct ArchipelagoKartPreview *preview);
int ArchipelagoKart_Stat(int row, int direction);
// Driving limits. Direction 0 reads, -1 and +1 step. With Progressive Boost or
// Stats the room remembers them.
// Boost: 0 none, 1 normal, 2 USF, 3 Blue Fire, 4 the second stage where a room has
// two. Timed boosts per slide: 0 up to the room's highest, 5 at most.
int ArchipelagoKart_Boost(int direction);
enum { AP_KART_RETAIL_SLIDES = 3 };
int ArchipelagoKart_SlideTurbo(int direction);
// What the items unlock for the racer in use, whatever limit is chosen: -1 boost, 0 to 2 the
// stats. -1 when the room does not hand that upgrade out.
int ArchipelagoKart_Received(int row, bool *perRacer);
const char *ArchipelagoKart_BoostName(int tier);
// A tier as reports know it: 3 is Blue Fire from every pad, and they have no word
// for Blue Fire from super pads alone, which counts as USF.
int ArchipelagoKart_ReportTier(int tier);
// Slide boosts and Blue Fire with items of their own: a row's name, and what the
// racer in use holds of it, or false.
bool ArchipelagoKart_TreeRow(int row, char *label, int labelSize, char *value, int valueSize, bool *held);
int ArchipelagoKart_SlideLimit(const struct Driver *driver);
bool ArchipelagoKart_FireGrant(const struct Driver *driver, int *reserves, unsigned type, int *fireLevel);
// Blue Fire: later boosts keep its speed, and braking for a U-turn (Down, or a
// landing boost) keeps the reserves without holding the accelerator.
#if defined(CTR_EXPANDED_AP)
bool ArchipelagoKart_KeepsFireCap(const struct Driver *driver);
bool ArchipelagoKart_KeepsReserves(const struct Driver *driver, unsigned held);
bool ArchipelagoKart_UTurn(const struct Driver *driver, unsigned held, bool square, bool cross);
#else
static inline bool ArchipelagoKart_KeepsFireCap(const struct Driver *driver) { (void)driver; return false; }
static inline bool ArchipelagoKart_KeepsReserves(const struct Driver *driver, unsigned held) { (void)driver; (void)held; return false; }
static inline bool ArchipelagoKart_UTurn(const struct Driver *driver, unsigned held, bool square, bool cross)
{
	(void)driver; (void)held; (void)square; (void)cross;
	return false;
}
#endif
int ArchipelagoKart_Physics(int player, const struct MetaPhys *meta, int base);
enum ArchipelagoKartResult ArchipelagoKart_Check(int racer);
enum ArchipelagoKartResult ArchipelagoKart_Apply(int racer);
enum ArchipelagoKartResult ArchipelagoKart_ApplyLook(int racer, int index);

// Physics hook: the class a human driver must use, or -1 outside an AP room.
int ArchipelagoKart_DriverClass(int player);
