#ifndef NATIVE_CUSTOM_TRACKS_H
#define NATIVE_CUSTOM_TRACKS_H

#ifdef CTR_CUSTOM_TRACKS

#include <common.h>
#include <platform/native_custom_tracks_policy.h>
#include <platform/native_custom_track_manager.h>
#include <platform/native_sha256.h> // NATIVE_SHA256_HEX_BYTES: the digest fields
#include <platform/native_cortex_track_latch.h>
#include <platform/native_custom_race_context.h>

// Custom-track loader, engine-facing half, for the Baby T Park event spike.
// Each decision's own heading in native_custom_tracks_policy.h carries its rung,
// so this line cannot go stale.
// The decisions this file's implementation asks are all in
// native_custom_tracks_policy.h; what lives here is the config parse, the
// content verification and the byte serving -- everything that needs a
// filesystem and therefore cannot be unit-tested out of engine.
//
// THE MODEL. One community custom track ships one .lev and one .vrm. config.ini
// says where those two files are; the SEED says what they must hash to, how many
// laps the race is, which arcade slot the bytes borrow and which cup is replaced.
// When a seed carrying that descriptor connects, the loader hashes both files
// and either arms itself or refuses. No seed means no custom track, whatever
// config.ini holds. Once armed, every BIGFILE read whose
// subfile index falls inside that levelID's 8-subfile group is served from the
// matching source file instead of BIGFILE.BIG, with the single (vrm, lev) pair
// expanded across all four mode slots (see the policy header).
//
// It is byte-for-byte serving: no .lev/.vrm parsing. The custom track's payload
// carries its own well-formed retail pointer map, so the generic fixup
// (LOAD_RunPtrMap) and the VRAM upload downstream of the read need no changes.
//
// REFUSING IS LOUD AND TOTAL. A missing file, an absent or malformed expected
// digest, or a hash mismatch all leave contentVerified at 0. That does two
// things at once: track reads fall back to the retail BIGFILE bytes, AND the
// Purple-destination redirect stays off, so the event destination keeps its
// vanilla four legs rather than racing 7 laps on whatever the retail slot holds.
// Serving the wrong content silently is the one outcome this loader must never
// produce.
//
// With CTR_CUSTOM_TRACKS undefined the whole translation unit expands to
// nothing and every call site above is compiled out, so a guard-off build is
// identical to main.

// What a seed says about its bound custom track. Everything the loader needs
// except where the two files are: the seed is the authority on content and on
// what the event race is, and config.ini only says where to look.
//
// This is the rung-2 seam the earlier rungs were shaped around. It is filled
// from the slot_data custom_tracks block (ap/ap_hooks.c translates ctr_cfg into
// it); nothing below this struct knows the wire exists.
struct CustomTrackSeedDescriptor
{
	int laps;                // 1..7
	int hostLevelID;         // 0..17, the arcade slot whose bytes are borrowed
	int replacesCupLevelID;  // 100..104
	int boxes;               // 1 = AP boxes allowed on the event race

	char levSha256[NATIVE_SHA256_HEX_BYTES];
	char vrmSha256[NATIVE_SHA256_HEX_BYTES];

	// The describe step's measured capabilities. Only aiNav and spawns gate the
	// race today, and only when it grids opponents (see
	// CustomTrackPolicy_FlagsSupportRace); the rest are carried
	// so the check rungs above the Gem have an honest input when they land. The
	// first of those rungs has now landed: flagWumpaCollectible is what the
	// per-track Reach 10 Wumpa check cross-checks the wire against before it
	// sends a custom destination's code.
	int flagCrates;
	int flagCtrLetters;
	int flagRelicCrates;
	int flagAiNav;
	int flagMinimap;
	int flagGhosts;
	int flagWumpaCollectible;
	int flagSpawns;
	int flagCheckpoints;
	int standalone; // 1: content-plan race context, 0: legacy Gem Cup placement
	int soloRace;   // 1: standalone solo race, with no opponent grid
};

// Stage only after applying a verified standalone descriptor. Entry sites
// select retail explicitly; a same-host request without selection is restart.
int CustomTrack_StageStandaloneRace(const struct CustomTrackRaceContext *context);
// Content-plan entry uses the exact pair validated during this entry scan.
// On success the latch takes ownership. On failure the caller retains it.
struct CustomContentOwnedPair;
int CustomTrack_StageMeasuredRace(const struct CustomTrackSeedDescriptor *descriptor,
                                  const struct CustomTrackRaceContext *context,
                                  struct CustomContentOwnedPair *pair);
// Content-plan cup legs (#133 PR 5): open the window in which the next leg's
// package may be armed while the cup is running, stage that leg, close it.
int CustomTrack_BeginCupLegSwitch(void);
void CustomTrack_EndCupLegSwitch(void);
int CustomTrack_StageCupLeg(const struct CustomTrackRaceContext *context);
int CustomTrack_StandaloneBusy(void);
void CustomTrack_SelectRetailRace(void);
void CustomTrack_OnRaceLoadRequested(int levelID);
const struct CustomTrackRaceContext *CustomTrack_StandaloneContext(int levelID);
// Copy the solo start position and rotation from the retained package.
int CustomTrack_GetStandaloneSoloSpawn(int levelID, u8 preferred, struct SpawnPosRot *out);
// A content-plan race on a custom package, not a retail track (#133 PR 3). It
// keeps no high scores and never reads, writes or shows its engine host's.
static inline int CustomTrack_KeepsNoScores(int levelID)
{
	const struct CustomTrackRaceContext *race = CustomTrack_StandaloneContext(levelID);
	return race && !race->retail;
}
const struct CustomTrackRaceContext *CustomTrack_PreviousStandaloneContext(void);

// The bundled Cortex Vortex pair. `enabled` arms it for N. Oxide's Final
// Challenge (the Oxide 2 venue); `padTrackEnabled` arms the same bytes for the
// schema-15 pad track (virtual destination 110). Either one hashes the pair;
// each keeps its own serving predicate, so the two never borrow each other's
// state.
struct OxideFinalTrackDescriptor
{
	int enabled;
	int padTrackEnabled;
	int hostLevelID;
	char levSha256[NATIVE_SHA256_HEX_BYTES];
	char vrmSha256[NATIVE_SHA256_HEX_BYTES];
};

int CustomTrack_ApplyOxideFinalDescriptor(const struct OxideFinalTrackDescriptor *d,
	                                       const char *assetDir);
void CustomTrack_ClearOxideFinalDescriptor(void);
int CustomTrack_ReverifyOxideFinalContent(void);
int CustomTrack_OxideFinalReady(void);
int CustomTrack_OxideFinalServing(int levelID, int bossID, int adventureBossActive);

// ── Content-plan garage venues on custom bytes (#133 PR 6b) ──────────────────
// An ordinary garage (bossID 0..3) whose Boss Track Shuffle venue is a custom
// package or Cortex Vortex races those bytes on its home LevelID. Each garage
// holds one descriptor: the verified LEV/VRM paths and their pins. Serving
// is a boss race of that garage on that host, the same shape as the Oxide 2
// venue above, so the boss flow stays retail.
#define CUSTOM_TRACK_GARAGE_VENUES 4
struct GarageVenueDescriptor
{
	int enabled;
	int hostLevelID;
	uint64_t roomIdentity;
	char trackID[65];
	char packageRevision[65];
	char navPackageUuid[37];
	char levPath[1024];
	char vrmPath[1024];
	char levSha256[NATIVE_SHA256_HEX_BYTES];
	char vrmSha256[NATIVE_SHA256_HEX_BYTES];
#ifdef CTR_CUSTOM_PACKAGES
	int cortex;
	char musicPackageRevision[65];
	char packageUuid[37];
	unsigned long levBytes, vrmBytes;
#endif
};
int CustomTrack_ApplyGarageVenueDescriptor(int garage, const struct GarageVenueDescriptor *d);
#ifdef CTR_CUSTOM_PACKAGES
int CustomTrack_PrepareGarageVenueEntry(int levelID, int bossID);
#endif
void CustomTrack_ClearGarageVenueDescriptors(void);
int CustomTrack_GarageVenueReady(int garage);
// The garage whose custom venue this load serves, or -1.
int CustomTrack_GarageVenueServing(int levelID, int bossID, int adventureBossActive);
int CustomTrack_BossVenuePins(int levelID, int bossID, int adventureBossActive, const char **lev, const char **vrm);
#ifdef CTR_CUSTOM_PACKAGES
// Pin the geometry pair first and return optional verified audio owned by HOWL.
// A failed pin or read sets a diagnostic. An absent optional SCA leaves it NULL.
unsigned char *CustomTrack_ReadBossMusic(int levelID, int bossID, size_t *size, const char **error);
// The retail race level (0..17) whose bank and song this load falls back to
// when a custom race has no verified music of its own (A6-47): a deterministic
// pick per track from the room identity and the track's key
// (CustomMusic_FallbackPick, native_custom_music.h), stable across retries and
// across sessions of one room. -1 when this load is not a custom race, so a
// retail track keeps its own music.
int CustomTrack_MusicFallbackLevel(int levelID, int adventureCupActive, int cupID, int bossID, int adventureBossActive);
#endif

// ── Cortex Vortex pad track (schema 15) ──────────────────────────────────────
// See platform/native_cortex_track_latch.h for the state machine. The entry
// sites call CustomTrack_CortexTrackSelectNextLoad right before requesting the
// load; MainRaceTrack_RequestLoad calls CustomTrack_CortexTrackOnRequestLoad.
void CustomTrack_CortexTrackSelectNextLoad(int cortex);
void CustomTrack_CortexTrackOnRequestLoad(int levelID);
// Identity: the level on screen was admitted as Cortex Vortex. Independent of
// verification, so it can never fall back to Oxide Station's identities.
int CustomTrack_CortexTrackIntent(int levelID, int adventureBossActive);
// Bytes: identity AND the pad track is armed AND the pair verified.
int CustomTrack_CortexTrackServing(int levelID, int adventureBossActive);
// The level being left (e.g. on a hub return) was Cortex Vortex.
int CustomTrack_CortexTrackPrevServed(void);
int CustomTrack_CortexTrackReady(void);
// Cortex Vortex's bundled .sca music (the content-plan race, which arms the
// bundled pair as a standalone package on host 13). CortexMusic gives the
// verified bytes while that pair is armed, 0 when there are none (missing,
// changed or unreadable), which leaves Oxide Station's music in place.
// CortexMusicServing: this load is that race and the music is there.
// Hold gives the same bytes and keeps them alive, even past a withdrawn seed,
// until Release (the music player holds them from the bank to the song).
// A content-plan package's own music (its pinned .sca) takes the same path:
// CustomTrack_UseContentMusic, called right after UseContentFiles for the same
// package, hands over the .sca's path, sha256, size and the package's LEV
// sha256. The next descriptor application reads the file, keeps it only when
// the digest matches, and CortexMusic/Serving/Hold then answer for that package
// on its own host slot. Any later Use* call forgets it. Returns 0 when refused.
int CustomTrack_UseContentMusic(const char *scaPath, const char *scaSha256, unsigned long scaBytes,
                                const char *levSha256);
int CustomTrack_CortexMusic(const void **data, size_t *size);
int CustomTrack_CortexMusicServing(int levelID, int adventureCupActive, int cupID);
int CustomTrack_CortexMusicHold(const void **data, size_t *size);
void CustomTrack_CortexMusicRelease(void);

// Read the [CustomTracks] section of config.ini, once, at startup. It carries
// ONLY the two file paths now; the loader stays disarmed until a seed hands over
// a descriptor. Safe to call when config.ini is absent. Idempotent.
void CustomTrack_Load(void);

// Hand the loader a seed's descriptor: validate what this build can actually
// serve, then hash both files against the seed's digests and arm on success.
// Returns 1 when armed. Every failure is loud and total -- no bytes served AND
// the cup left at its vanilla four legs, because serving retail bytes for a race
// the seed thinks is the custom track is the silent wrong-content outcome the
// digests exist to prevent.
//
// Idempotent by content: an unchanged descriptor costs a memcmp, which is what
// lets AP_OnFrame call it every frame instead of needing a connect callback.
int CustomTrack_ApplySeedDescriptor(const struct CustomTrackSeedDescriptor *d);

// No seed, no block, or an unreadable one: the feature goes fully off. Nothing
// is served and every cup is back to its vanilla legs on the next read.
void CustomTrack_ClearSeedDescriptor(void);

// Point the loader at a manager-verified package without touching config.ini.
// The next descriptor application re-hashes these exact paths. Returns 1 only
// for a Ready package whose paths, title and navigation identity fit the loader.
int CustomTrack_UseManagedPackage(const struct CustomTrackManagerPackage *package,
	                              const struct CustomTrackManagerStatus *status);

// Content-plan package outside the compiled registry (#133 PR 2): point the
// loader at its located files. Same contract as UseManagedPackage, except the
// load carries no navigation identity, so recorded AI lanes are blocked. The
// next descriptor application hashes these paths against the seed's pins.
int CustomTrack_UseContentFiles(const char *levPath, const char *vrmPath, const char *raceName);
// Hash the armed LEV and VRM again immediately before an event entry. A failed
// recheck disarms the custom race so same-size content replacement cannot slip
// past the cheap serve-time stat check.
int CustomTrack_ReverifyArmedContent(void);

// Sticky reason for a serve-time stat/size refusal, or NULL when no such fault
// is latched. A successful managed-package verification clears the fault.
const char *CustomTrack_ServeFaultReason(void);

// The parsed feature config, never NULL. Callers pass it to the pure decisions
// in native_custom_tracks_policy.h. Calls CustomTrack_Load if it has not run.
const struct CustomTrackFeatureConfig *CustomTrack_Config(void);

// If subfileIndex belongs to the mapped track's group, the loader is armed, AND
// the load in flight is the event race (ctx), return 1 and set *outPath to the
// source file serving that slot (an internal static buffer, valid until the next
// CustomTrack_GetOverride call) and *outSize to its byte size.
//
// The ctx term is what keeps the host slot's RETAIL race retail. The custom
// track takes over an arcade slot, but the ruling replaces one destination, not
// the slot: a race pad to the host track must load BIGFILE bytes in the very
// same session where the event cup loads custom bytes. Callers gather ctx from
// gGT; see the policy header's decision 4 for why those facts are always
// committed before the first subfile read of a level.
//
// Returns 0 for every other index. A changed or missing source disarms the
// custom race and latches a serve fault, so that read and every later subfile
// in the load are refused rather than mixing custom and retail identities.
int CustomTrack_GetOverride(int subfileIndex, const struct CustomTrackLoadContext *ctx, const char **outPath, u32 *outSize);

// Fill dst with the source file's bytes, zero-padding the tail out to bufBytes
// (the sector-rounded buffer size the CD path allocated). fileBytes is the size
// CustomTrack_GetOverride reported. Returns 1 on success, 0 on any I/O error.
int CustomTrack_ReadFile(const char *path, void *dst, u32 bufBytes, u32 fileBytes);

// --- Purple-destination-as-race seam -------------------------------------
//
// Thin wrappers over the policy header so the three engine call sites
// (AH_WarpPad.c, UI_CupStandings.c, MainFreeze.c) read the same config through
// the same predicate and cannot disagree about whether a cup was redirected.
//
// isAdventureCup is (gGT->gameMode2 & CUP_ANY_KIND) == 0: gGT->cup.cupID is
// shared between adventure gem cups and arcade/VS cups, and only the adventure
// family has a gem to award. See the policy header for why the term is
// load-bearing rather than defensive.

// Does entering cup `cupID` become a single race on the custom track?
int CustomTrack_CupRaceRedirectActive(int cupID, int isAdventureCup);

// The levelID a redirected cup entry loads, or -1 when not redirected.
int CustomTrack_CupRaceLevelID(int cupID, int isAdventureCup);

// The lap count a redirected cup entry races, or 0 when not redirected.
int CustomTrack_CupRaceLaps(int cupID, int isAdventureCup);

// Has the cup finished, given the leg index AFTER UI_CupStandings' increment?
// Answers 4 legs for a vanilla cup and 1 for a redirected one.
int CustomTrack_CupIsComplete(int cupID, int isAdventureCup, int trackIndexAfterIncrement);

// How many legs the HUD's "TRACK n/N" counter should name: 1 for a redirected
// cup, 4 otherwise. Same predicate as CustomTrack_CupIsComplete, so the label
// cannot promise legs the game will never load.
int CustomTrack_CupLegCount(int cupID, int isAdventureCup);

// What to call cup `cupID` on screen, or NULL for "use the retail name".
//
// A displaced cup keeps the retail cup's identity everywhere the engine reasons
// about it, because that identity is what the Gem hangs off -- but it no longer
// races that cup's tracks, so the retail cup's NAME is the one thing on screen
// that is simply false. This answers the three places the player reads it: the
// hub pad label (AH_WarpPad.c), the race-start banner (UI_RaceFlow.c) and the
// standings title (UI_CupStandings.c).
//
// The name comes from config.ini's custom_track_name, NOT from the descriptor:
// a presentation string must not be able to change what is served, and a schema
// change days before the event is not worth a label. Decision 10 in the policy
// header records that a descriptor field is the proper long-term home.
//
// The returned pointer is owned by the loader and stays valid for the life of
// the process. No name configured, and a name the layout cannot take, both
// answer NULL, which every call site reads as the retail name.
const char *CustomTrack_CupDisplayName(int cupID, int isAdventureCup);

// What the AP-box layer should do about the level being loaded: one of
// CTR_CT_BOX_UNCHANGED / CTR_CT_BOX_ALLOW / CTR_CT_BOX_DENY. Takes the same
// facts as the serve decision, because "is this the event race" is the same
// question in both places.
int CustomTrack_BoxVerdict(int levelID, int adventureCupActive, int cupID);

// Is the event destination active at all, for any cup? Used by the lap-count
// restores, which need to know whether this build could have written a
// non-vanilla numLaps without caring which cup did it.
int CustomTrack_RaceFeatureEnabled(void);

// Is the load in flight the event race? The same three facts and the same
// decision as the subfile override, without naming a subfile. Asked by
// MainInit_GetPrimMemSize, which has to size the frame's primitive arena for
// whichever track is about to load and cannot wait for a subfile read to say so.
int CustomTrack_ServingLoad(int levelID, int adventureCupActive, int cupID);
/* Authored one-lap finish terrain, or -1 for ordinary circuit racing. */
int CustomTrack_FinishTerrain(const struct CustomTrackLoadContext *ctx);
// Provenance of a resident race LEV supplied by the seed-owned loader.
struct CustomTrackResidentSource
{
	int levelID, kind;
	uint64_t roomIdentity;
	char trackID[65], packageRevision[65];
	char packageUuid[37];
	char levSha256[65], vrmSha256[65];
	unsigned char legacyNavUuid[CTR_CT_NAV_UUID_BYTES];
	unsigned int legacyNavRevision;
	char reserved[4];
};
void CustomTrack_ClearResidentSource(void);
void CustomTrack_NoteLoadedAsset(const struct CustomTrackLoadContext *ctx, int role, int seedOwned);
int CustomTrack_ResidentAssetsMixed(void);
const struct CustomTrackResidentSource *CustomTrack_ResidentSource(int levelID);
int CustomTrack_ResidentSeedRace(int levelID);
int CustomTrack_ResidentBlocksRecordedLanes(int levelID);
int CustomTrack_ResidentGarageNavIdentity(int levelID, unsigned char uuid[CTR_CT_NAV_UUID_BYTES],
                                         unsigned int *revision);
/* Is the pair served for this load Tizi Madness (native_tizi_madness.h,
   A4-96)? Same precedence as CustomTrack_FinishTerrain. */
int CustomTrack_TiziMadness(const struct CustomTrackLoadContext *ctx);

// The retail trophy-track identity eligible for podium checks on this load, or
// -1 while custom bytes are being served. A borrowed host levelID is a loading
// vehicle, not the custom track's AP identity.
int CustomTrack_RetailPodiumLevelID(int levelID, int adventureCupActive, int cupID);

// Identity of a served custom pad or cup leg. Content-plan tracks use the
// staged package UUID and LEV digest. Legacy event races use their configured
// identity. A zero result leaves it to the caller to distinguish retail from
// a custom load without usable identity.
int CustomTrack_NavIdentityForLoad(int levelID, int adventureCupActive, int cupID, unsigned char outUuid[CTR_CT_NAV_UUID_BYTES],
                                   unsigned int *outRevision);

// How many karts this load grids, player included, or 0 when it is not the
// event race: the descriptor's measured spawn count clamped into
// CTR_CT_FIELD_MIN..CTR_CT_FIELD_MAX.
//
// Asked by MainInit_Drivers for the driver count and by UI_CupStandings.c for
// the icon layout. It follows the track rather than being a constant because
// struct Level::DriverSpawn is a fixed inline array of 8 with no count and no
// range check, so a field bigger than the packager authored would seat karts on
// unauthored bytes rather than fail. Clamping also keeps the refusal edge where
// it was: a track reporting six grids six instead of being refused for not
// reporting eight.
int CustomTrack_EventFieldSize(int levelID, int adventureCupActive, int cupID);

// Every line this feature emits goes through here. Writes to stdout, which the
// harnesses assert on, and in an AP build also to AP_LogLine, which is the sink
// that reaches ctr-ap.log.
void CustomTrack_Log(const char *fmt, ...);

// ---------------------------------------------------------------------------
// Per-load render accounting.
//
// Rung 1 printed a line on every new per-load maximum. That was 101 lines in
// one session and it still could not answer the question it was built for: a
// frame that ran the arena dry abandons the rest of level rendering, so it
// spends LESS than a frame that completed and never becomes the maximum. The
// accumulator below keeps the high-water mark, adds the three events that a
// completed frame cannot show, and emits ONE line per level load.
//
// Everything here is a plain counter written from the render path and read once
// per load. No allocation, no formatting, nothing that costs a frame.

// A bucket's primitive reserve was refused, so DrawLevelOvr1P returned and the
// rest of this frame's level geometry was not drawn. `reserveBytes` is what the
// bucket asked for, `freeBytes` what the arena had left. This is the direct
// evidence for the prefix cut; the high-water mark alone is not.
void CustomTrackDiag_NoteReserveRefused(unsigned long reserveBytes, unsigned long freeBytes);

// The rendered-quadblock list reached the end of its array and an append was
// refused. Decision 9. Retail would have written past the array here.
void CustomTrackDiag_NoteRenderedListFull(void);

// RenderLists_PushChild dropped a BSP record because the 51-record scratch
// stack was full, so a whole subtree was never walked. Independent of the
// primitive arena and a competing explanation for missing geometry, which is
// why it is counted next to the arena figures rather than assumed away.
void CustomTrackDiag_NoteBspRecordDropped(void);

// Open a frame's accounting. Called from RenderAllLevelGeometry BEFORE the BSP
// walk, so that everything the frame drops -- BSP records included -- lands in
// the right load's counters. A `levelID` or arena size different from the load
// in progress flushes that load's summary first.
void CustomTrackDiag_BeginFrame(int levelID, unsigned long capacityBytes);

// Close it, with the arena cursor sampled before the terrain, after it and
// after the sky. `primCount` is PrimMem::primitiveCount at the sky sample --
// everything the frame has emitted, not the terrain's share alone.
void CustomTrackDiag_NoteFrameSpend(unsigned long beforeGeomBytes, unsigned long afterGeomBytes, unsigned long afterSkyBytes, int primCount,
                                    int leavesDrawn);

// Emit the summary for the load in progress and forget it. Safe to call when no
// frames have been seen, in which case it does nothing.
void CustomTrackDiag_FlushLevelLoad(void);

// Minimap sanity (A4-64, policy header). LOAD_ReadFile notes a LEV served from a
// custom override; stage 7 of the level loader then checks the minimap icons
// against the uploaded VRAM once, and again after a save-state restore. The race HUD asks the mode each frame and,
// for anything but CTR_POLICY_MINIMAP_TEXTURE, calls UI_Map_CustomDraw instead
// of UI_Map_DrawMap.
void UI_Map_CustomNoteOverrideLev(void);
void UI_Map_CustomEvaluate(struct GameTracker *gGT);
void UI_Map_CustomAfterRestore(struct GameTracker *gGT);
int UI_Map_CustomMode(void);
void UI_Map_CustomDraw(int ptrMap, struct PrimMem *primMem, uint32_t *otMem);

#endif // CTR_CUSTOM_TRACKS

#endif // NATIVE_CUSTOM_TRACKS_H
