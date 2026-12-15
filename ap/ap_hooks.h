#ifndef AP_HOOKS_H
#define AP_HOOKS_H

// Archipelago integration hooks for CTR Native.
//
// Compiled ONLY when CTR_AP is defined (CMake: -DCTR_AP=ON). The clean build
// leaves this out entirely. All Archipelago logic lives in this module so the
// upstream ctr-native diff stays minimal: upstream code calls AP_* hooks, and
// everything else stays here.

#ifdef CTR_AP

#include "ap_seedcfg.h" // per-seed slot_data config (ctr_cfg + getters), Phase 2
#include "ap_wumpa_shop_menu.h" // #249 green load/save menu row ids
#include "ap_content_plan.h"
#include "ap_content_modes.h"
#include "ap_sanity_colour.h"
#include "ap_win_logic.h"
#include "ap_lettersanity.h" // freestanding pickup and token-gate decisions
#include "ap_cortex_track.h" // Cortex Vortex pad track slots + pseudo-bits (schema 15)
#include "ap_podium_skip_logic.h" // local podium-skip policy + 0xd call-site gate (#285)
#include "ap_solo.h" // #89 solo mode: bundled runtime jobs and the solo server
#ifdef CTR_CUSTOM_TRACKS
#include <platform/native_custom_track_manager.h>
#include "ap_custom_track_download.h"
#include "ap_custom_pad_logic.h"
#endif

struct GameTracker;
struct Instance;
struct InstDef;
struct Driver;
void AP_SanityLevelInstances(struct InstDef *defs, int count);
int AP_SanityPickup(struct Instance *inst, struct Driver *driver);
void AP_SanityTick(struct GameTracker *gt);
#ifdef CTR_NATIVE
void AP_SanityDrawNumbers(void);
#endif
int AP_SanityPadPending(int physical, int family);

// Called once per frame from the main loop (CTR_Main in MainMain.c).
void AP_OnFrame(struct GameTracker *gGT);

// Location events (option A) -- called from the game's reward-grant sites the
// instant the player earns a checkable adventure reward. rewardBit is the
// AdvProgress bit index (= word*32 + bit); resolved to an AP location code.
void AP_NotifyAdvReward(int rewardBit);

// ── Boss reward subtitle (issue #330, display-only, English only) ──
// Return a bounded English subtitle naming the item scouted at rewardBit,
// replacing the retail fixed "Have a Key" line. Returns `retail` unchanged when
// AP is inactive, the scout for that location is missing (no scout data or a
// disconnected client), the scouted reward text cannot build a supported
// sentence, or the placement is the own-world vanilla CTR Key. The returned
// generated string is a static buffer valid until the next call, so the caller
// must not hold it across frames. Only the Ripper Roo first-boss Key subtitle
// substitutes this; every other cutscene line and all timing are unchanged.
char *AP_RewardSubtitleForBit(int rewardBit, char *retail);

// Generic custom-slot Trophy identity. A displaced cup's retail Gem bit remains
// presentation state only; the AP check is the custom Trophy code from slot data.
int AP_CustomTrackTrophyChecked(void);
void AP_NotifyCustomTrackTrophy(void);
int AP_CustomTrackCtrChecked(void);
void AP_NotifyCustomTrackCtr(int didWin, int collected);

// ── #286 final Gem Cup aggregate ──
// The overall cup reward is decided on accumulated points in the final
// standings. A cup won on points grants its reward in full, including the AP
// cup check, even when DeathLink forced a loss on the final leg: these three
// entry points route the cup reward through AP_RESULT_PRODUCER_CUP_AGGREGATE,
// which deliberately stays allowed while the forced-loss latch is set. The
// forced leg's own per-race/finish producers remain blocked. Used ONLY by the
// UI_CupStandings final cup-win block; every per-race caller uses the
// AP_NotifyAdvReward / AP_NotifyCustomTrackTrophy / AP_NotifyCustomTrackCtr
// entry points above. See ap_race_attempt_logic.h for the ruling.
void AP_NotifyCupAggregateReward(int rewardBit);
void AP_NotifyCupAggregateCustomTrackTrophy(void);
void AP_NotifyCupAggregateCustomTrackCtr(int didWin, int collected);

// Called when the player beats Oxide. oxideSecond != 0 = final win. Records the
// event; whether it COMPLETES the seed depends on the composed goal (issue #152:
// ctr_cfg.goal_oxide/goal_bosses/goal_gems, see AP_EvaluateGoal).
void AP_NotifyGoal(int oxideSecond);
void AP_NotifyCrystalPickup(struct Instance *inst, int driverID);
int AP_ContentCrystalIntent(void);
const ctr_content_pad *AP_ContentCrystalPad(void);
void AP_ArcadeCrystals_Spawn(struct GameTracker *g);
void AP_ArcadeCrystals_OnFrame(struct GameTracker *g);
#ifdef CTR_CUSTOM_TRACKS
#include "ap_relic_runtime.h"
int AP_TrackFillPrepare(void);
int AP_TrackFillRaceActive(const struct GameTracker *g);
void AP_TrackFillRegister(struct GameTracker *g);
void AP_TrackFillSpawn(struct GameTracker *g);
void AP_TrackFillCollide(struct GameTracker *g);
int AP_TrackFillFailed(const struct GameTracker *g);
void AP_TrackFillAfterCheckpointRestore(struct GameTracker *g);
void AP_TrackFillWeaponSpawn(struct GameTracker *g);
struct BSP;
struct ScratchpadStruct;
void AP_TrackFillWeaponSearch(const struct BSP *root, void (*callback)(struct BSP *, struct ScratchpadStruct *),
                              struct ScratchpadStruct *sps);
int AP_TrackFillWeaponCount(struct GameTracker *g);
int AP_TrackFillWeaponRaceActive(const struct GameTracker *g);
int AP_TrackFillBossVenueReady(int levelID, int bossID);
struct Instance *AP_TrackFillWeaponOrdinal(struct GameTracker *g, int index);
struct Instance *AP_TrackFillWeaponAt(struct GameTracker *g, int x, int y, int z, int rotY);
void AP_BoxesAfterCheckpointRestore(struct GameTracker *g);
#ifdef CTR_CUSTOM_PACKAGES
struct CustomOfflineRequest;
int AP_TrackFillStageOffline(const struct CustomOfflineRequest *request, int mode);
struct SpawnPosRot;
int AP_TrackFillOfflineSpawn(u8 preferred, struct SpawnPosRot *out);
int AP_TrackFillOfflineTarget(int tier);
int AP_TrackFillOfflineTier(int race_time);
#endif
#endif
void AP_NotifyContentCrystalPickup(struct Instance *inst,int driverID);
int AP_NotifyContentCrystalComplete(void);

// Evaluate the composed per-seed goal (issue #152: ctr_cfg.goal_oxide/
// goal_bosses/goal_gems, ANDed) against received items + game events and send
// StatusUpdate(GOAL) once when met. Call every adventure frame (the counted
// conditions: N bosses / N gems) and on the Oxide beat.
void AP_EvaluateGoal(void);

// Issue #244 presentation edge. AP_GoalArmLiveEvent marks an actual in-session
// Oxide/boss/gem event; reconnect reconstruction never calls it. The Oxide
// reward path claims a pending presentation to keep its vanilla ending. A goal
// completed elsewhere is claimed by AP_OnFrame only from a safe idle hub.
void AP_GoalArmLiveEvent(void);
int AP_GoalClaimOxideEnding(void);

// ── Race-end ceremony award text (display-only) ──
// Draw the AP award block at x,y from the current race's just-sent checks +
// primaryBit (the reward the ceremony celebrates, or -1 for ledger-only). Returns
// 1 if it drew (caller suppresses its vanilla award line), 0 if AP is inactive or
// nothing is scouted (caller draws the vanilla string). Called from the four
// end-of-race draw functions (game/221.c, game/222.c, game/223.c).
int AP_CeremonyDraw(int x, int y, int primaryBit, int includeLedger);

// Timed variant for ceremonies with a fixed visible window. It anchors cycling
// to ceremony elapsed time and compresses dwell only as far as needed to show
// every distinct entry once before fly-out.
int AP_CeremonyDrawTimed(int x, int y, int primaryBit, int includeLedger,
                         int elapsedFrames, int visibleFrames);

// Right-side fly-out center for a centered block with the given wrap width.
int AP_CeremonyOffscreenX(int logicalWidth, int wrapWidth);

// Highest relic tier the just-finished relic race sent (0 Sapphire, 1 Gold, 2
// Platinum; -1 none). The truthful source for the relic ceremony's tier label +
// relic colour (game/223.c, game/UI/UI_Clock.c), which vanilla derives from the
// AP_ApplyItems-clobbered advProgress bits. -1 during pre-race draws.
int AP_CeremonyRelicTier(void);

// A newly sent custom Trophy check crosses a level load before its podium is
// drawn. These helpers keep that presentation latched only for that podium,
// render the scouted AP reward text/prop, and clear it on podium completion.
int  AP_CustomTrackTrophyCeremonyDraw(int x, int y);
int  AP_CustomTrackTrophyCeremonyProp(struct Instance *prop);
void AP_CustomTrackTrophyCeremonyEnd(void);

// ── AP Trophy podium presentation (issue #235, display-only) ──
// An AP retail-Trophy podium bypasses the vanilla prize Instance and its
// INC_TROPHY count-up (game/233/CS_Podium.c). Draw the AP-owned received Trophy
// count (AP_GateCount(AP_IDX_TROPHY)) and the shared #330 item sentence in its
// place. Self-gates on ctr_cfg_active() + podiumRewardID == STATIC_TROPHY, so a
// non-AP podium, a custom Trophy (STATIC_AP) and every other reward are no-ops.
// Call from the podium camera tick only while no menu obscures the scene.
void AP_TrophyPodiumCeremonyDraw(int x, int y);

// ── Content-plan cup podium presentation (A6-77, display-only) ──
// A won content-plan cup reuses the Trophy model for its podium
// (AP_ContentCupFinish). The finish arms this latch with the cup's Win
// location code; the podium gates and draws read it so the cup podium shows
// the cup's own check ("CUP WON" + the scouted item sentence) instead of the
// ordinary-Trophy presentation's "TROPHIES: n" and unrelated Trophy
// text. The camera clears the latch after podium exit. A fresh connect
// clears the location while keeping the cup heading visible until exit.
void AP_CupPodiumArm(long winCode);
int  AP_CupPodiumActive(void);
void AP_CupPodiumReset(void);
void AP_CupPodiumForgetReward(void);
void AP_ContentCupPodiumCeremonyDraw(int x, int y);

// 1 when the podium's STATIC_TROPHY model belongs to a trial track or Cortex
// Vortex rather than an ordinary retail trophy. Those reuse the model but have
// no prevLEV + ADV_REWARD_FIRST_TROPHY location, so #235 leaves them on the
// vanilla prize path. Reads the level we came from (gGT->prevLEV).
int AP_PodiumSpecialTrack(void);

// Issue #235 terminal work. CS_Podium_Prize_ThTick3 raises overlayTransition to
// 2, clears VEH_FREEZE_PODIUM and plays the completion FX when the ceremony
// ends. The AP ordinary-Trophy presentation births no prize thread, so the
// continue press calls AP_PodiumExitTerminalWork() after
// CS_DestroyPodium_StartDriving() to reproduce exactly that work once per
// podium. Every other podium still relies on its own prize thread, so the
// self-gating wrapper is a no-op there. AP_PodiumExitReset re-arms the one-shot
// latch when a podium is born (CS_Podium_FullScene_Init).
void AP_PodiumExitReset(int prizeOmitted);
void AP_PodiumExitTerminalWork(void);

// ── Local podium-skip option (issue #285) ──
// The "Skip Podium Ceremonies" client preference (config.ini + the in-game
// options menu), default OFF. AP_ShouldSkipPodium classifies the pending hub
// podium from the live mode words and reward id and applies the option; boss
// and cup podiums are never skippable, and a relic that would open Oxide's
// Final Challenge keeps STATIC_RELIC. AP_SkipPodium applies the decision:
// it clears gGT->podiumRewardID (NOFUNC) plus any stale count-up/freeze bits,
// so the hub returns exactly as after a watched ceremony. Call it AFTER the
// race's reward notification, before the hub load request.
int  AP_ShouldSkipPodium(int rewardId);
void AP_SkipPodium(int rewardId);
// With the same option on, an Adventure relic race that earned a new relic skips
// its results screen straight to the hub (ap_podium_skip_logic.h).
int  AP_RelicResultsSkipWanted(void);

// ── Relic-race live target ladder (issue #21) ──
// AP-active seeds replace the vanilla race-start tier selector (which reads
// the AP_ApplyItems-clobbered advProgress bits, so received Gold/Platinum
// items made a first attempt show the PLATINUM time). AP_RelicTargetInit runs
// at relic-race start (UI_Instance.c): it picks the highest tier still
// earnable on this track (location in seed + unchecked), fills the
// sdata->relicTime_* HUD digits, and returns 1 (0 = no slot_data, vanilla
// selector stands). A per-frame tick in AP_OnFrame steps the shown tier down
// when the race clock passes its time, holding at the lowest earnable tier.
// AP_RelicTargetTier is the current shown tier for the HUD label/colour pin
// (UI_Clock.c); -1 = ladder inactive (vanilla label path).
int AP_RelicTargetInit(int levelID);
#ifdef CTR_CUSTOM_TRACKS
void AP_RelicTargetRestore(const struct GameTracker *g);
#endif
int AP_RelicTargetTier(void);

// ── Post-goal credits roll: AP section (issue #117, display-only) ──
// Called once from CS_Credits_Init after the vanilla scroll is relocated.
// Returns a merged scroll (hand-authored AP credits section from
// ap_credits_data.h + a copy of the vanilla scroll) allocated in the same
// MEMPACK high-mem arena as the vanilla block, or origScroll unchanged when no
// AP config is active. CS_Credits_Init runs once per credits playthrough (only
// full level loads reach it; the 19 later dancer levels swap in via the
// LOAD_Hub path), so the section appears exactly once per roll.
char *AP_Credits_PrependScroll(char *origScroll);

// ── AP item feed (display-only) ──
// Feed of the AP items you receive and send. AP_FeedOnItemReceived queues one
// drained receipt (called once per item in the received-item drain loop; flags
// is the NetworkItem.flags metadata, used to colour the line by AP class, issue
// #195). AP_FeedConnectReset re-arms initial-inventory suppression on a fresh
// connect; AP_FeedEndDrain(n) primes the feed once that dump goes quiet.
//
// TWO draw surfaces, one shared queue and one shared tick: AP_FeedDrawHub from
// the hub UI pass (bottom-left, the shipped anchor) and AP_FeedDrawRace from the
// race HUD pass (issue #192, upper-left of the track view, 1P and unpaused
// only). RenderAllHUD never runs a hub and a race pass in the same frame, so the
// feed ages exactly once per frame either way. AP_HubFeedOn reflects the
// ap-config.txt "hub_feed=" toggle (default on) and now governs BOTH surfaces --
// the key keeps its name so existing ap-config.txt files keep working.
void AP_FeedOnItemReceived(long long item, int player, long long index, unsigned flags);
void AP_FeedConnectReset(void);
void AP_FeedEndDrain(int drainedThisFrame);
void AP_FeedDrawHub(void);
void AP_FeedHubPadTitle(int feedY);
void AP_FeedDrawRace(void);
// `lift`: pixels the fly-in's bottom bar is raised by a wrapped custom name (0 otherwise).
void AP_FeedDrawRaceIntro(int lift);
// The same feed on the end-of-race screens (results, cup standings), drawn a little
// higher so it clears the "PRESS X TO CONTINUE" prompt. Same 1P / unpaused gates.
void AP_FeedDrawResults(void);
int  AP_HubFeedOn(void);
void AP_FeedDiscardUnimportant(void);
// One trap-state notice (armed, incoming, active) on the same two surfaces, in the
// trap class colour. The trap scheduler owns the wording; this is only delivery,
// so trap presentation cannot drift from the item feed's look. trapSlot and
// trapSeq identify the trap copy (ev.slot and ev.seq of the scheduler event) and
// stage is an AP_FEED_TRAP_* value (ap_feed_lines_logic.h): a trap keeps one feed
// line that changes in place instead of adding a line per state.
void AP_FeedTrapLine(int effect, int trapSlot, unsigned int trapSeq, int stage, const char *text, int racing);
void AP_FeedTrapReissue(int effect, int oldSlot, unsigned oldSeq, int newSlot, unsigned newSeq);
// One-off client notice line in the received-item feed (orange).
void AP_FeedNoticeLine(const char *text);
// One DeathLink line (a received death applied, or ignored) on the same surfaces.
// ignored picks the softer colour. The DeathLink module owns the wording. Lines are
// cut at 28 characters so they stay clear of the minimap.
void AP_FeedDeathLinkLine(const char *text, int ignored);
// A3-17 unlock reasons: one feed line naming what a received item opened (a
// pad, a stage 2, a hub door, a shop shelf, a boss garage). AP_UnlockReasonsAfterItem
// runs at the end of each live receipt. Silent replay uses the batch snapshot.
// AP_UnlockReasonsEndDrain(n) runs before the drain and again after a batch
// or feed transition (pass the drained count): the quiet variant announces
// shop shelves only and silently rebases non-item changes; the post-drain
// variant also announces what the batch's deferred Wumpa credit opened.
void AP_UnlockReasonsAfterItem(void);
void AP_UnlockReasonsEndDrain(int drainedThisFrame);

// ── AP gate counters (received-item model, Option B) ──
// Adventure gates read these received-item-TYPE counts instead of AdvProgress
// location bits, so item fill (generic, high-end) no longer collides with the
// game's own location-bit grants. itemType = raw item index 0..14.
//
// Item-TYPE indices (item id = AP_ITEM_BASE + index). Mirrored in ap_items.h;
// declared here too so the gate sites (game/232/AH_*.c) can read them by name.
// Colour order 0=Red 1=Green 2=Blue 3=Yellow 4=Purple (matches the apworld).
#ifndef AP_IDX_TROPHY
#define AP_IDX_TROPHY        0
#define AP_IDX_SAPPHIRE      1
#define AP_IDX_GOLD          2
#define AP_IDX_PLATINUM      3
#define AP_IDX_TOKEN_RED     4  // tokens: 4..8 = R,G,B,Y,P
#define AP_IDX_GEM_RED       9  // gems:   9..13 = R,G,B,Y,P
#define AP_IDX_KEY          14
#define AP_ITEM_INDEX_COUNT 15
#endif

int AP_GateCount(int itemType);          // received count for one of the 15 item indices
int AP_GateCountForeign(int itemType);   // #85: foreign-only split (multiworld + starting inv)
// Verifier-only foreign/server-granted tally across the complete frozen 0.2.0
// item index space (0..189). Own-location items are deliberately excluded and
// are banked synchronously from scout+checked state by ap_verify.c.
int AP_VerifyForeignItemCount(int itemIndex);
int AP_VerifyForeignItemCodeCount(long long code);
// Useful grants call this before applying a weapon-backed effect. When
// itemsanity is active, Shield and Mask remain queued until their weapon unlock
// has arrived; ids outside the frozen itemsanity weapon set stay available.
int AP_ItemsanityWeaponAvailable(int heldItemID);
int AP_GateCountTokenColour(int colour); // colour 0..4 = R,G,B,Y,P -> token idx 4+colour
int AP_GateCountGemColour(int colour);   // colour 0..4 = R,G,B,Y,P -> gem   idx 9+colour

// ── any-of aggregate counters (requirement_specificity = any_of) ──
// Sum the received counts across a whole item TYPE, for the type 6/7/8 gates.
int AP_GateCountTokenSum(void); // all 5 token colours (idx 4..8)
int AP_GateCountRelicSum(void); // all 3 relic tiers  (idx 1..3 = Sapphire+Gold+Platinum)
int AP_GateCountRelicTier(int colour); // type-4 tier: 0=Sapphire,1=Gold,2=Platinum; -1=Sapphire
int AP_GateCountGemSum(void);   // all 5 gem colours  (idx 9..13)

// Oxide's Final Challenge door gate (issue #23). Reads ctr_cfg.oxide_final_unlock
// (mode) + ctr_cfg.oxide_final_count against the received relic-tier counts:
//   sapphire/gold/platinum -> that tier >= count
//   any    -> any single tier >= count      total -> Sapphire+Gold+Platinum >= count
// Relic tiers are INDEPENDENT (no downward hierarchy) -- matches the apworld
// completion condition exactly. When slot_data is absent, falls back to the
// Phase-1 vanilla rule (18 Sapphire). Returns non-zero when the door should open.
int AP_OxideFinalOpen(void);
int AP_OxideFinalVenueReady(void);
// Issue #377: go mode for Oxide's Final Challenge (see ap/ap_oxide_cutscene.h),
// and the once-per-seed scene decision the three scene sites and the podium-skip
// keep rule share (ap/ap_oxide_scene.c). `vanillaRelics` is the caller's retail
// relic count, used only without slot_data.
int AP_OxideFinalGoMode(void);
int AP_OxideFinalSceneReady(int vanillaRelics);
// Call where the Oxide relic scene index is actually selected.
void AP_OxideFinalSceneMarkPlayed(void);
// Issue #377: local "Skip Cutscenes" option (ap/ap_podium_skip.c).
int AP_SkipCutscenes(void);
// Issue #377: the boss-door scene after a Trophy podium plays once per hub per
// seed (ap/ap_boss_door_scene.c). `hub` is levelID - N_SANITY_BEACH (0..3).
// Ready is consulted with slot_data active only; MarkPlayed records the hub
// once the podium hands over to the scene, watched or skipped.
int AP_BossDoorSceneReady(int hub);
void AP_BossDoorSceneMarkPlayed(int hub);
int AP_OxideFinalVenueEntryReady(void);

// Persistent on-screen warning drawn on the adventure hub when the connected
// seed's slot_data schema is NEWER than this build understands (issue #8;
// ctr_cfg.schema_newer). Self-gates; a no-op on matching/older seeds.
void AP_DrawSchemaWarning(void);

// ── Pair-version update notice (issue #150) ──
// INFORMATIONAL notice shown when the connected seed's ctr_options.world_version
// is a HIGHER pair version than this build's CTR_AP_VERSION -- i.e. a newer
// client/apworld pair exists. Nothing about the session is broken by this, so it
// draws in ORANGE and is deliberately NOT the RED schema banner above (RED means
// a compatibility break). Zero network: the whole test is the seed's own string
// against the compiled one. Both draws self-gate -- no slot_data, an absent /
// unparseable version, an equal or older seed, or [Archipelago] update_check =
// false and they are no-ops.
//
// Title screen (game/230/MM_MenuFlow.c): ONE line, no version numbers -- it only
// announces that an update exists. Shown once per pair version, remembered across
// sessions in [State] update_last_seen so the same version never nags twice.
void AP_DrawTitleUpdateNotice(uint32_t *ot);
// "ARCHIPELAGO" under the title banner; caller gates on the settled title.
void AP_DrawTitleArchipelagoLine(uint32_t *ot);
// OPTIONS > Connection status area (game/230/MM_ConfigMenu.c): the PERSISTENT and
// DETAILED surface -- it carries the seed's version and this client's, and it
// ignores update_last_seen, so a player who saw the title line can always come
// here to find out which version the seed wants. Draws its lines centred on
// `centreX` starting at `y`, `spacing` apart.
void AP_DrawConnUpdateNotice(uint32_t *ot, int centreX, int y, int spacing);
// True while the detailed Connection-screen update notice owns the footer.
int AP_ConnUpdateNoticeActive(void);

// ── Seed completability verification (ap_verify.c) ──
// Typed requirement comparator against an arbitrary counts array (15 AP_IDX_*
// slots). The single source of truth for requirement semantics: AP_BossReqMet
// delegates here with the live tallies; the verify sweep passes simulated ones.
int AP_ReqMetCounts(const ctr_req *r, const int *counts);

// Content-plan pad entry (#463): the one live evaluator of a pad's hub Key floor
// plus its manual stage-1 rule (ap_content_pad_open over the received tallies).
// Pad state, the capture and final load gates, the tracker launch and the
// pad text all call this, so they cannot disagree.
int AP_ContentPadOpen(const ctr_content_pad *pad);
int AP_ContentPadRacerMet(const ctr_content_pad *pad);
// Owned count for the pad's manual rule (0 when it has none).
int AP_ContentPadRuleOwned(const ctr_content_pad *pad);
// Track modes (#133 PR 3): the pad is open and the mode's stage is met
// (ap_content_mode_open over the received tallies). The mode selector, the
// race-start gate, pad state and the pad text all call this.
int AP_ContentModeOpen(const ctr_content_pad *pad, int mode);
// Owned count for the pad's second-stage rule (0 when it has none).
int AP_ContentStage2Owned(const ctr_content_pad *pad);
// Server checked-state of one content-plan code (ap_content_checked_fn).
int AP_ContentCodeChecked(int64_t code);
// The pad's mode selector rows over the received tallies and the server's
// checked set (ap_content_selector_build). Returns the number of open rows.
int AP_ContentSelectorBuild(const ctr_content_pad *pad, ap_content_selector *out);
// AP_PadState of an open or locked content-plan track pad (ap_content_track_pad_state).
int AP_ContentTrackPadState(const ctr_content_pad *pad);
// One generator row 6: the pad's race type menu, the selector setting in force,
// the number on its AP BOXES LEFT line, and whether a race on this pad can still
// serve a Hit Character or Itemsanity use (ap_hooks_pads.c).
void AP_ContentMenuRows(const ctr_content_pad *pad, ap_rs_rows *rows);
int AP_RaceTypeSelectorSetting(void);
int AP_ContentBoxesLine(const ctr_content_pad *pad);
int AP_ContentPadPlainLeft(const ctr_content_pad *pad);
int AP_ContentPadPickupsLeft(const ctr_content_pad *pad);
enum { AP_PAD_SHARED_WUMPA, AP_PAD_SHARED_ITEMSANITY, AP_PAD_SHARED_HIT };
#define AP_PAD_SHARED_CHECKS_MAX (1 + 22 + CTR_CFG_HIT_CHARACTER_COUNT)
typedef struct {
	int64_t code;
	int family;
} ap_pad_shared_check;
int AP_ContentPadSharedChecks(const ctr_content_pad *pad, unsigned modes, ap_pad_shared_check *out);
int AP_ContentCupLegSharedChecks(const ctr_content_pad *pad, int leg, ap_pad_shared_check *out);
static inline int AP_ContentCupPadHitDestination(const ctr_content_pad *pad)
{
	return pad->gem_cup ? pad->gem_cup : CTR_CFG_HIT_CONTENT_CUP_DEST + pad->cup_index;
}
void AP_ContentLogMenu(const ctr_content_pad *pad, const ap_rs_rows *rows, int decision);

// Per-frame verdict tick + the solo-seed "not completable" banner (drawn at the
// AP_DrawSchemaWarning call sites). Full contract in ap_verify.h.
void AP_VerifyOnFrame(void);
void AP_DrawVerifyWarning(void);

#ifdef CTR_CUSTOM_TRACKS
// Alpha6 manager-light state shared by OPTIONS > Custom Content, connect-time
// seed preflight, and the Gem Cup entry gate.
const struct CustomTrackManagerStatus *AP_CustomContentStatus(void);
// The package the Custom Content page shows, downloads and exports: the
// connected seed's exact profile, otherwise the current Baby T Park release.
const struct CustomTrackManagerPackage *AP_CustomContentPackage(void);
int AP_StandaloneRaceActive(void);
// The win set of the running content-plan race (one generator row 6,
// ap_hooks_race.c): the checks `win_logic` decides its stakes from. Returns -1
// when no content-plan race on its pad's route is running.
int AP_ContentWinSet(long set[AP_WS_WINSET_MAX]);
// Content-plan podium identity of the running Trophy Race, or -1 (#133 PR 3b).
int AP_StandalonePodiumTrack(void);
int AP_NotifyStandaloneRace(void);
// Relic Race result of a content-plan standalone race (#133 PR 3): sends the
// tiers the time reaches against the track's own targets. Returns the number
// of tiers sent.
int AP_NotifyStandaloneRelic(int raceTime);
// Pad display identity of the running standalone race's CTR Challenge, or -1.
int AP_StandaloneCtrBit(void);
// The running standalone Relic Race's target for a tier, or -1 when no
// content-plan Relic Race is running.
int AP_StandaloneRelicTarget(int tier);
// The running content-plan Relic Race's tier code; -2 when none is running.
long AP_StandaloneRelicCode(int tier);
// Stage the content-plan race for one of the pad's modes (AP_CONTENT_MODE_*).
// Returns the host LevelID to load, or -1 when the mode's gate or the
// package refuses the entry.
int AP_ContentPreparePad(int physicalPad, int mode);
int AP_ContentPadReady(int physicalPad);
// The weapon crates (x, y, z, Y turn, instance-table order) of a package's
// verified MAIN pair, read from its LEV on disk, for the Item Boxes of a merged
// Relic Race (relic_files) whose served LEV is the relic pair. Returns the
// crate count and a malloc'd array the caller frees, or -1 when the main pair
// is not installed, does not match the seed's pins or cannot be read.
long AP_ContentMainWeaponCrates(int packageIndex, short (**out)[4]);
// Content-plan cups (#133 PR 5, ap_hooks_custom_content.c): the running
// cup's pad and leg, its standings name and hub-return pad, the next leg's
// load, the leg results (Cup Leg Victory, sweep record) and the cup's end.
struct GameTracker;
const ctr_content_pad *AP_ContentCupPad(void);
int AP_ContentCupLeg(void);
const char *AP_ContentCupName(void);
const char *AP_ContentCupTrackName(void);
const char *AP_ContentRaceDisplayName(void);
int AP_ContentCupPadLevel(void);
int AP_ContentCupNextLeg(int leg, int *outLaps);
void AP_ContentCupEnter(void);
void AP_ContentCupOnLevelStart(void);
void AP_ContentCupOnLoadRequested(int level);
void AP_ContentCupLegResult(struct GameTracker *gGT);
int AP_ContentCupFinish(struct GameTracker *gGT, int won);
// Hit Character on content plans (#133 PR 5b): a content-plan cup draws its
// frozen field from 200 + its name index (-1 when no content-plan cup runs).
int AP_ContentCupHitDestination(void);
// Boss cups (#133 PR 6b): the running boss cup's garage (-1 none), its leg's
// certified restart point count, garage entry staging (-2 no cup, -1 refused,
// else the level to load) and the return to the garage.
int AP_ContentGarageCupRunning(void);
int AP_ContentGarageCupReady(int garage);
int AP_ContentGarageCupLegPoints(void);
int AP_ContentGarageCupPrepare(int garage);
int AP_ContentGarageCupReturn(struct GameTracker *gGT, int garage);
int AP_CustomContentSeedSelected(void);
int AP_CustomContentRequired(void);
void AP_CustomContentRescan(void);
void AP_CustomContentVerify(void);
int AP_CustomContentDownloadStart(void);
int AP_CustomContentDownloadStatus(char *detail, int detailBytes);
int AP_CustomContentGateEventEntry(int forceVerify);
void AP_DrawCustomContentWarning(void);
#endif
#ifdef CTR_CUSTOM_PACKAGES
// May the Arcade custom pages start a package race now? The box authoring
// download never joins a room (ap_net_init), so there this is "no seed". The
// player client may also start one in a room, see AP_ArcadeHoldsRoom.
int AP_CustomOfflineLaunchAllowed(void);
// A line for the start panel in a room, "" outside one.
const char *AP_CustomOfflineRoomNote(void);
// A custom Arcade race is running in this client. Nothing it does reaches the
// room, and received items stay queued until it ends. Checks earned before the
// race (held offline, a shop purchase) may still go out on their own paths.
int AP_ArcadeHoldsRoom(void);
#else
#define AP_ArcadeHoldsRoom() 0
#endif

// Append a line to the AP debug log (forwards to the module's AP_AppendLog).
// Exposed so the game-side gate files (game/232/AH_*.c) can emit confirmation
// lines -- e.g. AH_WarpPad_LInB logs each pad whose destination was remapped.
void AP_LogLine(const char *msg);


// Emit one AP item-box location check (#109). Lives here rather than in
// ap_boxes.c so every optional location class routes through the one #176
// emitter, with its absent-code guard, checked-state guard and diagnostic line.
void AP_EmitBoxCheck(int levelID, int slot, long code);

// 1 if Aku Aku mask hints should be SKIPPED. Read once from ap-config.txt
// (line "skip_hints=1") at connect. Honoured at the single choke point
// MainFrame_RequestMaskHint (#ifdef CTR_AP) by early-returning, so no hint is
// ever armed. Default 0 (hints behave normally). QoL / testing convenience;
// later the apworld can write this value into ap-config.txt from a YAML option.
int AP_SkipHints(void);

// 1 if the hub-map "Raceable" two-tone flicker (state 2 GREEN) is enabled.
// Default 1; set to 0 by ap-config.txt "map_flash=0" for a static GREEN. Read by
// AH_Map_Warppads (#ifdef CTR_AP). Part of the Warp-Pad State Model v2.
int AP_MapFlashOn(void);

// ── In-game connection manager (see game/230/MM_ConfigMenu.c) ──
// Tear down any existing apclientpp client and re-dial with these connection
// settings (the menu's "Connect" action). Only safe from the main menu, where no
// item is in flight and no adventure state depends on the live socket -- the menu
// is reachable only from there by construction, so no mid-session teardown occurs.
void AP_Net_Reconnect(const char *uri, const char *slot, const char *password);

// One-line connection status for the menu's status row ("Not connected" /
// "Connecting..." / "Connected" / "Error: <reason>" / "Auto-retry stopped,
// press Connect" when the pre-connect attempt budget is exhausted). Points at a
// static buffer.
const char *AP_Net_StatusLine(void);

// Graceful client teardown before process exit (main-menu QUIT row, #211): the
// same close-and-forget half of AP_Net_Reconnect, without the re-dial. Safe to
// call even if never connected (ap_net_shutdown() no-ops on a null client).
void AP_Net_Shutdown(void);
void AP_Net_LeaveSave(void);

#if defined(CTR_CUSTOM_TRACKS) && defined(CTR_CUSTOM_PACKAGES)
// Join the verifier before exit() can destroy the manifest cache or OpenSSL.
// Safe to repeat from Platform_Shutdown. Normal room changes only cancel.
void AP_ContentShutdownPreflight(void);
#endif

// Clean exit: flush the background file writer (bounded wait) and close the
// ctr-ap.log handle. Called from Platform_Shutdown.
void AP_ShutdownFiles(void);

// Discord Rich Presence (#366, ap/ap_discord.c). OnFrame is called from
// AP_OnFrame and does nothing until the "Discord Status" option is switched on;
// Shutdown clears the activity on a clean exit (bounded wait, no-op if the
// option was never on). Called from Platform_Shutdown.
void AP_Discord_OnFrame(struct GameTracker *gGT);
void AP_Discord_Shutdown(void);

// 1 if the exhaust-fire retention tweak is enabled (keep power-slide fire
// visible while holding reserves). Default 0; set by ap-config.txt
// "hud_reserves_fx=1". Read by VehFire_Increment (#ifdef CTR_AP). Visual only;
// bundled with the ported ReservesMeter HUD.
int AP_HudReservesFx(void);

// 1 if the numpad DEV hotkeys are enabled: trap test-fire keys Numpad 1-6
// (ap_traps.c) and the Shortcutless toggle/mark keys Numpad 7-8 (ap_shortcut.c).
// Default 0 -- the keys are DEAD in normal play, so a stray numpad press (e.g.
// typing the port on the connection screen with NumLock on, issue #16) can
// never reach test machinery. Set ap-config.txt "dev_keys=1" for a dev session.
int AP_DevKeysEnabled(void);

// ── AI-difficulty preset (option-sync pattern) ──
// The selected AI-difficulty as a raw engine difficulty VALUE (0 = vanilla; the
// presets are 0x50/0xA0/0xF0/0x140/0x280). Applied by BOTS_Adv_AdjustDifficulty at
// race start, which OVERRIDES the computed difficulty with this value (mirroring
// the reference AdvDifficulty module). Sourced from the local config value (which
// the connect-time pull mirrors from the per-slot data-storage override / slot_data
// default). COMFORT ONLY -- generation never depends on it, and it re-reads every
// race start so a mid-seed change takes effect next race.
int  AP_AiDifficultyValue(void);

// Push the current local difficulty to the per-slot data-storage override (key
// "ctr_difficulty_<slot>") so it persists across sessions/devices. No-op when not
// connected. Called from the options menu on exit (see game/230/MM_ConfigMenu.c).
void AP_AiDifficultyCommit(void);

// ── Reward glow (display model revised by #212) ──
// Model id to DISPLAY in a warp-pad prize slot, for the location identified by
// its AdvProgress global bit (= word*32 + bit) on the pad's DESTINATION track.
// Returns the model of the AP item actually placed at that location, per the
// warp-pad glow matrix recorded in ap_reward_policy.h:
//   * a base-game CTR reward (trophy / relic / token / gem / key) -> its own
//     category model, whether it is MINE or another CTR PLAYER's (the peer's
//     copy is ghost-rendered rather than re-modelled -- AP_WarpPadRewardGhost);
//   * a CTR PROGRESSION item with no vanilla model of its own (the capability
//     ladder, weapon unlocks, character unlocks, letters, Gas Pedal) ->
//     STATIC_CRYSTAL, mine solid and a peer's ghosted the same way (#219). Only
//     while a crystal model is actually parked (ap_retail_crystal.c); without
//     one these fall back to the marker below;
//   * everything else, mine or anyone's (traps, comfort items, wumpa packages,
//     any apworld-invented item, and every item of another GAME) ->
//     STATIC_AP, the Archipelago-logo marker.
// The generic white gem is retired and is never returned any more.
// Returns -1 when not connected, not yet scouted, the bit is not a checkable
// location, or the marker model is not registered yet, so the caller keeps the
// placeholder model. Used by AH_WarpPad_LInB (#ifdef CTR_AP).
int AP_WarpPadRewardModel(int globalBit);

// 1 when the scouted reward here belongs to another CTR PLAYER and keeps a model
// of its own -- base-game reward or progression crystal -- so it renders
// TRANSLUCENT (#212 point 2, the time-trial ghost treatment). 0 for own rewards,
// for marker items and for anything unresolved.
// The caller must zero colorRGBA on this path -- see the ghost block in
// AH_WarpPad_ThTick for why the ghost writer requires it.
int AP_WarpPadRewardGhost(int globalBit);

// Translucency for a ghosted peer reward, as the GTE's IR0 interpolation factor.
// Vanilla's time-trial ghost writes this exact value as a bare literal
// (GhostReplay.c:83, `inst->alphaScale = 0xa00`) and never names it, so this is
// a deliberately documented MIRROR of that line rather than a second definition
// of a constant that already has a name: change one and change the other only if
// pad ghosts are meant to differ from kart ghosts.
#define AP_PAD_GHOST_ALPHA 0xa00

// Reward-glow TINT. Vanilla renders every relic tier the same blue, so a glow
// advertising a Sapphire / Gold / Platinum relic looked identical. Returns a
// tier-specific packed colorRGBA for an OWN relic scouted at this location; the
// vanilla crystal purple for an OWN progression crystal (#219); the
// AP classification colour (or the one uniform "surprise" colour, when the seed
// sets ctr_options.ap_item_type_colors = 0) for an Archipelago-logo marker; or 0
// to keep the caller's default colour (own gem/trophy/token/key, ghosted peer
// rewards, unscouted). Caller applies it to relic + gem + marker models.
int AP_WarpPadRewardTint(int globalBit);

// Re-present a token/challenge ceremony prop with the scouted reward at this
// location. Returns 0 when the vanilla token must remain as the safe fallback.
int AP_CeremonyRewardProp(struct Instance *prop, int globalBit);

// Fixed-point ceremony scale multiplier for the resolved reward (0x1000 = 1x).
int AP_WarpPadRewardScale(int globalBit);

// ── Requirement-hologram relic tint (closed pad) ──
// The relic icon shown on a LOCKED pad advertises that pad's relic REQUIREMENT.
// Vanilla renders it in one blue; the reward-glow rework cycles it through the 3
// tiers so an AnyRelic req reads as "any tier". A specific-tier req (schema-4
// type 4) must instead pin THAT tier's tint. LInB owns the physical-pad/stage
// selection that decides which requirement a pad shows, so it records the shown
// req's tint tier here; AH_WarpPad_ThTick (destination-keyed, must not re-run
// that selection) reads it back keyed by the physical pad.
//
// AP_ReqRelicTintTier maps a resolved requirement to that tier: 0/1/2 =
// Sapphire/Gold/Platinum for a type-4 req (legacy colour -1 = Sapphire, matching
// AP_GateCountRelicTier); any other type -- including AnyRelic (type 7) -- returns
// a negative value meaning "keep the sapphire->gold->platinum cycle".
int AP_ReqRelicTintTier(const ctr_req *r);

// Record / read the tint tier for a physical pad's closed-req relic hologram.
// physLevelID is the PHYSICAL pad LevelID (0..27 warp pads, 100..104 gem cups).
// A negative stored value (the default, and what unknown pads return) means cycle.
void AP_SetWarpReqRelicTint(int physLevelID, int tier);
int  AP_WarpReqRelicTint(int physLevelID);

// ── Requirement-hologram gem colour (closed pad) ── the gem sibling of the
// relic-tint machinery above. A specific-colour gem requirement (type 5) must
// pin its ONE colour on the closed-pad gem hologram -- the vanilla 5-colour
// cycle made a "1x Blue Gem" gate read as "any 1 gem" (live confusion,
// 2026-07-15 playtest). Only a genuine AnyGem req (type 8) keeps the cycle.
// AP_ReqGemColour maps a resolved requirement to its gem colour index (0..4 =
// R,G,B,Y,P, straight onto data.AdvCups[]); any other type -- including AnyGem
// -- returns negative meaning "keep the colour cycle".
int  AP_ReqGemColour(const ctr_req *r);
void AP_SetWarpReqGemColour(int physLevelID, int colour);
int  AP_WarpReqGemColour(int physLevelID);

// ── Requirement-icon token colour (closed pad) ── the token sibling (issue
// #19): the icon-birth cup-index clamp made every non-cup token gate read as
// Red (a "1x Purple CTR Token" gate shown as a red token, live report
// 2026-07-16). AP_ReqTokenColour maps a resolved requirement to 0..4 = R,G,B,
// Y,P (specific-colour type 3, straight onto data.AdvCups[]), -1 = cycle all
// five (AnyToken type 6), or -2 = no resolved token requirement -> the display
// leaves the birth colour alone (a vanilla cup pad's token icon is a FIXED cup
// colour, so no-opinion must be distinct from cycle).
int  AP_ReqTokenColour(const ctr_req *r);
void AP_SetWarpReqTokenColour(int physLevelID, int colour);
int  AP_WarpReqTokenColour(int physLevelID);

// Colour index (0..4 = R,G,B,Y,P) of the OWN Gem scouted at this location, or
// -1 when the scout is not an own gem. The gem model has NO useful unmodulated
// colour -- at colorRGBA 0 it renders near-black (the specular sibling of the
// black-key bug; vanilla always modulates gems, e.g. CS_Podium via
// data.AdvCups[cup].color). The reward glow therefore tints an OWN gem by the
// scouted item's colour; same data.AdvCups mapping as tokens.
int AP_WarpPadRewardGemColour(int globalBit);

// Colour index (0..4 = R,G,B,Y,P) of the OWN CTR Token scouted at this location,
// or -1 when the scout is not an own token (foreign / unscouted / other
// category). The reward glow must tint a token model by the SCOUTED ITEM's
// colour, not the destination track's vanilla token group -- under item shuffle
// a Blue CTR Token can sit at a location whose vanilla token is Yellow. The
// index maps directly onto data.AdvCups[] (same R,G,B,Y,P order). Caller falls
// back to the vanilla token group on -1 (unscouted placeholder).
int AP_WarpPadRewardTokenColour(int globalBit);

// Spoiler Items (#459 ruling, 2026-10-28): turn one warp pad prize slot into
// the neutral Archipelago marker a pad shows while Warp Pad Preview is missing.
// The marker wears the uniform surprise colour whatever the seed's
// ap_item_type_colors says, so it names no item, class or count. Returns 0 and
// leaves the instance alone when the marker model is not parked.
int AP_WarpPadNeutralMarkerReady(void);
int AP_WarpPadShowNeutralMarker(struct Instance *prize);

// 1 if the AP location at `globalBit` (= word*32+bit) has been CHECKED on the
// server for our own slot. Use this -- NOT CHECK_ADV_BIT on the AdvProgress bits
// -- to ask "has the player completed this location" in AP mode: AP_ApplyItems
// clears any location bit not backed by a received item every frame, so the raw
// bit can't reflect a local win. Returns 0 if not a checkable bit / not connected.
int AP_LocationCheckedByBit(int globalBit);
// Checks can be earned in Adventure and relic races, with the banking mode gate.
int AP_LocationChecksAllowed(void);
int AP_LetterAvailable(int track, int letter);
// Cortex Vortex letter availability for a caller outside the race, such as the
// hub tracker: AP_LetterAvailable only reads that track while it is loaded.
int AP_CortexLetterAvailableForTracker(int letter);
long AP_LetterLocation(int track, int letter);
void AP_LetterCollected(int track, int letter);
void AP_LetterUnavailableTouched(int track, int letter);
int AP_LettersRequiredMet(int track);
int AP_DoorHistoryOpen(int level, int door);
int AP_DoorHistoryReady(void);
int AP_DoorHistoryEnabled(void);
void AP_DoorHistoryRecord(int level, int door);
void AP_DoorHistoryReconcile(int level, int door);
int AP_LettersRequiredCount(int track);
int AP_LetterTokenEarned(int track, int didWin, int collected);
void AP_WumpaReachedTen(struct Driver *driver);
// #249 banking (ap_wumpa.c): fruit past 10 for the local player, and the fruit
// held at the race-finished edge, once per attempt.
int AP_WumpaRaceModify(struct Driver *driver, int delta);
int AP_WumpaRaceCount(struct Driver *driver);
void AP_WumpaDrawRaceBank(struct Driver *driver, int x, int y);
void AP_WumpaOnRaceFinish(struct Driver *driver, int wasHuman, int held);
// #249: bank outside-race AP fruit covered by the last effect-marker write
// (ap_hooks_received.c calls it right after that write).
void AP_WumpaCommitReceived(void);
// #249 hub counter: balance and lifetime banked total in a 1P hub (decision 20).
void AP_WumpaDrawHub(void);
// #249 tracker: the hub's "shop slots left" line (decision 21); 0 = none.
int AP_WumpaShopHubTrackerLine(int level, char *out, int cap);
// #249 shop page (ap_wumpa_shop_ui.c, rows in ap_wumpa_shop_menu.h).
// PrepareGreenMenu picks the green load/save rows before the save screen
// shows them, WUMPA SHOP first; GreenMenuRow maps a chosen row to its retail
// row (opening the shop returns AP_WSHOP_GREEN_HANDLED); GreenExitRow is that
// menu's EXIT row; MenuFrame owns input and drawing while the page is open.
struct RectMenu;
int AP_WumpaShopRowShown(void);
void AP_WumpaShopPrepareGreenMenu(struct RectMenu *menu);
int AP_WumpaShopGreenMenuRow(struct RectMenu *menu, int row);
int AP_WumpaShopGreenExitRow(const struct RectMenu *menu);
int AP_WumpaShopMenuFrame(void);
int AP_WumpaShopPageOpen(void);
void AP_WumpaShopClosePage(void);
// A4-58 hub save box (ap_hub_savebox.c, decisions in ap_hub_savebox_logic.h):
// MayOpenNow refuses the save screen while a load or an AP hub move is
// pending; CloseForLoad closes the box when a load from a hub starts.
int AP_HubSaveBoxMayOpenNow(void);
void AP_HubSaveBoxCloseForLoad(void);

// Hit Character encounters (schema 16, ticket 06): send one parsed Hit location
// through the shared class-check path (per-seed membership + server-checked
// dedup + sent-item feed). A thin wrapper because AP_EmitClassCheck is static to
// the unity translation unit; ap/ap_hit_encounter.c calls this.
int AP_EmitHitCharacterCheck(long code);

// Relic Race perfect check (issue #49). Called from RR_EndEvent_UnlockAward
// (game/223.c) at every relic race end, before the retail relic loop and the
// Cortex Vortex early return. Sends the seed's perfect code for the raced track
// when every time crate was broken; observes the #286 forced-loss latch through
// AP_RESULT_PRODUCER_RELIC_PERFECT. Never changes relic presentation or award.
void AP_NotifyRelicPerfect(void);

// 1 if the AP location at `globalBit` is a REAL location this SEED (present in
// AP's own missing/checked location set for our slot -- see ap_net_location_exists).
// AP_LookupLocationCode alone is NOT enough to answer this: it resolves against the
// compile-time 101/112-name SUPERSET table, which is seed-independent, so it stays
// >= 0 even for a relic Time Trial this particular seed never created (issue
// #171/#28 R1: a below-count tier is removed, not pinned). Use this wherever a
// per-seed "does this check exist at all" answer is needed -- the location-send
// guard (AP_NotifyAdvReward) and every glow/notice enumerator
// (AP_WarpPadUncollectedBits, AP_PadUncollectedBits) -- so a removed slot is never
// sent, and never advertised as an outstanding check. Returns 0 if not a checkable
// bit / not connected.
int AP_LocationExistsByBit(int globalBit);

// Itemsanity (#145): use-time check emission and receive-gated roulette.
// The filters are local-player and active-seed safe; inactive/absent seeds and
// nonlocal drivers receive the vanilla roll unchanged.
// AP_ItemsanityOnUse takes the driver's own held id at the circle-press choke
// point, never the folded fire-time weapon id. AP_ItemsanitySubstituteOwned
// keeps vanilla's downstream item rewrites inside the received set, and never
// re-issues Warpball or Missile x3, whose one-at-a-time and two-holder caps are
// the rewrites it is standing inside.
// AP_ItemsanityUnlockedPool selects local active Adventure boss/crystal rolls:
// A4-12 uses every received weapon and skips the retail player catch-up block.
// AP_ItemsanityFilterCrystalGrant replaces the fixed arena item with that pool,
// without the empty-crate fruit. AP_ItemsanityBossAssist retains the legacy
// ownership guard for callers outside the unlocked-pool path.
void AP_ItemsanityOnUse(struct Driver *driver, int heldItemID);
int AP_ItemsanityFilterRoll(struct Driver *driver, int rolled, unsigned roll,
                            const unsigned char *table, int tableCount);
int AP_ItemsanityUnlockedPool(struct Driver *driver);
int AP_ItemsanityFilterCrystalGrant(struct Driver *driver, int proposed, unsigned roll);
int AP_TrapRerollFilterArena(struct Driver *driver, int rolled, unsigned roll);
int AP_ItemsanitySubstituteOwned(struct Driver *driver, int proposed,
                                 unsigned roll, const unsigned char *table,
                                 int tableCount);
int AP_ItemsanityBossAssist(struct Driver *driver, int proposed, int rolled);

// Item Reroll (#280): when the roll that resolves a trap-started roulette lands
// on the very weapon the trap threw away, substitute a different owned one.
// Returns the roll unchanged when no reroll is in flight, when the driver is not
// the local player, or when the pool holds no eligible alternative. Consumes no
// RNG draw and grants no Wumpa; it never widens the received weapon set.
int AP_TrapRerollFilter(struct Driver *driver, int rolled, unsigned roll);

// Merged relic-tier ownership for `globalBit` (must be one of the 54 Sapphire/
// Gold/Platinum Time Trial bits, 22..75) -- the package-3 (#28 R1) local-grant
// answer to "does the player own this specific tier on this track". Two disjoint
// sources, selected by whether the slot exists this seed:
//   - REAL this seed (AP_LocationExistsByBit true): server truth,
//     AP_LocationCheckedByBit -- unaffected by local-grant, exactly as before.
//   - REMOVED this seed (a below-count tier, #171/#28 R1): there is no AP
//     location to ask, so the raw AdvProgress bit IS the record -- set once by
//     the grant site's own UNLOCK_ADV_BIT and never touched again by
//     AP_ApplyItems (see its own local-grant skip), so it persists exactly like
//     a vanilla flag (survives ticks, reconnects, and save/load) with zero AP
//     meaning: it never derives from or feeds ap_recv_count / any gate.
// Returns 0 for a bit outside the relic ranges (defensive; callers only pass
// relic bits) or when not connected.
int AP_RelicRewardOwnedByBit(int globalBit);

// ── Reward-glow uncollected enumeration ──
// Fill `outBits` (capacity `cap`) with the still-UNCOLLECTED (unchecked) AP reward
// locations of race track `destLevelID` (0..15), in fixed tier order: Trophy
// +0x06, Sapphire +0x16, Gold +0x28, Platinum +0x3a, CTR Token +0x4c. Returns the
// count written (0..5). "Collected" is decided ONLY by AP checked-state (the
// server's set), never by CHECK_ADV_BIT / modelIndex (which AP_ApplyItems clears
// every frame). Tiers absent from this seed's location table are skipped. Returns
// 0 for a non-race destination or when all tiers are checked. The warp-pad glow
// (AH_WarpPad_LInB / _ThTick, #ifdef CTR_AP) drives its model/tint/visibility and
// the multi-reward cycle entirely off this list -- fully decoupled from the
// vanilla pad-state machine.
int AP_WarpPadUncollectedBits(int destLevelID, int *outBits, int cap);

// ── Content-plan pad state and display ──
// Schema-10 standalone race identities for Slide Coliseum and Turbo Track.
// These locations have no AdvProgress bit and must never use levelID arithmetic.
int AP_TrialTrackConfigured(int levelID);
int AP_TrialTrackLocationChecked(int levelID, int challenge);
// 1 when a trial destination (16/17) can serve its CTR Challenge: Trophy+CTR
// mode, a placed CTR Challenge location and loaded retail letter assets.
// Pad lifecycle, glow and the trial entry route all key off this.
int AP_TrialChallengeServable(int destLevelID);
void AP_NotifyTrialTrackRace(int levelID, int challenge);
#include "ap_race_structure_logic.h"
// ctr_first on content plans (ap_hooks_race.c). PodiumCtrFirst: a CTR Challenge
// on this podium track earns its rungs (decision 14). CtrFirstPlace: first place
// in such a race pays the Trophy Race check.
int AP_RaceStructurePodiumCtrFirst(int podiumTrack);
void AP_ContentCtrFirstPlace(void);

// ── Cortex Vortex pad track (schema 15, virtual destination 110) ──
// AP_CortexTrackActive is THE identity question every LevelID-13 consumer asks
// before reading an Oxide Station identity: 1 while the level on screen is the
// Cortex Vortex pad track or a Cortex Vortex Gem Cup leg (never Oxide 1/2,
// never the Oxide Station pad). Slots are the AP_CV_SLOT_* values in
// ap_cortex_track.h; AP_CortexTrackBit is the process-local pseudo-bit the
// bit-keyed glow/ceremony helpers resolve to that slot's wire code.
#define AP_CORTEX_DEST 110
int AP_CortexTrackActive(void);
int AP_CortexTrackBit(int slot);
int AP_CortexTrackChecked(int slot);
// Warp pad / cup leg load resolution: maps destination 110 to host level 13 and
// selects the serving state for that request; every other destination is
// returned unchanged and explicitly selected as retail.
int AP_CortexTrackPrepareLoad(int destLevelID);
// Entry gate for a pad or cup that leads to 110. forceVerify re-hashes the pair.
int AP_CortexTrackEntryReady(int forceVerify);
// Results: trophy (token=0) or CTR token (token=1) race on the pad track, and
// the relic award from a bonus-adjusted race time. Direct codes only.
void AP_NotifyCortexTrackRace(int token);
void AP_CortexTrackRelicAward(int raceTime);
// Relic target for levelID/tier, the package-owned table while Cortex Vortex
// is active and data.RelicTime otherwise.
int AP_RelicTimeFor(int levelID, int tier);
// "CORTEX VORTEX" while active, else NULL (use the level's own name).
const char *AP_CortexTrackDisplayName(void);

// Plan-owned reward pseudo-bits, including each cup's track checks.
// The state/tracker enumeration includes every unchecked location, even when
// its mode is locked behind stage 2. IDs here are physical pad IDs.
#ifndef CTR_CUSTOM_TRACKS
#define AP_PODIUM_PSEUDO_BASE 0x100
#endif
int AP_PadUncollectedGlowBits(int destLevelID, int *outBits, int cap);

// Display enumeration includes only the plan modes currently open.
// It does not alter state or tracker counts.

#define AP_PAD_DISPLAY_BITS_MAX 256
// Pad Approach Hints (#124): call while the pad at levelID shows its name.
void AP_PadApproachHints(int levelID);
void AP_BossGarageApproachHints(int hubID);
// A4-59: the stage 2 line under the pad's name. Writes the text into `out` and
// returns its AP_S2LINE_* state (ap_pad_stage2_line.h), 0 when the pad shows none.
int AP_PadStage2Line(int levelID, char *out, int cap);
int AP_PadUncollectedDisplayBits(int destLevelID, int *outBits, int cap);

// ── Prize-slot layout (issue #59) ──
// Given the `n` bits AP_PadUncollectedDisplayBits enumerated for a pad and the
// display tick `phase` (the caller's frame counter / 0x3C, one step per 2s),
// decide which bit each of the pad's three prize slots advertises, writing them
// into outSlot3 (-1 = hide that slot). Honours ctr_cfg.warp_pad_item_display:
// one pile cycling a 3-wide window (the default, and the behaviour of every seed
// predating the option) or one slot per reward type rotating within its type.
// Display only -- reads no gate and moves no state.
void AP_PadGlowSlots(const int *bits, int n, int phase, int *outSlot3);

// AP state-generation counter, read by the live in-hub pad rebuild. Bumped on
// fresh slot-connect, on a received item that changes a gate count, and on a
// location-checked notification -- i.e. whenever what a pad's birth draws may
// change. AH_WarpPad_ThTick recomputes each pad's birth key (ap_pad_birth.h)
// on a bump and rebuilds the pad when it differs from the key it was built
// for. The map + gates recompute AP_PadState live every frame.
unsigned AP_StateGen(void);
// AP_StateGen plus the logic inputs no local event announces; the rebuild watches this.
unsigned AP_PadRedrawGen(void);

// The single pad-state function driving map colour, in-hub look, and the gate.
// Returns 1 Locked / 2 Raceable / 3 Re-locked / 4 Tier-2-open / 5 Done, or 0 for
// vanilla mode (no slot_data) / unrecognised destination (leave the pad
// untouched). physLevelID keys the requirement (physical pad); destLevelID keys
// the location + lifecycle category (loaded destination track). Consumed by
// AH_Map_Warppads + AH_WarpPad_LInB/_ThTick (#ifdef CTR_AP).
int AP_PadState(int physLevelID, int destLevelID);

// The pad's display state for its beam, hub map dot and tracker node, an
// enum AP_PadLook of ap_pad_colour.h: AP_PadState plus whether a closed pad is
// waiting on its racer. Display only; no gate reads it.
#include "ap_pad_colour.h"
// Green only for checks in logic: the look a pad with nothing in logic gets (A3-37).
#include "ap_pad_logic_look.h"
// The birth key of a plan pad: what decides that ThTick rebuilds it (A3-12).
#include "ap_pad_birth.h"
// Hub streaming waits for a running mask hint (A3-12).
#include "ap_hub_hint_hold.h"
int AP_PadLook(int physLevelID, int destLevelID);

// Physical plan pad entry, including its keys, manual rule and racer lock.
// Shared with the Item Box spawn policy.
int AP_PadStage1Met(int physLevelID);

// A Done plan pad whose entry is still met opens for a replay (one generator
// row 6): its race type menu with every row grey, its cup, or its Crystal
// Challenge (alpha4). 0 on other rooms.
int AP_PadReplayable(int physLevelID, int destLevelID);

// Is there an Itemsanity use opportunity behind this pad (#452)? True for a
// retail race destination (0..15) while Itemsanity is on and a received weapon
// still has an unchecked plain or juiced use check. Like the Hit opportunity it
// feeds both AP_PadState counters, so a done pad stays raceable instead of
// stranding the check, and it counts as a re-race reason in the tier-2 chooser.
int AP_ItemsanityPendingUseChecks(long *out);

// Number of unchecked item-box locations owned by a race destination. This is
// the same server-truth count used by AP_PadState, exposed so the warp-pad HUD
// can explain why a trophy-complete pad remains raceable.
int AP_PadUncollectedBoxCount(int destLevelID);

// Fail-safe log for a pad whose entry route found nothing to load although the
// pad was open: the warp is cancelled and the kart released (2026-10-09).
void AP_PadLogEntryRefused(int physLevelID, int destLevelID);

// ── Gem-cup return hub (destination-shuffle correctness) ──
// Vanilla returns the player to Gemstone Valley after EVERY gem cup, because a
// cup's four track loads clobber gGT->prevLEV (each MainRaceTrack_RequestLoad
// records prevLEV = the previous TRACK, not the entry hub) and, in the retail
// game, gem cups only ever live in Gemstone Valley -- so the GEM_STONE_VALLEY
// literal is always right. Under warp-pad DESTINATION shuffle a gem cup can be
// hosted on a physical pad in ANY hub, so a player can enter a cup while GV is
// still locked; returning to GV then strands them outside the unloaded map
// (in-game repro, 2026-07). AH_WarpPad_ThTick records the physical
// entry hub at cup ENTRY (gGT->levelID, captured before the track load
// overwrites it); the two cup exit-to-map sites (game/UI/UI_RaceFlow.c,
// game/MAIN/MainFreeze.c) call AP_CupReturnHub() instead of using the
// GEM_STONE_VALLEY literal. AP_CupReturnHub returns -1 (AP inactive or unset) ->
// caller keeps the vanilla GEM_STONE_VALLEY return.
void AP_CupEnterFromHub(int hubLevelID);
void AP_CupSweepEnterFromHub(void);
void AP_CupSweepOnLoadRequested(int level);
void AP_CupSweepOnLevelStart(struct GameTracker *g);
void AP_CupSweepRecordLeg(struct GameTracker *g);
void AP_CupSweepComplete(struct GameTracker *g,int legs);
// #344: a driver crossed the finish line forwards and lapIndex advanced.
void AP_LapOnCrossing(struct GameTracker *gGT, struct Driver *driver, int driverSlot);
int  AP_CupReturnHub(void);

#else
// Without CTR_AP the authoring client provides the few services the authoring
// modules take from this header (ap_authoring_host.h).
#include "ap_authoring_host.h"
#endif // CTR_AP

#endif // AP_HOOKS_H
