// EX11 headless test, engine half. Compiles Expanded's real Adventure session,
// randomizer, requirement display and warp pad (LInB, ThTick, Enter, ThDestroy,
// GetSpawnPosRot) with the pad host patch applied. The world around them is
// simulated: threads, instances, models, camera, fonts and level loading are
// small stand-ins below. Nothing is drawn, loaded or played.
#include <common.h>
#include "retail_fixture.h"
#include <game/adventure-rules/ArchipelagoShop.h>
#include <game/adventure-rules/ArchipelagoKart.h>
#include <game/adventure-rules/ArchipelagoHub.h>
#include "kart_library_fixture.c"
bool APCard_RememberRacer(int slot, unsigned long long room, int racer, int face) { return true; }
const char *UI_EngineStats_ClassName(int engine) { return "BALANCED"; }
const char *LANG_GetString(s32 index) { return "RACER"; }
b32 LOAD_IsOpen_RacingOrBattle(void) { return !(GAME_TRACKER->gameMode1 & ADVENTURE_ARENA); }
void RB_Player_ModifyWumpa(struct Driver *driver, int delta)
{
	ArchipelagoShop_FruitChanging(driver, delta);
	int count = driver->numWumpas + delta;
	driver->numWumpas = count > 10 ? 10 : count < 0 ? 0 : count;
}

struct sData sdata_static;
struct Data data;
struct OverlayDATA_232 D232;
struct OverlayRDATA_232 R232;
NativeConfig g_config;
struct sData *sdata = &sdata_static;

#include <game/MixRNG/RngDeadCoed.c>
#include <game/adventure-rules/AdventureRules.c>
#include <game/adventure-rules/AdventureProgress.c>
#include <game/adventure-rules/AdventureValidation.c>
#include <game/adventure-rules/AdventureRetailBits.c>
#include <game/adventure-rules/AdventureSave.c>
#include <game/adventure-rules/AdventureSession.c>
#ifndef TEST_INSTALLED_TRACK_LIBRARY
int NativeTrackLibrary_IsEnabled(const struct NativeTrackMetadata *track) { (void)track; return 1; }
#endif
#include <game/adventure-rules/AdventureRandomizer.c>
#include <game/232/AH_Requirements.c>
#include <game/232/AH_WarpPad.c>

// ---- simulated world ----
enum { POOL = 256 };
static struct Instance s_inst[POOL];
static bool s_used[POOL];
static int s_live;
static struct Model s_models[0xe3];
static struct Thread s_threads[32];
static unsigned char s_objects[32][0xc8];
static int s_threadCount;
static struct GameTracker s_gt;
static struct Driver s_driver;
static struct Instance s_kart;
static struct Instance *s_visible[POOL + 1];
static char s_lng[600][16];
static char *s_lngPtr[600];
static const char *s_title;
static int s_hint;
void Platform_LogWarn(const char *fmt, ...) { (void)fmt; }

struct Instance *INSTANCE_Birth3D(struct Model *model, const char *name, struct Thread *t)
{
	for (int i = 0; i < POOL; i++)
	{
		if (!s_used[i])
		{
			s_used[i] = true;
			memset(&s_inst[i], 0, sizeof(s_inst[i]));
			s_inst[i].model = model;
			strncpy(s_inst[i].name, name, sizeof(s_inst[i].name) - 1);
			s_inst[i].thread = t;
			s_live++;
			return &s_inst[i];
		}
	}
	return NULL;
}
void INSTANCE_Death(struct Instance *inst)
{
	s_used[inst - s_inst] = false;
	s_live--;
}
struct Thread *PROC_BirthWithObject(ThreadFlags flags, void *tick, const char *name, struct Thread *parent)
{
	(void)flags; (void)name; (void)parent;
	struct Thread *t = &s_threads[s_threadCount];
	memset(t, 0, sizeof(*t));
	memset(s_objects[s_threadCount], 0xa5, sizeof(s_objects[0])); // pool objects are not zeroed
	t->object = s_objects[s_threadCount++];
	t->funcThTick = tick;
	t->siblingThread = s_gt.threadBuckets[WARPPAD].thread;
	s_gt.threadBuckets[WARPPAD].thread = t;
	return t;
}
void DecalFont_DrawLine(char *text, s16 x, s16 y, s16 font, s16 flags) { (void)x; (void)y; (void)font; (void)flags; s_title = text; }
void MainFrame_RequestMaskHint(s16 hint, s16 interrupt) { (void)interrupt; s_hint = hint; }
#ifndef TEST_EXPANDED_LOAD_REQUEST
void MainRaceTrack_RequestLoad(s16 level) { ArchipelagoSession_Load(level); sdata->Loading.stage = LOAD_REQUESTED; sdata->Loading.Lev_ID_To_Load = level; }
#endif
int MATH_Cos(u32 angle) { (void)angle; return FP_ONE; }
int MATH_Sin(u32 angle) { (void)angle; return 0; }

int ratan2(int y, int x) { (void)y; (void)x; return 0; }
s32 MixRNG_Scramble(void) { return 0; }
b32 RaceFlag_IsTransitioning(void) { return 0; }
void ConvertRotToMatrix(MATRIX *m, const SVec3 *rot) { (void)m; (void)rot; }
void Vector_SpecLightSpin3D(struct Instance *inst, const SVec3 *rot, const SVec3 *light) { (void)inst; (void)rot; (void)light; }
u32 UI_AdventurePrizeColor(int reward) { (void)reward; return 0; }
void RECTMENU_Show(struct RectMenu *m) { (void)m; }
void RECTMENU_Hide(struct RectMenu *m) { m->state |= NEEDS_TO_CLOSE; }
b32 RECTMENU_BoolHidden(struct RectMenu *m) { (void)m; return 1; }
b32 AH_MaskHint_boolCanSpawn(void) { return 1; }
void VehStuckProc_Warp_Init(struct Thread *t, struct Driver *d) { (void)t; (void)d; }
static int s_engineRestarts;
void VehBirth_EngineAudio_AllPlayers(void) { ++s_engineRestarts; }
void VehPhysProc_Driving_Init(struct Thread *t, struct Driver *d) { (void)t; d->kartState = KS_NORMAL; }
void AH_Door_ThTick(struct Thread *t) { (void)t; }
void AH_Garage_ThTick(struct Thread *t) { (void)t; }


void pad_world_init(void)
{
	static struct RetailFixture retail;
	RetailFixture_Init(&retail);
	memcpy(D232.keysNeededByHub, retail.keysNeeded, sizeof(retail.keysNeeded));
	memcpy(data.advHubTrackIDs, retail.hubTracks, sizeof(retail.hubTracks));
	memcpy(data.advCupTrackIDs, retail.source.cupTrackIDs, sizeof(data.advCupTrackIDs));
	for (int level = 0; level < ADV_RULES_RETAIL_LEVEL_COUNT; level++)
	{
		data.metaDataLEV[level].ctrTokenGroupID = retail.colors[level];
		data.metaDataLEV[level].numTrophiesToOpen = retail.trophiesToOpen[level];
		data.metaDataLEV[level].name_LNG = (s16)(100 + level);
	}
	for (int i = 0; i < 600; i++)
	{
		snprintf(s_lng[i], sizeof(s_lng[i]), "LNG%d", i);
		s_lngPtr[i] = s_lng[i];
	}
	sdata->lngStrings = s_lngPtr;
	for (int i = 0; i < 0xe3; i++)
	{
		s_models[i].id = (s16)i;
	}
}

// A hub with no pads yet, the kart standing at the origin.
void pad_world_reset(int hub, int partners)
{
	for (int i = 0; i < s_threadCount; i++)
	{
		AH_WarpPad_ThDestroy(&s_threads[i]);
	}
	memset(&s_gt, 0, sizeof(s_gt));
	memset(&s_driver, 0, sizeof(s_driver));
	memset(&s_kart, 0, sizeof(s_kart));
	s_threadCount = 0;
	sdata->gGT = &s_gt;
	s_gt.levelID = hub;
	s_gt.numPlyrCurrGame = 1; // LOAD_TenStages forces one player in every hub
	s_gt.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
	s_gt.drivers[0] = &s_driver;
	s_driver.instSelf = &s_kart;
	for (int i = 0; i < 0xe3; i++)
	{
		s_gt.modelPtr[i] = &s_models[i];
	}
	s_gt.cameraDC[0].visInstSrc = s_visible;
	sdata->advMultiplayer.numPlayers = (s16)(1 + partners);
	sdata->Loading.stage = LOAD_IDLE;
	sdata->Loading.Lev_ID_To_Load = -1;
	sdata->seedAdventureGrid = false;
	GAME_REMOVE_CONFIG_0 = GAME_ADD_CONFIG_0 = 0;
	sdata->Loading.OnBegin.AddBitsConfig8 = sdata->Loading.OnBegin.RemBitsConfig8 = 0;
	AH_WARP_NEAREST_ID = -1;
	AH_HINT_STATE = 0;
	s_title = NULL;
	s_hint = -1;
}

static struct Instance s_padInst[8];
static struct InstDef s_padDef[8];

// Births pad `physical` through Expanded's LInB, as the level loader does. `far` puts it out of reach.
struct Thread *pad_birth(int physical, int slot, int far)
{
	struct Instance *inst = &s_padInst[slot];
	memset(inst, 0, sizeof(*inst));
	memset(&s_padDef[slot], 0, sizeof(s_padDef[slot]));
	inst->instDef = &s_padDef[slot];
	snprintf(inst->name, sizeof(inst->name), "warppad#%d", physical);
	inst->matrix.t[0] = far ? 0x4000 * (slot + 1) : 0;
	AH_WarpPad_LInB(inst);
	s_visible[slot] = inst;
	return inst->thread;
}

void pad_set_far(struct Thread *t, int far)
{
	t->inst->matrix.t[0] = far ? 0x4000 : 0;
}

// Runs ThTick `frames` times; the level a load was requested for, or -1.
int pad_tick(struct Thread *t, int frames)
{
	while (frames-- > 0)
	{
		AH_WarpPad_ThTick(t);
		if (sdata->Loading.stage == LOAD_REQUESTED)
		{
			// A Relic Race or Crystal Challenge has no opponent grid.
			bool relic = (GAME_ADD_CONFIG_0 & (RELIC_RACE | CRYSTAL_CHALLENGE)) != 0;
			return !!sdata->seedAdventureGrid != relic && (GAME_REMOVE_CONFIG_0 & ADVENTURE_ARENA)
			           ? sdata->Loading.Lev_ID_To_Load : -2;
		}
	}
	return -1;
}

struct pad_look
{
	int modelIndex, shownRequirements, closed, hosted, beam, prizes, warping, frames;
	int kinds[4], amounts[4];
};

void pad_look_of(struct Thread *t, struct pad_look *look)
{
	struct WarpPad *w = t->object;
	memset(look, 0, sizeof(*look));
	look->modelIndex = t->modelIndex;
	look->shownRequirements = w->requirements.count;
	look->closed = !!(w->viewFlags & AH_WP_VIEW_CLOSED);
	look->hosted = !!(w->viewFlags & AH_WP_VIEW_HOSTED);
	look->beam = w->slots.inst[WPIS_OPEN_BEAM] != NULL;
	for (int i = 0; i < WPIS_PRIZE_COUNT; i++)
	{
		look->prizes += w->slots.visuals.prizes[i] != NULL;
	}
	for (int i = 0; i < w->requirements.count && i < 4; i++)
	{
		look->kinds[i] = w->requirements.rewardKinds[i];
		look->amounts[i] = w->requirements.amounts[i];
	}
	look->warping = w->boolEnteredWarppad;
	look->frames = w->framesWarping;
}

int pad_visual_locked(void) { return AH_WP_VISUAL_LOCKED; }
int pad_visual_open(void) { return AH_WP_VISUAL_TROPHY_OPEN; }
int pad_visual_complete(void) { return AH_WP_VISUAL_COMPLETE; }
int pad_kind_key(void) { return ADV_REWARD_KIND_KEY; }
int pad_kind_gold(void) { return ADV_REWARD_KIND_RELIC_GOLD; }
int pad_kind_trophy(void) { return ADV_REWARD_KIND_TROPHY; }
int pad_live_instances(void) { return s_live; }
int pad_hint(void) { return s_hint; }
int pad_driver_warping(void) { return s_driver.funcPtrs[DRIVER_FUNC_INIT] == VehStuckProc_Warp_Init; }

// The title the pad drew this frame, as the level whose name it is, -2 for the hidden title, -1 none.
int pad_title_level(void)
{
	if (s_title == NULL) return -1;
	if (strcmp(s_title, "??????") == 0) return -2;
	int lng;
	return sscanf(s_title, "LNG%d", &lng) == 1 ? lng - 100 : -3;
}
void pad_clear_title(void) { s_title = NULL; }
int pad_title_of(int pad)
{
	s_title = AH_WarpPad_Title(pad);
	return pad_title_level();
}

void pad_destroy(struct Thread *t) { AH_WarpPad_ThDestroy(t); }

// The spawn search a hub arrival runs (VehBirth_TeleportSelf), over the pads born so far.
int pad_spawn_after(int previousLevel)
{
	s_gt.prevLEV = previousLevel;
	s16 pos[3] = {0};
	s16 *rot = AH_WarpPad_GetSpawnPosRot(pos);
	for (int i = 0; i < s_threadCount; i++)
	{
		if (rot == &s_threads[i].inst->instDef->rot.x) return ((struct WarpPad *)s_threads[i].object)->levelID;
	}
	return -1;
}

void pad_unlock_all(int on) { g_config.unlockAllPortals = on; }

// ---- Expanded's own sessions ----
void pad_retail(void)
{
	AdventureSession_EndCustom();
	memset(&GAME_ADV_PROGRESS, 0, sizeof(GAME_ADV_PROGRESS));
}
// Grants up to four trophies on N. Sanity Beach under the active rules.
void pad_grant_trophies(int n)
{
	static const int pads[] = {CRASH_COVE, ROO_TUBES, MYSTERY_CAVES, SEWER_SPEEDWAY};
	for (int i = 0; i < n; i++) AdventureSession_GrantPad(ADV_EVENT_TROPHY_RACE, pads[i], 0);
}
int pad_retail_requirement(int pad)
{
	struct AdventureUnlockProgress rows[ADV_RULES_MAX_CLAUSES];
	return AdventureSession_PadRequirements(pad, rows) > 0 ? rows[0].needed : 0;
}
// Starts Expanded's randomizer with shuffled destinations; the seed's destination of `pad`.
int pad_randomized(uint32_t seed, int pad)
{
	const struct AdventureRandomizerOptions options = {.retailTracks = true, .destinations = true};
	struct AdventureRules rules = *AdventureSession_RetailRules();
	AdventureRandomizer_Destinations(&rules, &options, seed);
	AdventureSession_BeginRandomized(&rules);
	return AdventureSession_RaceDestination(pad);
}
int pad_session_destination(int pad) { return AdventureSession_RaceDestination(pad); }
int pad_session_entered(void) { return AdventureSession_PadOfLevel(AdventureSession_RaceDestination(4)); }
