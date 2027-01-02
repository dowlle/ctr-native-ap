#pragma once
#include <platform/archipelago_options.h>
struct APOptions ArchipelagoSession_Options(void);
void ArchipelagoSession_ApplyOptions(struct APOptions options);
// Local, per-session preview. Only changes in a hub with room permission.
const char *ArchipelagoSession_ChaosVisuals(bool toggle);
// The local choices the engine reads. All answer the retail default without a session.
int ArchipelagoSession_Difficulty(void); // a fixed opponent speed, 0 keeps the game's own
bool ArchipelagoSession_BossTheme(void); // false plays the track's own music in boss races
bool ArchipelagoSession_SteadyMap(void);
int ArchipelagoSession_RaceBank(char *line, int capacity);

// The AP save screen owns this lifetime. Ordinary Adventure never dials.
int ArchipelagoSession_Connect(const char *uuid, const char *uri, const char *slot, const char *password, const char *cardDirectory);
void ArchipelagoSession_Redial(const char *uri, const char *slot, const char *password);
void ArchipelagoSession_ServerDown(bool down); // a solo server that stays away
void ArchipelagoSession_Frame(void);
void ArchipelagoSession_FrameTimed(void (*pollTimer)(bool begin));
void ArchipelagoSession_Close(void);
void ArchipelagoSession_ExpectRoom(unsigned long long identity);
unsigned long long ArchipelagoSession_Room(void);
unsigned long long ArchipelagoSession_OtherRoom(void);
const char *ArchipelagoSession_Error(void);
// The terrain that drives this kart. Ignore items turn natural surfaces into asphalt for the player.
int ArchipelagoSession_Terrain(const struct Driver *driver, int terrain, bool natural);
int ArchipelagoSession_Racer(void);

// Keep the room's physical pad, cup field and leg separate.
int ArchipelagoSession_CupID(void);
const char *ArchipelagoSession_CupTitle(int pad);
void ArchipelagoSession_Load(int level);
void ArchipelagoSession_LevelReady(void);
int ArchipelagoSession_CustomLoadFailed(int level);
// True once after the Oxide win that completed the room goal.
int ArchipelagoSession_TakeOxideEnding(void);
// Zero requests Exit To Map instead of starting a race that cannot pay.
int ArchipelagoSession_Restart(void);
// A Final Challenge of two races. The track a restart loads instead of the
// running one, and the race after a won one; -1 for any other race.
int ArchipelagoSession_RestartLevel(void);
int ArchipelagoSession_FinalNext(void);
// True while a race of the final leads to another: the way back stays the hub.
bool ArchipelagoSession_KeepsReturn(int level);
// The title before a race of the final: who leads it and which race it is.
const char *ArchipelagoSession_FinalTitle(const char *title);
const char *ArchipelagoSession_ChallengeError(void);
int ArchipelagoSession_RaceLaps(int level, int leg, int seats);
// The room's time for a Relic tier (0 Sapphire) of the hosted race, or -1.
int ArchipelagoSession_RelicTarget(int level, int tier);
// All three of them. False outside a hosted Relic Race or without its times.
bool ArchipelagoSession_RelicTimes(int level, int times[3]);
// The tier the race HUD shows at this race time, or -1 like the times. Call it
// on every frame of the race: the target steps down as its time passes.
int ArchipelagoSession_RelicGoal(int level, int elapsed);
struct Driver;
// Complete One Lap, right after this kart's lap count went up. Any kart may be passed.
void ArchipelagoSession_LapCompleted(const struct Driver *driver);
// Reach 10 Wumpa, when this kart's count arrives at ten.
void ArchipelagoSession_TenWumpa(const struct Driver *driver);
int ArchipelagoSession_Hit(struct Driver *victim, int damageType, struct Driver *attacker, int wasDamageActive);
enum APChallenge { AP_CHALLENGE_NONE, AP_CHALLENGE_CTR, AP_CHALLENGE_RELIC };
enum APChallenge ArchipelagoSession_Challenge(void);
int ArchipelagoSession_LetterAvailable(int model);
// Slide Coliseum and Turbo Track borrow the C, T and R models of Crash Cove.
int ArchipelagoSession_BorrowsLetters(int level);
// The room places this level's letters: the level's own must stay away, and the
// set may be C, N and K.
bool ArchipelagoSession_ReplacesLetters(int level);
bool ArchipelagoSession_OriginLetters(int level);
void ArchipelagoSession_SpawnLetters(void);
int ArchipelagoSession_CollectLetter(const struct Driver *driver, int model);
void ArchipelagoSession_ChallengeFinish(void);
void ArchipelagoSession_TrophyLost(int level, int rank);
int ArchipelagoSession_CTRWon(void);
int ArchipelagoSession_CTRPrize(void);
int ArchipelagoSession_RelicGrade(void);
// A hosted Crystal Challenge: its time limit, or zero without one.
int ArchipelagoSession_ArenaTicks(void);
struct Instance;
void ArchipelagoSession_CrystalPickup(const struct Instance *inst, const struct Driver *driver);
void ArchipelagoSession_SpawnCrystals(void);
void ArchipelagoSession_ArenaFinish(int collected);
// Whether this win paid a new check, and the prize to show for it.
int ArchipelagoSession_ArenaAwarded(void);
int ArchipelagoSession_ArenaPrize(void);
void ArchipelagoSession_RelicCrates(void);
void ArchipelagoSession_CupResult(int level, int leg, int rank, int leader, int finished);
int ArchipelagoSession_CupNext(int leg);
int ArchipelagoSession_CupExit(void);

void ArchipelagoSession_HubStatus(char *status, int size, char *bank, int bankSize);
int ArchipelagoSession_FeedEnabled(void);
void ArchipelagoSession_SetFeedEnabled(int enabled);
void ArchipelagoSession_Notice(const char *text);
// Announce a check that just left for another player. The feed rows stay compact.
void ArchipelagoSession_CheckSent(long long code);
// Read rows in order from zero while the HUD is visible. NULL ends the list.
const char *ArchipelagoSession_FeedLine(int row, int *color);
// Zero means the row is already docked. Reading the timer never ages it.
int ArchipelagoSession_FeedNoticeMS(int row);
// What the race on screen sent: the item and who receives it. Returns the number of lines.
// Room for every new check of one race: 50 item boxes, both uses of 11 weapons,
// 15 rivals, 3 letters, and two full awards for the finish and its rungs.
enum { AP_RESULT_CHECKS = 50 + 2 * 11 + 15 + 3 + 2 * 20 };
int ArchipelagoSession_SentCount(void);
// Two long names share `glyphs`, so the upgrade and the recipient stay readable.
// Allow at least this many glyphs plus the terminator. Smaller buffers get no row.
enum { AP_RESULT_MIN_GLYPHS = 30 };
int ArchipelagoSession_SentLine(int index, char *line, int size, int glyphs);
