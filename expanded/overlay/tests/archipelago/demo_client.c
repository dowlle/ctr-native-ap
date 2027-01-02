// No game executable. Exercise the portal, load request, two standings pages
// and return with the AP transport that the game links. No renderer or disc.
#define _POSIX_C_SOURCE 200809L
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <common.h>
#include <ap_net.h>
#include <game/adventure-rules/ArchipelagoBoxes.h>
#include <ap_content_plan.h>
#include <ap_trap_items.h>
// Use the transport declarations for the linked room fixtures.
#define CTR_AP
#include <ap_expanded_venue.h>
#include <ap_traps.h>
#include <ap_seedcfg.h>
#undef CTR_AP
#include <game/adventure-rules/ArchipelagoDeathLink.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include <game/adventure-rules/ArchipelagoCrates.h>
#define TEST_EXPANDED_LOAD_REQUEST
#define TEST_INSTALLED_TRACK_LIBRARY
#include "portal_fixture.c"
#include "finish_fixture.c"
#include <game/LOAD/LOAD_Queue.c>
bool Chaos_IsRunning(const struct GameTracker *g) { (void)g; return false; }
// The door test supplies an already borrowed model. It must never read a disc.
static u8 *LOAD_ReadFileToHost(struct BigHeader *file, int index, int *size) { abort(); }
static bool LOAD_ReadVramFileRect(const u8 *file, int size, const RECT *rect, u16 *pixels) { abort(); }
static void LOAD_UploadTexels(int x, int y, int width, int height, const uint16_t *pixels) { abort(); }
#include <game/LOAD/LOAD_BorrowedModels.c>
#include <game/232/AH_GarageDoor.h>
#include <game/MAIN/MainRaceTrack.c>
#include <game/UI/rank/UI_CupStandings.c>
#include <race_field.h>

void AP_LogLine(const char *msg) { fputs(msg, stderr); }
// Crate and fruit numbers are off in this client. Nothing may project one.
void CTC2(unsigned int value, int reg) { abort(); }
unsigned int CFC2(int reg) { abort(); }
void MTC2(unsigned int value, int reg) { abort(); }
unsigned int MFC2(int reg) { abort(); }
int doCOP2(int op) { abort(); }
void NativeProjection_LoadTransform(const void *key, const s16 *rotation, const s32 *translation, int bank) { abort(); }
void NativePgxp_StoreGteSXY(const void *dst, int reg, u32 value) { abort(); }
// The trap scenario counts receipts and never drives, so no effect may land.
int g_dbg_wireframeMode;
int RB_Hazard_HurtDriver(struct Driver *victim, int type, struct Driver *attacker, int reason) { abort(); }
void VehPickupItem_ShootNow(struct Driver *driver, s32 weapon, s32 flags) { abort(); }
void RB_RainCloud_Init(struct Driver *driver) { abort(); }
// No scenario drives a boss through a lap either.
struct OverlayDATA_231 D231;
void RB_MinePool_Remove(struct MineWeapon *mine) { abort(); }
void VehFire_Increment(struct Driver *driver, int reserves, u32 type, int level) { abort(); }
b32 VehPickupItem_MaskBoolGoodGuy(struct Driver *driver) { abort(); }
void Voiceline_RequestPlay(u32 voice, u32 a, u32 b) { abort(); }
static int stoppedVoices;
void Voiceline_StopAll(void) { ++stoppedVoices; }
static int s_speedWritten;
void VehBirth_SetConstsForClass(struct Driver *driver, int class)
{
	const struct MetaPhys *speed = &data.metaPhys[0];
	s_speedWritten = ArchipelagoKart_Physics(0, speed, speed->value[class]);
}
void RaceFlag_BeginTransition(s32 direction) { (void)direction; }
void RaceFlag_ResetTextAnim(void) {}
b32 RaceFlag_IsFullyOffScreen(void) { return true; }
void RaceFlag_SetDrawOrder(s32 order) { (void)order; }
void RECTMENU_ClearInput(void) {}
// Only Slide Coliseum and Turbo Track place letters. No scenario loads one.
struct Instance *INSTANCE_BirthWithThread(s32 id, const char *name, s32 size, s32 bucket, void *fn, s32 bytes, struct Thread *parent) { abort(); }
void RB_CtrLetter_ThTick(struct Thread *t) { abort(); }
int RB_CtrLetter_ThCollide(struct Thread *t, struct Thread *driver, void *fn, struct ScratchpadStruct *sps) { abort(); }
bool CustomCupRace_Current(const struct CustomCupRaceState *state, int *level, int *laps) { abort(); }
enum CustomCupAdvanceResult CustomCupRace_Advance(struct CustomCupRaceState *state) { abort(); }

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr, "FAILED %d: %s (%s)\n", __LINE__, #x, ap_net_last_error()); exit(1); } } while (0)
static void poll(void)
{
	ArchipelagoSession_Frame();
	struct timespec delay = {0, 2000000};
	nanosleep(&delay, NULL);
}
static void wait_for(int location)
{
	for (int i = 0; i < 2500 && (!ap_net_location_checked(location) || ap_net_checks_in_flight()); ++i) { poll(); }
	REQUIRE(ap_net_location_checked(location) && !ap_net_checks_in_flight());
}
#include "hub_menu_fixture.c"
// The rooms made around Garden Speedway keep it on this pad of N. Sanity Beach.
static bool garden_pad(int pad) { return pad == 3 && !strncmp(ap_content_plan_pad(3)->track_id, "custom/garden-speedway/", 23); }

// The physical portal should use the bound plan even before first entry,
// when two different physical pads share a hub and after a replay.
static void check_garden_portal(struct Thread *portal, const struct AdventurePadView *view)
{
	const ctr_content_pad *garden = ap_content_plan_pad(3);
	const ctr_content_pad *arena = ap_content_plan_pad(21);
	REQUIRE(garden && !strcmp(AH_WarpPad_Title(3), "Garden Speedway"));
	if (!arena || !arena->occupied) { REQUIRE(!strcmp(AH_WarpPad_Title(21), "EMPTY PAD")); }
	const ctr_content_pad *other = ap_content_plan_pad(6);
	if (other && other->occupied && other->retail_id >= 0) { REQUIRE(pad_title_of(6) == other->retail_id); }

	// One retail-shaped triangle, white and black vertices and an additive
	// texture. Hue copies may change none of the shared source data.
	static u32 commands[] = {2, 0x10001, 0xffffffffu};
	static u32 colors[] = {0, 0xffffff};
	static struct TextureLayout tex = {.tpage = 0x20};
	static struct TextureLayout *refs[] = {&tex};
	static struct ModelHeader header;
	header = (struct ModelHeader){.ptrCommandList = (u32)(uintptr_t)commands, .ptrColors = colors, .ptrTexLayout = refs};
	s_models[STATIC_BEAM].headers = s_models[STATIC_BOTTOMRING].headers = &header;
	s_models[STATIC_BEAM].numHeaders = s_models[STATIC_BOTTOMRING].numHeaders = 1;
	AH_WarpPad_FollowView(portal);
	struct WarpPad *pad = portal->object;
	struct pad_look look;
	pad_look_of(portal, &look);
	REQUIRE(look.beam && look.hosted && !look.closed && pad->slots.visuals.beam->alphaScale == 0xd9a);
	int left = !ap_net_location_checked(garden->trophy_location) + (garden->lap_location > 0 && !ap_net_location_checked(garden->lap_location));
	for (int b = 0; b < garden->box_count; ++b) { left += !ap_net_location_checked(garden->box_locations[b]); }
	REQUIRE(look.prizes == (left > 3 ? 3 : left));
	struct AdventurePadView met = *view;
	met.requirementCount = 1;
	met.requirements[0].owned = met.requirements[0].needed = 2;
	const u16 metKey = AH_WarpPad_ViewKey(&met);
	met.requirements[0].owned = 3;
	REQUIRE(AH_WarpPad_ViewKey(&met) == metKey);
	met.requirements[0].owned = 1;
	REQUIRE(AH_WarpPad_ViewKey(&met) != metKey);
	if (look.prizes && !APHub_Pending())
	{
		const int oldX = portal->inst->matrix.t[0];
		portal->inst->matrix.t[0] = 0x100; // Full prize size, outside the trigger.
		s_visible[0] = NULL;
		REQUIRE(pad_tick(portal, 1) == -1 && (pad->slots.visuals.prizes[0]->flags & HIDE_MODEL));
		s_visible[0] = portal->inst;
		REQUIRE(pad_tick(portal, 1) == -1 && !(pad->slots.visuals.prizes[0]->flags & HIDE_MODEL));
		portal->inst->matrix.t[0] = oldX;
	}
	const u32 *hue = pad->slots.visuals.beam->model->headers[0].ptrColors;
	REQUIRE(!hue[0] && hue[1] == (view->complete ? 0xa0a0a0 : 0x20ff20));
	REQUIRE((pad->apBeamFilter != NULL) == !view->complete);
	if (pad->apBeamFilter)
	{
		REQUIRE(pad->slots.visuals.rings[0] && pad->slots.visuals.rings[1]);
		REQUIRE(pad->apBeamFilter->model->headers[0].ptrTexLayout[0]->tpage == 0x40);
	}
	REQUIRE(colors[1] == 0xffffff && tex.tpage == 0x20);
	const int live = pad_live_instances();
	AH_WarpPad_FollowView(portal);
	REQUIRE(pad_live_instances() == live);
}
static int warp(int hub, int pad)
{
	bool crossing = hub != s_gt.levelID;
	if (crossing)
	{
		struct APHubRow target;
		for (int i = 0; i < 2500; ++i)
		{
			poll();
			if (APHub_Row(hub - GEM_STONE_VALLEY, pad, 0, &target) && target.launch) { break; }
			REQUIRE(!APHub_Launch(hub - GEM_STONE_VALLEY, pad, 0));
		}
		int previousState = s_driver.kartState;
		s_driver.kartState = KS_WARP_PAD;
		REQUIRE(!APHub_Travel(hub - GEM_STONE_VALLEY));
		REQUIRE(!APHub_Launch(hub - GEM_STONE_VALLEY, pad, 0) && !APHub_Pending());
		s_driver.kartState = previousState;
		pick_event(hub - GEM_STONE_VALLEY, pad);
		sdata->queueReady = 0;
		APHub_Tick();
		REQUIRE(sdata->Loading.stage == LOAD_IDLE);
		sdata->queueReady = 1;
		APHub_Tick();
		REQUIRE(sdata->Loading.stage == LOAD_REQUESTED && sdata->Loading.Lev_ID_To_Load == hub);
	}
	pad_world_reset(hub, 0);
	sdata->queueReady = 1;
	struct Thread *portal = pad_birth(pad, 0, 1);
	REQUIRE(portal);
	if (crossing)
	{
		struct Level level = {0};
		SVec3 position;
		s16 heading;
		s_gt.threadBuckets[WARPPAD].thread = portal;
		REQUIRE(APHub_Spawn(&level, hub, &position, &heading));
		REQUIRE(position.x == portal->inst->matrix.t[0]);
	}
	struct AdventurePadView view;
	for (int i = 0; i < 2500; i++)
	{
		poll();
		AdventureSession_PadView(hub, pad, &view);
		if (view.hosted && view.enterable && ap_net_doors_ready()) { break; }
	}
	REQUIRE(view.hosted && view.enterable);
	if (hub == N_SANITY_BEACH && garden_pad(pad)) { check_garden_portal(portal, &view); }
	int which = hub - GEM_STONE_VALLEY, nodes[AP_HUB_NODES];
	REQUIRE(APHub_Nodes(which, nodes) > 0);
	struct APHubRow row;
	REQUIRE(APHub_Row(which, pad, 0, &row) && row.launch && (row.remaining > 0 || row.complete));
	bool done;
	REQUIRE(APHub_Check(which, pad, 0, &done));
	REQUIRE(!APHub_Launch(which, pad, row.activities));
	if (!crossing && garden_pad(pad))
	{
		struct APHubRow choice;
		REQUIRE(APHub_AtPad(which, pad, 0, &choice) && choice.choose);
		REQUIRE(APHub_Selector(true) == 0);
		REQUIRE(APHub_AtPad(which, pad, 0, &choice) && choice.choose == !row.remaining);
		REQUIRE(APHub_Selector(true) == 1 && APHub_Selector(true) == -1);
		sdata->gGamepads = &hubPads;
		s_gt.backBuffer = &hubBuffer;
		pad_set_far(portal, 0);
		s_kart.scale.x = 0x1000;
		s_driver.turnAngleCurr = 77;
		s_gt.cameraDC[0].cameraMode = 1;
		const int before = s_engineRestarts;
		REQUIRE(pad_tick(portal, 60) == -1 && pad_driver_warping() && !(s_gt.gameMode1 & PAUSE_ALL));
		// Model the warp's effect on the driver without invoking physics or audio.
		s_driver.kartState = KS_WARP_PAD;
		s_driver.posCurr.y = 0x40000;
		s_kart.matrix.t[1] = 0x400;
		s_kart.scale.x = 0;
		s_kart.flags |= HIDE_MODEL | REFLECTIVE;
		s_driver.turnAngleCurr = 13;
		s_gt.cameraDC[0].cameraMode = CAMERA_MODE_FREECAM;
		REQUIRE(pad_tick(portal, 1) == -1 && s_hubUI.atPad && s_hubUI.page == HUB_ACTIONS);
		REQUIRE(!(s_gt.gameMode1 & PAUSE_ALL) && pad_tick(portal, 120) == -1);
		check_pad_selector();
		tap(BTN_SQUARE);
		REQUIRE(s_hubUI.page == HUB_CHECKS && pad_tick(portal, 10) == -1);
		tap(BTN_TRIANGLE);
		tap(BTN_TRIANGLE);
		REQUIRE(!(s_gt.gameMode1 & PAUSE_1) && pad_tick(portal, 1) == -1 && !pad_driver_warping());
		// A receipt rebuilding the view cannot recapture a cancelled kart.
		((struct WarpPad *)portal->object)->viewKey ^= 1;
		REQUIRE(pad_tick(portal, 65) == -1 && !pad_driver_warping());
		REQUIRE(s_engineRestarts == before + 1 && s_driver.funcPtrs[DRIVER_FUNC_INIT] == VehPhysProc_Driving_Init);
		REQUIRE(!s_driver.posCurr.y && !s_kart.matrix.t[1] && s_kart.scale.x == 0x1000 && !(s_kart.flags & (HIDE_MODEL | REFLECTIVE)));
		REQUIRE(s_driver.turnAngleCurr == 77 && s_gt.cameraDC[0].cameraMode == 1);
		VehPhysProc_Driving_Init(NULL, &s_driver);
		pad_set_far(portal, 1);
		REQUIRE(pad_tick(portal, 1) == -1);
		pad_set_far(portal, 0);
		REQUIRE(pad_tick(portal, 61) == -1 && !(s_gt.gameMode1 & PAUSE_ALL));
		check_pad_selector();
		tap(BTN_CROSS);
		REQUIRE(!(s_gt.gameMode1 & PAUSE_1));
		return pad_tick(portal, 1);
	}
	if (!crossing) { pick_event(which, pad); }
	REQUIRE(APHub_Pending() && !APHub_Travel(which));
	APHub_Tick();
	int level = pad_tick(portal, 61);
	REQUIRE(!APHub_Pending());
	REQUIRE(level >= 0);
	REQUIRE(!APHub_Travel(which == 0 ? 1 : 0));
	return level;
}
static void return_to(int hub, int pad, int previous)
{
	pad_world_reset(hub, 0);
	REQUIRE(pad_birth(pad, 0, 1));
	REQUIRE(pad_spawn_after(previous) == pad);
}
// The native reader and the queue see real files. Stop at upload and relocation.
static unsigned char file_buffer[4 * 1024 * 1024];
static int uploads, relocations;
static bool out_of_memory;
s32 MEMPACK_GetFreeBytes(void) { return out_of_memory ? 0 : sizeof(file_buffer); }
s32 MEMPACK_PushState(void) { return 0; }
void MEMPACK_PopState(void) {}
void *MEMPACK_AllocMem(s32 size, const char *name)
{
	return size > 0 && (size_t)size <= sizeof(file_buffer) ? file_buffer : NULL;
}
void *MEMPACK_ReallocMem(s32 size) { return MEMPACK_AllocMem(size, NULL); }
void LOAD_DramFileCallback(struct LoadQueueSlot *slot) { REQUIRE(slot->ptrDestination == file_buffer); relocations++; }
void LOAD_VramFileCallback(struct LoadQueueSlot *slot) { REQUIRE(slot->ptrDestination == file_buffer); uploads++; }

void *LOAD_ReadFile_ex(struct BigHeader *file, u32 type, int index, void *dest, u32 *size, void (*callback)(struct LoadQueueSlot *)) { abort(); }
void *LOAD_DramFile(void *file, int index, void *dest, u32 *size, int callback) { abort(); }
void *LOAD_VramFile(void *file, int index, void *dest, u32 *size, int callback) { abort(); }
static void TestOpponent(int hub, struct AdventureGarageView *view)
{
	view->available = true;
	view->boss.character = hub == N_SANITY_BEACH ? PINSTRIPE : CRASH_BANDICOOT;
}

static void test_doors(void)
{
	static const struct AdventurePadHost host = {.garage = TestOpponent};
	struct Model roo = {.id = STATIC_ROOGARAGE}, pin = {.id = STATIC_PINGARAGE};
	struct InstDef garage = {.model = &roo};
	struct Level hub = {.numInstances = 1, .ptrInstDefs = &garage};
	static struct AHGarageShutter shutter;
	AdventureSession_SetPadHost(&host);
	sdata->borrowedModels[BORROWED_GARAGE_DOORS + ADV_BOSS_PINSTRIPE] = &pin;
	LOAD_HangGarageDoor(&hub, N_SANITY_BEACH);
	REQUIRE(garage.model == &pin);
	REQUIRE(AH_GarageDoor_Choose(&shutter, garage.model, AdventureSession_HostedBoss(N_SANITY_BEACH)) == &pin);
	REQUIRE(AH_GarageDoor_Choose(&shutter, garage.model, AdventureSession_HostedBoss(THE_LOST_RUINS)) == &shutter.model);
	sdata->borrowedModels[BORROWED_GARAGE_DOORS + ADV_BOSS_PINSTRIPE] = NULL;
	AdventureSession_SetPadHost(NULL);
	REQUIRE(!AdventureSession_HostedBoss(N_SANITY_BEACH));
}

static void run_cup(int fixture);
static void pickups_race(const char *track, bool open);
static void run_boss(void);
#include "hub_shop_fixture.c"
static void win_garage(int boss, int goal)
{
	const int hub = N_SANITY_BEACH + boss;
	pad_world_reset(hub, 0);
	AdventureSession_ArriveGarage(hub);
	pick_event(boss + 1, AP_HUB_GARAGE);
	APHub_Tick();
	REQUIRE(APHub_TakeGarage() && AdventureSession_BeginGarage(hub));
	int venue = AdventureSession_EnterGarage(hub);
	REQUIRE(venue >= 0);
	StartRace(ADVENTURE_BOSS, 1);
	game.levelID = venue;
	game.bossID = boss;
	game.numLaps = ArchipelagoSession_RaceLaps(venue, 0, 1);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	char sent[160];
	REQUIRE(ArchipelagoSession_SentLine(0, sent, sizeof(sent), sizeof(sent)) >= 1 && *sent);
	fprintf(stderr, "[TEST] results: %s\n", sent);
	wait_for(35011100 + boss);
	for (int i = 0; i < 50; ++i) { poll(); }
	int won = -1;
	REQUIRE(APHub_BossGoal(&won) == goal && won == boss + 1);
	char status[64], bank[64];
	ArchipelagoSession_HubStatus(status, sizeof(status), bank, sizeof(bank));
	REQUIRE(!!strstr(status, "GOAL MET") == (won == goal));
}

static void challenge_at(int activity, bool physical, int level, int whichPad)
{
	pad_world_reset(N_SANITY_BEACH, 0);
	sdata->queueReady = 1;
	struct Thread *portal = pad_birth(whichPad, 0, 1);
	struct APHubRow row;
	int entry = 0;
	while (APHub_Row(1, whichPad, entry, &row) && row.mode != activity) { ++entry; }
	REQUIRE(portal && row.launch && row.mode == activity);
	if (physical)
	{
		sdata->gGamepads = &hubPads;
		s_gt.backBuffer = &hubBuffer;
		pad_set_far(portal, 0);
		REQUIRE(pad_tick(portal, 61) == -1 && s_hubUI.atPad && s_hubUI.page == HUB_ACTIONS);
		check_pad_selector();
		int count = HubPage_Count();
		for (int i = 0; i < count; ++i)
		{
			REQUIRE(APHub_AtPad(1, whichPad, s_hubUI.cursor, &row));
			if (row.mode == activity) { break; }
			tap(BTN_DOWN);
		}
		REQUIRE(row.mode == activity && row.launch);
		tap(BTN_CROSS);
	}
	else
	{
		pick_activity(1, whichPad, entry);
		APHub_Tick();
	}
	int actual = pad_tick(portal, 61);
	if (actual != level) { fprintf(stderr, "activity=%d level=%d pending=%d warp=%d\n", activity, actual, APHub_Pending(), pad_driver_warping()); }
	REQUIRE(actual == level);
	bool ctr = activity == AP_CONTENT_MODE_CTR, relic = activity == AP_CONTENT_MODE_RELIC;
	REQUIRE(!!(sdata->Loading.OnBegin.AddBitsConfig8 & TOKEN_RACE) == ctr);
	REQUIRE(!!(sdata->Loading.OnBegin.AddBitsConfig0 & RELIC_RACE) == relic);
	StartRace(relic ? RELIC_RACE : 0, 1);
	if (ctr) { game.gameMode2 |= TOKEN_RACE; }
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	REQUIRE(game.numLaps == ap_content_mode_laps(ap_content_plan_pad(whichPad), activity));
	sdata->Loading.stage = LOAD_IDLE;
}

static void challenge_start(int activity, bool physical, int level)
{
	challenge_at(activity, physical, level, 6);
}

static void run_challenge(void)
{
	data.RelicTime[18] = 96000;
	data.RelicTime[19] = 86400;
	data.RelicTime[20] = 76800;
	REQUIRE(warp(N_SANITY_BEACH, 6) == 6);
	StartRace(0, 1);
	game.levelID = 6;
	game.numLaps = ArchipelagoSession_RaceLaps(6, 0, 1);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	return_to(N_SANITY_BEACH, 6, 6);
	struct APPadDisplay display;
	APHub_PadDisplay(6, false, &display);
	REQUIRE(display.count == 3 && !display.trophyPending && display.challengePending);
	puts("trophy");
	for (int full = 0; full <= 1; ++full)
	{
		challenge_start(AP_CONTENT_MODE_CTR, full != 0, 6);
		ArchipelagoSession_CollectLetter(&drivers[0], STATIC_C);
		ArchipelagoSession_CollectLetter(&drivers[0], STATIC_T);
		ArchipelagoSession_CollectLetter(&drivers[0], full ? STATIC_R : STATIC_C);
		ArchipelagoSession_CollectLetter(&drivers[1], STATIC_R);
		Cross(0);
		PlayLevel_EndRace(&game, false);
		if (!full) { REQUIRE(!ap_net_location_checked(35012301) && ap_net_send_attempts() == 1); }
		else { wait_for(35012301); }
		return_to(N_SANITY_BEACH, 6, 6);
	}
	puts("ctr");
	challenge_start(AP_CONTENT_MODE_RELIC, false, 6);
	drivers[0].lapIndex = game.numLaps;
	drivers[0].timeElapsedInRace = 84000;
	ArchipelagoSession_ChallengeFinish();
	REQUIRE(ArchipelagoSession_ChallengeError() && !ap_net_location_checked(35012001));
	game.levelID = 5;
	REQUIRE(!ArchipelagoSession_Restart());
	game.levelID = 6;
	REQUIRE(ArchipelagoSession_Restart() && !ArchipelagoSession_ChallengeError());
	drivers[0].lapIndex = 0;
	game.timeCratesInLEV = 10;
	drivers[0].numTimeCrates = 10;
	drivers[0].timeElapsedInRace = 84000;
	Cross(0);
	PlayLevel_EndRace(&game, false);
	REQUIRE(ArchipelagoSession_RelicGrade() == 2);
	wait_for(35012001);
	wait_for(35012101);
	wait_for(35012201);
	REQUIRE(ArchipelagoSession_Restart() && ArchipelagoSession_RaceLaps(6, 0, 1) == 3);
	StartRace(RELIC_RACE, 1);
	game.levelID = 6;
	game.timeCratesInLEV = 10;
	drivers[0].timeElapsedInRace = 91000;
	Cross(0);
	PlayLevel_EndRace(&game, false);
	REQUIRE(ArchipelagoSession_RelicGrade() == 0);
	return_to(N_SANITY_BEACH, 6, 6);
	APHub_PadDisplay(6, true, &display);
	REQUIRE(display.count == 0);
	puts("platinum");
}

static void wait_live(void);
static void trophy_start(void);
// Every crate broken pays the Perfect, also on a run too slow for a relic.
static void run_perfect(void)
{
	enum { PERFECT = 35012401 };
	data.RelicTime[18] = 96000;
	data.RelicTime[19] = 86400;
	data.RelicTime[20] = 76800;
	wait_live();
	REQUIRE(warp(N_SANITY_BEACH, 6) == 6);
	trophy_start();
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	return_to(N_SANITY_BEACH, 6, 6);
	for (int broken = 9; broken <= 10; ++broken)
	{
		challenge_start(AP_CONTENT_MODE_RELIC, broken == 10, 6);
		game.timeCratesInLEV = 10;
		drivers[0].numTimeCrates = broken;
		drivers[0].timeElapsedInRace = broken == 10 ? 200000 : 84000;
		Cross(0);
		PlayLevel_EndRace(&game, false);
		REQUIRE(ArchipelagoSession_RelicGrade() == (broken == 10 ? -1 : 1));
		if (broken == 9)
		{
			wait_for(35012001);
			wait_for(35012101);
			REQUIRE(!ap_net_location_checked(PERFECT));
		}
		else { wait_for(PERFECT); }
		return_to(N_SANITY_BEACH, 6, 6);
	}
	REQUIRE(!ap_net_location_checked(35012201));
	puts("perfect");
}

int AP_RelicArtPrepare(void);
struct Model *AP_RelicArtModel(int value, int lit);
// Numbered, cycling and progressive crates on a level's own three crates. The
// disc models are stand-ins; the room, rules, session and result are real.
static bool s_crateArt = true;
static struct Model s_crateModels[21][2];
int AP_RelicArtPrepare(void) { return s_crateArt; }
struct Model *AP_RelicArtModel(int value, int lit) { return &s_crateModels[value + 10][lit != 0]; }
static struct Instance s_crates[3];
static void crates_stand(void)
{
	static struct Model models[3] = {{.id = STATIC_TIME_CRATE_01}, {.id = STATIC_TIME_CRATE_02}, {.id = STATIC_TIME_CRATE_03}};
	static struct InstDef defs[3];
	static struct Level level;
	level = (struct Level){.numInstances = 3, .ptrInstDefs = defs};
	for (int i = 0; i < 3; ++i)
	{
		s_crates[i] = (struct Instance){.model = &models[i], .instDef = &defs[i], .scale = {0x1000, 0x1000, 0x1000}};
		defs[i] = (struct InstDef){.model = &models[i], .modelID = models[i].id, .ptrInstance = &s_crates[i]};
	}
	game.level1 = &level;
	game.timeCratesInLEV = 3;
	game.frozenTimeRemaining = 0;
	game.elapsedEventTime = 0;
	AP_RelicRuntimeReset();
	ArchipelagoSession_RelicCrates();
}
static void crates_restart(void)
{
	REQUIRE(ArchipelagoSession_Restart() && ArchipelagoSession_RaceLaps(6, 0, 1) == 3);
	StartRace(RELIC_RACE, 1);
	game.levelID = 6;
	crates_stand();
}
static void crates_break(int values[3])
{
	for (int i = 0; i < 3; ++i)
	{
		REQUIRE(AP_RelicRuntimeHit(&game, &drivers[0], &s_crates[i]));
		values[i] = game.timeCrateTypeSmashed;
		drivers[0].numTimeCrates++;
	}
}
static void run_crates(void)
{
	data.RelicTime[18] = 96000;
	data.RelicTime[19] = 86400;
	data.RelicTime[20] = 76800;
	wait_live();
	REQUIRE(warp(N_SANITY_BEACH, 6) == 6);
	trophy_start();
	REQUIRE(!ArchipelagoSession_NumbersCrates());
	crates_stand();
	REQUIRE(!AP_RelicRuntimeActive());
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	return_to(N_SANITY_BEACH, 6, 6);

	challenge_start(AP_CONTENT_MODE_RELIC, false, 6);
	REQUIRE(ArchipelagoSession_NumbersCrates());
	s_crateArt = false;
	crates_stand();
	REQUIRE(!AP_RelicRuntimeActive() && ArchipelagoSession_ChallengeError());
	s_crateArt = true;
	int first[3], after[3];
	crates_restart();
	REQUIRE(AP_RelicRuntimeActive() && !ArchipelagoSession_ChallengeError());
	crates_break(first);
	int frozen = 0, penalty = 0;
	for (int i = 0; i < 3; ++i)
	{
		REQUIRE(first[i] == -5 || first[i] == 0 || first[i] == 7);
		if (first[i] > 0) { frozen += first[i] * 960; }
		else { penalty -= first[i] * 960; }
	}
	REQUIRE(game.frozenTimeRemaining == frozen && game.elapsedEventTime == penalty);
	char label[24];
	REQUIRE(ArchipelagoSession_FreezeLabel(&game, &drivers[0], label, sizeof(label)) == (frozen > 0));
	puts("numbered");
	fflush(stdout);
	const ctr_relic_config *cfg = &ctr_cfg.relic_boxes;
	for (int i = 0; i < 1000 && cfg->received < 3; ++i) { poll(); }
	REQUIRE(cfg->levels == 5 && cfg->received == 3);
	// The running attempt keeps the level it started with.
	drivers[0].numTimeCrates = 0;
	crates_break(after);
	REQUIRE(!memcmp(first, after, sizeof(first)));
	crates_restart();
	crates_break(after);
	for (int i = 0; i < 3; ++i) { REQUIRE(after[i] == first[i] + 1); }
	puts("upgraded");
	// Under ten seconds, less than the bonus: still a valid finish.
	drivers[0].timeElapsedInRace = 5 * 960;
	Cross(0);
	PlayLevel_EndRace(&game, false);
	REQUIRE(!ArchipelagoSession_ChallengeError() && ArchipelagoSession_RelicGrade() == 2);
	for (int code = 35012001; code <= 35012401; code += 100) { if (code != 35012301) { wait_for(code); } }
	puts("paid");
}

static void shuffle_box(int index)
{
	struct APBoxSpot spot;
	REQUIRE(ArchipelagoSession_BoxCount() == 15);
	const int picked[] = {1, 3, 7};
	REQUIRE(ArchipelagoSession_Box(index, &spot) && !spot.ghost && spot.number == picked[index]);
	REQUIRE(spot.code == 35014074 + picked[index]);
	REQUIRE(ArchipelagoSession_BreakBox(index, spot.code));
	wait_for(spot.code);
	REQUIRE(!ArchipelagoSession_BreakBox(index, spot.code));
}

static void run_shuffle(void)
{
	for (int i = 0; i < 2500 && (!ap_net_doors_ready() || !APHub_Live()); ++i) { poll(); }
	REQUIRE(APHub_Live() && ArchipelagoKart_Racer() == CRASH_BANDICOOT);
	for (int i = 1; i <= NITROS_OXIDE; ++i)
	{
		REQUIRE(ArchipelagoKart_RacerState(i) == AP_RACER_LOCKED);
		REQUIRE(ArchipelagoKart_Check(i) == AP_KART_BAD_RACER);
	}
	puts("locked");
	for (int i = 0; i < 2500 && ArchipelagoKart_RacerState(PENTA_PENGUIN) != AP_RACER_AVAILABLE; ++i) { poll(); }
	for (int racer = 1; racer <= NITROS_OXIDE; ++racer)
	{
		pad_world_reset(N_SANITY_BEACH, 0);
		sdata->queueReady = 1;
		REQUIRE(ArchipelagoKart_RacerState(racer) == AP_RACER_AVAILABLE);
		int before = stoppedVoices;
		REQUIRE(APHub_Select(racer));
		REQUIRE(stoppedVoices == before + 1);
		REQUIRE(data.characterIDs[0] == racer && sdata->advProgress.characterID == racer);
		SVec3 position;
		s16 heading;
		REQUIRE(APHub_Spawn(NULL, N_SANITY_BEACH, &position, &heading));
	}
	puts("unlocked");
	data.RelicTime[12] = 96000;
	data.RelicTime[13] = 86400;
	data.RelicTime[14] = 76800;
	REQUIRE(warp(N_SANITY_BEACH, 6) == TIGER_TEMPLE);
	StartRace(0, 1);
	game.levelID = TIGER_TEMPLE;
	game.numLaps = ArchipelagoSession_RaceLaps(TIGER_TEMPLE, 0, 1);
	sdata->Loading.stage = LOAD_IDLE;
	shuffle_box(0);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011005);
	return_to(N_SANITY_BEACH, 6, TIGER_TEMPLE);
	challenge_start(AP_CONTENT_MODE_CTR, true, TIGER_TEMPLE);
	struct APBoxSpot spot;
	REQUIRE(!ArchipelagoSession_Box(0, &spot));
	shuffle_box(1);
	ArchipelagoSession_CollectLetter(&drivers[0], STATIC_C);
	ArchipelagoSession_CollectLetter(&drivers[0], STATIC_T);
	ArchipelagoSession_CollectLetter(&drivers[0], STATIC_R);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35012305);
	return_to(N_SANITY_BEACH, 6, TIGER_TEMPLE);
	challenge_start(AP_CONTENT_MODE_RELIC, false, TIGER_TEMPLE);
	REQUIRE(!ArchipelagoSession_Box(0, &spot) && !ArchipelagoSession_Box(1, &spot));
	game.timeCratesInLEV = 10;
	drivers[0].timeElapsedInRace = 91000;
	shuffle_box(2);
	REQUIRE(!drivers[0].numTimeCrates && drivers[0].timeElapsedInRace == 91000 && game.timeCratesInLEV == 10);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35012005);
	REQUIRE(ArchipelagoSession_RelicGrade() == 0);
	return_to(N_SANITY_BEACH, 6, TIGER_TEMPLE);
	puts("shared-boxes");
	run_cup(7);
	run_boss();
}

#include <game/LOAD/LOAD_AdventureRoster.h>

// Use the same host and finalization as the model queue, admitting the whole field.
static int load_hosted_grid(void)
{
	const int count = LOAD_AdventureRoster(game.numPlyrCurrGame);
	// The loader also preserves the garage's boss slot on unmanaged fields.
	const int keep = game.numPlyrCurrGame + ((game.gameMode1 & ADVENTURE_BOSS) != 0);
	LOAD_RosterFinalize(keep, count);
	if (count) { game.numBotsNextGame = count - game.numPlyrCurrGame; }
	return count;
}

#include "combined_fixture.c"
#include "podium_fixture.c"
#include "laps_fixture.c"
#include "pickups_fixture.c"
#include "letters_fixture.c"
#include "ladder_fixture.c"
#include "arena_fixture.c"
#include "oxide_fixture.c"
#include "kits_fixture.c"
#include "bosscup_fixture.c"
#include "seat_fixture.c"
#include "racers_fixture.c"
#include "final_fixture.c"
#include "team_fixture.c"
#include "progress_fixture.c"
#include "gates_fixture.c"
#include "tracks_fixture.c"
#include "hidden_fixture.c"
#include "pickup_colours_fixture.c"
#include "skins_fixture.c"
#include "fill_fixture.c"
#include "reports_fixture.c"

// Another player's death ends a race this player leads. The next loss is sent.
static bool fed(const char *text)
{
	int color;
	bool found = false;
	sdata->frameCounter++;
	for (int i = 0; i < 6; ++i)
	{
		const char *line = ArchipelagoSession_FeedLine(i, &color);
		found |= line && !strcmp(line, text);
	}
	return found;
}

static void death_race(bool physical)
{
	challenge_at(AP_CONTENT_MODE_CTR, physical, 6, 6);
	lights();
	game.numBotsNextGame = TEST_DRIVERS - 1;
	for (int i = 0; i < TEST_DRIVERS; ++i) { game.driversInRaceOrder[i] = &drivers[i]; }
	AP_RaceAttempt_OnLevelStart(&game);
}

static void run_death(void)
{
	wait_live();
	ArchipelagoSession_ApplyOptions((struct APOptions){.deathLink = 3});
	for (int i = 0; i < 100; ++i) { poll(); }
	puts("joined");
	bool ignored = false;
	for (int i = 0; i < 2500 && !ignored; ++i) { poll(); ignored = fed("BOB: NOT IN A RACE"); }
	REQUIRE(ignored);

	death_race(true);
	hold(0, 700);
	wait_for(RUNG_HELD_1ST);
	const int checked = ap_net_checked_count();
	puts("leading");
	for (int i = 0; i < 2500 && !(game.gameMode1 & END_OF_RACE); ++i) { poll(); }
	REQUIRE((game.gameMode1 & END_OF_RACE) && AP_RaceAttemptIsForcedLoss());
	REQUIRE(drivers[0].driverRank == RIVAL && drivers[RIVAL].driverRank == 0);
	bool told = false;
	for (int i = 0; i < 500; ++i) { poll(); told |= fed("DEATHLINK: BOB"); }
	REQUIRE(told);
	REQUIRE(ap_net_checked_count() == checked && !ap_net_checks_in_flight());
	puts("forced");

	return_to(N_SANITY_BEACH, 6, 6);
	death_race(false);
	REQUIRE(!AP_RaceAttemptIsForcedLoss());
	Cross(RIVAL);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(RUNG_ANY);
	puts("lost");
	return_to(N_SANITY_BEACH, 6, 6);
	death_race(false);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	puts("won");
}

// A room sends every trap. Each waits in the client once, through a restart too.
static int waiting_traps(void)
{
	int armed, warning, active;
	AP_TrapDiagCounts(&armed, &warning, &active, NULL);
	return armed + warning + active;
}

static void settle(int count)
{
	for (int i = 0; i < 2500 && (!ap_net_doors_ready() || waiting_traps() < count); ++i) { poll(); }
	for (int i = 0; i < 100; ++i) { poll(); }
	REQUIRE(ap_net_doors_ready() && waiting_traps() == count);
}

static void run_traps(char **args, unsigned long long room)
{
	game.gameMode1 = MAIN_MENU;
	settle(0);
	puts("no-traps");
	// Archived rooms agree only on the prefix preceding Classic GTA.
	// Check every identity, including refusal of new traps in an old room.
	const bool expanded = AP_TrapResolveEffect(&ctr_trap_identities, AP_TRAP_ITEM_INDEX_MAX) >= 0;
	const int expected = expanded ? AP_TRAP_ITEM_MAP_COUNT : AP_TRAP_CLASSIC_GTA;
	REQUIRE(ctr_trap_identities.required && ctr_trap_identities.state == AP_TRAP_IDS_VALID);
	for (int i = 0; i < AP_TRAP_ITEM_MAP_COUNT; ++i)
	{
		const AP_TrapItemRow row = AP_TRAP_ITEM_MAP[i];
		REQUIRE(AP_TrapResolveEffect(&ctr_trap_identities, row.index) == (i < expected ? row.effect : -1));
	}
	settle(expected);
	puts("all-traps");
	ArchipelagoSession_Close();
	REQUIRE(!waiting_traps());
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	settle(0);
	puts("replayed");
	settle(1);
	puts("one-more");
}

static void run_custom(const char *scenario, char **args)
{
	struct NativeTrackScanResult result;
	REQUIRE(NativeTrackLibrary_Refresh(args[4], &result));
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	for (int i = 0; i < 2500 && !ap_net_is_connected() && ap_net_status() != AP_NET_STATUS_ERROR; ++i) { poll(); }
	if (args[5][0])
	{
		REQUIRE(!ap_net_is_connected() && ap_net_status() == AP_NET_STATUS_ERROR);
		REQUIRE(!ap_content_plan_active() && !ap_net_send_attempts());
		REQUIRE(strstr(ap_net_last_error(), args[5]));
		puts("refused");
		return;
	}
	const bool oxide = !strcmp(scenario, "oxide") || !strcmp(scenario, "chaos"), plain = !strcmp(scenario, "default");
	const bool traps = !strcmp(scenario, "traps") || !strncmp(scenario, "racer", 5);
	REQUIRE(ap_net_is_connected() && result.installed == (!strcmp(scenario, "tracks") ? 7 : !strcmp(scenario, "fill") || !strcmp(scenario, "seats") ? 4 : !strcmp(scenario, "racerpinned") ? 3 : oxide || plain || traps ? 2 : 1));
	const unsigned long long room = ArchipelagoSession_Room();
	run_reports(!strcmp(scenario, "pickups") || !strcmp(scenario, "boxes") || !strcmp(scenario, "letters1"));
	if (oxide || plain) { run_oxide(oxide, args, room); return; }
	if (!strcmp(scenario, "traps")) { run_traps(args, room); return; }
	if (!strcmp(scenario, "shop")) { run_shop(args, room); return; }
	if (!strcmp(scenario, "challenge")) { run_challenge(); return; }
	if (!strcmp(scenario, "shuffle")) { run_shuffle(); return; }
	if (!strcmp(scenario, "combined")) { run_combined(); return; }
	if (!strcmp(scenario, "podium")) { run_podium(); return; }
	if (!strcmp(scenario, "laps")) { run_laps(); return; }
	if (!strncmp(scenario, "letters", 7)) { run_letters(); return; }
	if (!strncmp(scenario, "ladder", 6)) { run_ladder(args, room, scenario[6] == '2'); return; }
	if (!strcmp(scenario, "pickups")) { run_pickups(); return; }
	if (!strcmp(scenario, "perfect")) { run_perfect(); return; }
	if (!strcmp(scenario, "crates")) { run_crates(); return; }
	if (!strcmp(scenario, "death")) { run_death(); return; }
	if (!strcmp(scenario, "arena")) { run_arena(); return; }
	if (!strcmp(scenario, "kits")) { run_kits(); return; }
	if (!strcmp(scenario, "bosscup")) { run_bosscup(); return; }
	if (!strcmp(scenario, "seat")) { run_seat(); return; }
	if (!strcmp(scenario, "racer")) { run_racer(args, room); return; }
	if (!strcmp(scenario, "racerstart")) { run_racer_starter(); return; }
	if (!strcmp(scenario, "racertwo")) { run_racer_two(); return; }
	if (!strcmp(scenario, "racerhit")) { run_racer_hit(); return; }
	if (!strcmp(scenario, "racerrival")) { run_racer_rivals(true); return; }
	if (!strcmp(scenario, "racerplain")) { run_racer_rivals(false); return; }
	if (!strncmp(scenario, "racerfinal", 10)) { run_final(args, room); return; }
	if (!strncmp(scenario, "racerprog", 9) || !strncmp(scenario, "racertree", 9)) { run_progress(); return; }
	if (!strncmp(scenario, "racerteam", 9)) { run_team(); return; }
	if (!strncmp(scenario, "racergates", 10)) { run_gates(); return; }
	if (!strncmp(scenario, "racergrid", 9)) { run_grid(); return; }
	if (!strcmp(scenario, "racerpinned")) { run_pinned(); return; }
	if (!strncmp(scenario, "racerhidden", 11)) { run_hidden(args, room); return; }
	if (!strncmp(scenario, "racerreveal", 11)) { run_reveal(); return; }
	if (!strncmp(scenario, "racerpickup", 11)) { run_pickup_colours(); return; }
	if (!strcmp(scenario, "racerskins")) { run_skins(args, room); return; }
	if (!strcmp(scenario, "racerboss")) { run_racer_boss(false); return; }
	if (!strcmp(scenario, "racerbosscup")) { run_racer_boss(true); return; }
	if (!strcmp(scenario, "tracks")) { run_tracks(); return; }
	if (!strcmp(scenario, "fill")) { run_fill(); return; }
	if (!strcmp(scenario, "seats")) { run_seats(); return; }
	if (!strcmp(scenario, "ctrfirst")) { run_ctr_first(); return; }
	REQUIRE(room && ap_content_plan_pad(3)->trophy_location == 35206400);
	if (!strcmp(scenario, "disconnect"))
	{
		for (int i = 0; i < 2500 && !ap_net_doors_ready(); ++i) { poll(); }
		sdata->queueReady = 0;
		pick_event(0, 104);
		puts("launch-pending");
		for (int i = 0; i < 2500 && ap_net_is_connected(); ++i) { poll(); }
		REQUIRE(!ap_net_is_connected());
		APHub_Tick();
		REQUIRE(!APHub_Pending() && sdata->Loading.stage == LOAD_IDLE);
		sdata->queueReady = 1;
		for (int i = 0; i < 5500 && (!ap_net_is_connected() || !ap_net_doors_ready()); ++i) { poll(); APHub_Tick(); }
		REQUIRE(ap_net_is_connected() && ap_net_doors_ready() && !APHub_Pending() && sdata->Loading.stage == LOAD_IDLE);
		puts("launch-cancelled");
		return;
	}
	int level = warp(N_SANITY_BEACH, 3);
	REQUIRE(level == NATIVE_TRACK_CUSTOM_ID_BASE);
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), level);
	REQUIRE(NativeTrackLibrary_IsOffered(track, NATIVE_TRACK_DETECTED_ARCADE));
	REQUIRE(strcmp(track->title, "Garden Speedway") == 0);
	struct LoadQueueSlot lev = {.type_UNUSED = LT_NATIVE_TRACK_LEV, .subfileIndex = level};
	struct LoadQueueSlot vrm = {.type_UNUSED = LT_NATIVE_TRACK_VRM, .subfileIndex = level};
	if (!strncmp(scenario, "swap-", 5))
	{
		puts("before-read");
		REQUIRE(getchar() == 'x');
	}
	out_of_memory = !strcmp(scenario, "low-memory");
	if (out_of_memory || !strncmp(scenario, "swap-", 5))
	{
		sdata->queueReady = 1;
		sdata->queueLength = 2;
		sdata->queueSlots[0] = !strcmp(scenario, "swap-vrm") ? vrm : lev;
		sdata->queueSlots[1] = lev;
		sdata->Loading.stage = LOAD_IDLE;
		LOAD_NextQueuedFile();
		REQUIRE(sdata->queueLength == 0 && sdata->Loading.stage == LOAD_REQUESTED);
		REQUIRE(sdata->Loading.Lev_ID_To_Load == N_SANITY_BEACH && (GAME_ADD_CONFIG_0 & ADVENTURE_ARENA));
		REQUIRE(!(GAME_ADD_CONFIG_0 & MAIN_MENU) && AdventureSession_HasPadHost());
		return_to(N_SANITY_BEACH, 3, level);
		char status[64], bank[64];
		ArchipelagoSession_HubStatus(status, sizeof(status), bank, sizeof(bank));
		REQUIRE(strstr(status, "LOAD FAILED"));
		REQUIRE(!uploads && !relocations && !ap_net_send_attempts());
		puts("blocked");
		return;
	}
	REQUIRE(LOAD_NativeTrackFile(&vrm) && LOAD_NativeTrackFile(&lev));
	REQUIRE(uploads == 1 && relocations == 1);
	// Exit before the finish and use the physical pad again.
	MainRaceTrack_RequestLoad(N_SANITY_BEACH);
	return_to(N_SANITY_BEACH, 3, level);
	REQUIRE(warp(N_SANITY_BEACH, 3) == level);
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	const bool four = !strcmp(scenario, "four");
	const bool boxes = four || !strcmp(scenario, "boxes");
	const int rooBox = four ? 35014016 : 35014015;
	struct APBoxSpot spot;
	sdata->Loading.stage = LOAD_IDLE;
	if (boxes)
	{
		char name[80], value[80];
		REQUIRE(APHub_Summary(0, 0, NULL, 0, NULL, 0) == 11);
		REQUIRE(APHub_Summary(1, 0, NULL, 0, NULL, 0) == 7);
		REQUIRE(APHub_Summary(2, 0, name, sizeof(name), value, sizeof(value)) == 8);
		REQUIRE(!strcmp(value, "310/310 LEFT"));
		static const int totals[] = {66, 40, 68, 68, 68, 268, 15};
		for (int k = 0; k < (int)len(totals); ++k)
		{
			REQUIRE(APHub_Summary(2, k + 1, name, sizeof(name), value, sizeof(value)) == 8);
			REQUIRE(atoi(value) == totals[k]);
		}
		REQUIRE(ArchipelagoSession_BoxCount() == 15 && ArchipelagoSession_Box(0, &spot));
		REQUIRE(spot.code == 35206420 && spot.x == 3800 && spot.y == 648 && spot.z == -556 && !spot.ghost);
		REQUIRE(!ArchipelagoSession_BreakBox(0, spot.code + 1));
		game.gameMode1 |= PAUSE_1;
		REQUIRE(ArchipelagoSession_PauseProgress(value, sizeof(value)) && !strcmp(value, "AP BOXES 0/15"));
		REQUIRE(!ArchipelagoSession_BreakBox(0, spot.code));
		game.gameMode1 &= ~PAUSE_1;
		REQUIRE(ArchipelagoSession_BreakBox(0, spot.code));
		REQUIRE(!ArchipelagoSession_BreakBox(0, spot.code));
		wait_for(35206420);
		REQUIRE(ArchipelagoSession_PauseProgress(value, sizeof(value)) && !strcmp(value, "AP BOXES 1/15"));
		REQUIRE(APHub_Summary(2, 6, name, sizeof(name), value, sizeof(value)) == 8);
		REQUIRE(!strcmp(value, "267/268 LEFT"));
	}
	else { REQUIRE(!ArchipelagoSession_BoxCount()); }
	Cross(RIVAL);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	REQUIRE(ap_net_send_attempts() == (int)boxes);
	ArchipelagoSession_Restart();
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	REQUIRE(game.numLaps == 3);
	if (boxes)
	{
		REQUIRE(!ArchipelagoSession_Box(0, &spot) && ArchipelagoSession_Box(1, &spot));
		REQUIRE(ArchipelagoSession_BreakBox(1, 35206421));
		wait_for(35206421);
	}
	const bool offline = !strcmp(scenario, "offline");
	if (offline)
	{
		puts("racing");
		for (int i = 0; i < 2500 && ap_net_is_connected(); ++i) { poll(); }
		REQUIRE(!ap_net_is_connected());
	}
	Cross(0);
	PlayLevel_EndRace(&game, false);
	if (offline)
	{
		REQUIRE(!ap_net_is_connected() && ap_net_send_attempts() == 1);
		puts("queued");
		for (int i = 0; i < 5500 && !ap_net_is_connected(); ++i) { poll(); }
		REQUIRE(ap_net_is_connected());
	}
	wait_for(35206400);
	return_to(N_SANITY_BEACH, 3, level);
	struct APHubRow replay;
	REQUIRE(APHub_Row(1, 3, 0, &replay) && replay.launch && replay.complete == !boxes && replay.remaining == (boxes ? 13 : 0));
	int sent = ap_net_send_attempts();
	REQUIRE(warp(N_SANITY_BEACH, 3) == level);
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	poll();
	REQUIRE(ap_net_send_attempts() == sent);
	return_to(N_SANITY_BEACH, 3, level);
	puts("custom-return");
	const bool guided = !strcmp(scenario, "guided"), explore = !strcmp(scenario, "explore");
	if (boxes)
	{
		int retail = warp(N_SANITY_BEACH, 6);
		REQUIRE(retail == ROO_TUBES);
		StartRace(0, 1);
		game.levelID = retail;
		sdata->Loading.stage = LOAD_IDLE;
		game.numLaps = ArchipelagoSession_RaceLaps(retail, 0, 1);
		REQUIRE(ArchipelagoSession_BoxCount() == 15 && ArchipelagoSession_Box(0, &spot));
		REQUIRE(spot.code == rooBox && !ArchipelagoSession_BreakBox(0, 35206420));
		REQUIRE(ArchipelagoSession_BreakBox(0, spot.code));
		wait_for(rooBox);
		MainRaceTrack_RequestLoad(N_SANITY_BEACH);
		return_to(N_SANITY_BEACH, 6, retail);
		puts("boxes-return");
	}
	run_cup(four ? 6 : boxes ? 5 : guided ? 3 : explore ? 4 : 2);
	run_boss();
	if (guided || explore || boxes)
	{
		for (int i = 0; i < 50; ++i) { poll(); }
		char status[64], bank[64];
		ArchipelagoSession_HubStatus(status, sizeof(status), bank, sizeof(bank));
		REQUIRE(!!strstr(status, "GOAL MET") == (guided || (boxes && !four)));
		if (four)
		{
			REQUIRE(strstr(status, "BOSSES 1/4"));
			const int rivals[] = {9, 8, 10, 11};
			for (int i = 0; i < 4; ++i) { REQUIRE(ap_content_plan_bosses()->opponent[i] == rivals[i]); }
		}
		if (explore)
		{
			win_garage(1, 2);
		}
		puts(four ? "one-of-four" : "goal");
	}
	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_for(35206400);
	REQUIRE(ArchipelagoSession_Room() == room && ap_net_location_checked(35011204) && ap_net_location_checked(35011100));
	if (four)
	{
		for (int i = 0; i < 2500 && !ap_net_boss_won_known(); ++i) { poll(); }
		int won = -1;
		REQUIRE(APHub_BossGoal(&won) == 4 && won == 1);
	}
	if (boxes)
	{
		REQUIRE(ap_net_location_checked(rooBox) && ap_net_location_checked(35206420) && ap_net_location_checked(35206421));
	}
	puts("resumed");
	if (four)
	{
		// The isolated handler supplies the access items after the reconnect check.
		for (int i = 0; i < 2500 && (APHub_ItemCount(0) < 16 || APHub_ItemCount(14) < 3); ++i) { poll(); }
		REQUIRE(APHub_ItemCount(0) >= 16 && APHub_ItemCount(14) >= 3);
		for (int boss = 1; boss < 4; ++boss) { win_garage(boss, 4); }
		puts("four-wins");
	}
}

static void run_cup(int practice)
{
	const int levels[][4] = {{13, 6, 2, 12}, {13, 12, 8, 16}, {4, 1, 9, 12}, {16, 11, 17, 13}, {11, 4, 5, 1}, {5, 12, 13, 9}, {2, 8, 17, 13}, {2, 7, 4, 0}, {4, 1, 9, 12}};
	const int pad = practice == 7 ? 100 : 104;
	const int hub = GEM_STONE_VALLEY;
	int level = warp(hub, pad);
	const struct AdventureRewardTotals totals = AdventureSession_Totals();
	REQUIRE(totals.keys >= 2 && totals.tokensByColor[4] >= 4);
	char status[48], bank[64];
	ArchipelagoSession_HubStatus(status, sizeof(status), bank, sizeof(bank));
	REQUIRE(strstr(status, practice >= 9 ? "/" : practice == 8 ? "/168" : practice == 7 ? "6/376" : practice >= 5 ? "4/310" : practice >= 3 ? "1/42" : practice == 2 ? "1/76" : " 5/427"));
	REQUIRE((GAME_ADD_CONFIG_0 & ADVENTURE_CUP) && RaceField_IsPurpleGemCupRace(GAME_ADD_CONFIG_0, s_gt.cup.cupID));
	REQUIRE(ArchipelagoSession_RaceLaps(level, 0, 1) == 1);
	ArchipelagoSession_Restart();
	REQUIRE(ArchipelagoSession_RaceLaps(level, 0, 1) == 1);
	REQUIRE(ArchipelagoSession_CupExit() == hub);
	MainRaceTrack_RequestLoad(hub);
	REQUIRE(ArchipelagoSession_CupID() < 0);
	return_to(hub, pad, level);
	level = warp(hub, pad);
	struct Driver field[5] = {0};
	struct GameTracker *g = GAME_TRACKER;
	g->gameMode1 = ADVENTURE_MODE | ADVENTURE_CUP;
	g->numBotsNextGame = 4;
	for (int i = 0; i < 5; i++)
	{
		field[i].driverID = i;
		field[i].driverRank = i;
		g->drivers[i] = g->driversInRaceOrder[i] = &field[i];
	}
	data.cupPointsPerPosition[0] = 9;
	data.cupPointsPerPosition[1] = 6;
	data.cupPointsPerPosition[2] = 3;
	data.cupPointsPerPosition[3] = 1;
	int attempts = ap_net_send_attempts();
	for (int i = 0; i < 4; i++)
	{
		REQUIRE(level == (practice >= 9 ? ap_content_plan_pad(pad)->legs[i].retail_id : levels[practice][i]) && g->cup.trackIndex == i && g->cup.cupID == 4);
		g->levelID = level;
		sdata->Loading.stage = LOAD_IDLE;
		g->numLaps = ArchipelagoSession_RaceLaps(level, i, 1);
		REQUIRE(g->numLaps == 1);
		if ((practice == 5 && i == 2) || (practice == 6 && i == 3))
		{
			struct APBoxSpot ghost;
			REQUIRE(ArchipelagoSession_Box(0, &ghost) && ghost.ghost);
			REQUIRE(!ArchipelagoSession_BreakBox(0, ghost.code));
		}
		field[0].lapIndex = 1;
		if (practice == 9)
		{
			ArchipelagoSession_LapCompleted(&field[1]);
			ArchipelagoSession_LapCompleted(&field[0]);
			ArchipelagoSession_TenWumpa(&field[0]);
		}
		if (practice == 10) { pickups_race(ap_content_plan_pad(pad)->legs[i].track_id, true); }
		struct CupStandingsFrame page = {.timer = UI_CUP_STANDINGS_DONE_FRAME, .numDrivers = 5, .cupID = 4, .trackCount = 4};
		UI_CupStandings_Finish(&page);
		REQUIRE(data.cupPositionPerPlayer[0] == 0);
		// Each first-place leg in the two 427-check rooms pays four podium checks.
		// Retail revisits Roo's Tubes, whose checks already paid on the trophy race.
		if (practice <= 1 && level != 6) { attempts += 4; }
		REQUIRE(practice >= 8 || ap_net_send_attempts() == attempts + (i == 3));
		page.totals = true;
		UI_CupStandings_Finish(&page);
		REQUIRE(sdata->Loading.stage == LOAD_REQUESTED);
		level = sdata->Loading.Lev_ID_To_Load;
	}
	REQUIRE(level == hub && g->cup.trackIndex == 0 && !g->cup.points[0]);
	REQUIRE((GAME_ADD_CONFIG_0 & ADVENTURE_ARENA) && (GAME_REMOVE_CONFIG_0 & ADVENTURE_CUP));
	wait_for(35011204);
	return_to(hub, pad, practice >= 9 ? ap_content_plan_pad(pad)->legs[3].retail_id : levels[practice][3]);
	puts("cup-return");
}
static void run_boss(void)
{
	pad_world_reset(N_SANITY_BEACH, 0);
	struct AdventureGarageView garage;
	AdventureSession_ArriveGarage(N_SANITY_BEACH);
	AdventureSession_Garage(N_SANITY_BEACH, &garage);
	REQUIRE(garage.available && garage.enterable && !garage.complete);
	REQUIRE(garage.level == 6 && garage.boss.weapons == ADV_BOSS_RIPPER_ROO);
	pick_event(1, AP_HUB_GARAGE);
	APHub_Tick();
	REQUIRE(APHub_TakeGarage() && !APHub_TakeGarage());
	REQUIRE(AdventureSession_BeginGarage(N_SANITY_BEACH));
	REQUIRE(AdventureSession_GarageBegun());
	REQUIRE(AdventureSession_EnterGarage(N_SANITY_BEACH) == garage.level);
	REQUIRE(AdventureSession_Boss(0)->character == garage.boss.character);
	int before = ap_net_send_attempts();
	for (int retry = 0; retry <= 1; retry++)
	{
		StartRace(ADVENTURE_BOSS, 1);
		game.levelID = garage.level;
		game.bossID = 0;
		game.numLaps = ArchipelagoSession_RaceLaps(game.levelID, 0, 1);
		REQUIRE(game.numLaps == 3);
		if (!retry) { Cross(RIVAL); }
		Cross(0);
		PlayLevel_EndRace(&game, false);
		REQUIRE(ap_net_send_attempts() == before + retry);
	}
	wait_for(35011100);
	pad_world_reset(N_SANITY_BEACH, 0);
	AdventureSession_ArriveGarage(N_SANITY_BEACH);
	AdventureSession_Garage(N_SANITY_BEACH, &garage);
	REQUIRE(garage.complete);
	puts("boss-return");
}

int main(int argc, char **argv)
{
	REQUIRE(argc == 4 || argc == 6);
	int practice = !strcmp(argv[3], "practice");
	setvbuf(stdout, NULL, _IOLBF, 0);
	pad_world_init();
	pad_world_reset(N_SANITY_BEACH, 0);
	test_doors();
	test_hub_map();
	if (argc == 6)
	{
		run_custom(argv[3], argv);
		ArchipelagoSession_Close();
		NativeTrackLibrary_Shutdown();
		return 0;
	}
	REQUIRE(!ArchipelagoSession_Connect("ap-demo-proof", argv[1], "AppieCTR", "", argv[2]));
	int level = warp(N_SANITY_BEACH, 6);
	REQUIRE(level == 6);
	unsigned long long room = ArchipelagoSession_Room();
	REQUIRE(room != 0);
	if (practice)
	{
		for (int i = 0; i < 1000 && !ap_net_doors_ready(); ++i) { poll(); }
		GAME_TRACKER->currAdvProfile.numTrophies = 13;
		GAME_TRACKER->currAdvProfile.numRelics = 7;
		GAME_TRACKER->currAdvProfile.numKeys = 1;
		GAME_TRACKER->currAdvProfile.numCtrTokens.total = 3;
		GAME_TRACKER->currAdvProfile.numCtrTokens.color[4] = 2;
		poll();
		const struct AdventureRewardTotals totals = AdventureSession_Totals();
		REQUIRE(totals.trophies == 4 && totals.keys == 2 && totals.tokensByColor[4] == 4);
		REQUIRE(GAME_TRACKER->currAdvProfile.numTrophies == 13 && GAME_TRACKER->currAdvProfile.numRelics == 7);
		REQUIRE(GAME_TRACKER->currAdvProfile.numKeys == 1 && GAME_TRACKER->currAdvProfile.numCtrTokens.total == 3);
		REQUIRE(GAME_TRACKER->currAdvProfile.numCtrTokens.color[4] == 2);
		REQUIRE(AdventureSession_DoorRequirementMet(ADV_DOOR_BEACH_TO_GEMSTONE_VALLEY));
		REQUIRE(AdventureSession_DoorRequirementMet(ADV_DOOR_GEMSTONE_VALLEY_TO_CUPS));
	}
	StartRace(0, 1);
	game.levelID = level;
	game.numLaps = ArchipelagoSession_RaceLaps(level, 0, 1);
	REQUIRE(game.numLaps == 3);
	Cross(0);
	PlayLevel_EndRace(&game, false);
	wait_for(35011001);
	return_to(N_SANITY_BEACH, 6, level);
	puts("first-return");
	run_cup(practice);
	if (practice) { run_boss(); }
	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-demo-proof", argv[1], "AppieCTR", "", argv[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_for(35011204);
	REQUIRE(ArchipelagoSession_Room() == room && ap_net_location_checked(35011001));
	REQUIRE(ap_net_location_checked(35015104) && ap_net_location_checked(35015105));
	REQUIRE(ap_net_location_checked(35015107) && ap_net_location_checked(35015005));
	for (int i = 0; i < 80; ++i) { poll(); }
	const struct AdventureRewardTotals totals = AdventureSession_Totals();
	REQUIRE(totals.tokensByColor[4] == 4 && totals.keys >= 2);
	char status[48], bank[64];
	ArchipelagoSession_HubStatus(status, sizeof(status), bank, sizeof(bank));
	REQUIRE(strstr(status, practice ? " 23/427" : " 18/427"));
	if (practice) { REQUIRE(ap_net_location_checked(35011100)); }
	ArchipelagoSession_Close();
	REQUIRE(AdventureSession_Totals().trophies == AdventureSession_Progress()->totals.trophies);
	REQUIRE(AdventureSession_Totals().keys == AdventureSession_Progress()->totals.keys);
	puts("resumed");
	return 0;
}
