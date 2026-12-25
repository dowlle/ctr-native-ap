// Included by ArchipelagoSession.c. The crates a room adds to a custom track that
// has none: time crates in its Relic Race, weapon and Wumpa crates in its other
// races. LOAD_BorrowedModels.c takes the models from Dingo Canyon.
#include <ap_relic_host.h>
#include <ap_sanity_host.h>
#include <ap_trap_host.h>
#include <../include/platform/native_tizi_madness.h>

static const char s_fillName[] = "ap-fill";
// A time crate's pickup box, from its position.
static const struct BoundingBox s_timeCrateBox = {.min = {-92, -44, -92}, .max = {92, 140, 92}};
// Every weapon and Wumpa crate in Dingo Canyon has this hit box: a sphere above its base.
enum { FILL_HIT_FLAGS = 0x4c0, FILL_HIT_RADIUS = 76, FILL_HIT_LIFT = 48, FILL_PICKUPS = AP_CONTENT_MAX_FILL_WEAPONS + AP_CONTENT_MAX_FILL_FRUIT };

struct FillPickup { s16 pos[3], rot[3]; int model; };
// Copied at the start of a race: a new connection replaces the plan under a running one.
static struct
{
	int level, count, weapons, timeCrates;
	bool failed;
	struct FillPickup pickups[FILL_PICKUPS];
} s_fill;
// One fixed place per crate: the kart search remembers the hit boxes it met by address.
static struct BSP s_fillHitboxes[FILL_PICKUPS + 1];
static struct InstDef s_fillDefs[FILL_PICKUPS];

static const ctr_content_package *HostFillPackage(int level)
{
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	if (!s_ap.attached || !route->attempt || route->host_level != level || level < NATIVE_TRACK_CUSTOM_ID_BASE) { return NULL; }
	for (int i = 0; ap_content_plan_package(i); ++i)
	{
		if (ArchipelagoVenue_Level(ap_xvenue_source(i, 0)) == level) { return ap_content_plan_package(i); }
	}
	return NULL;
}

// On this practice track the player always holds a Mask.
int AP_TiziMadnessHostTrack(const struct GameTracker *g)
{
	const ctr_content_package *package = HostFillPackage(g->levelID);
	return package && CustomTrack_IsTiziMadness(package->lev_sha256, package->vrm_sha256);
}

enum APFill ArchipelagoSession_Fill(int level)
{
	const ctr_content_package *package = HostFillPackage(level);
	if (!package) { return AP_FILL_NONE; }
	if (ArchipelagoSession_Challenge() == AP_CHALLENGE_RELIC) { return package->fill_crate_count ? AP_FILL_TIME_CRATES : AP_FILL_NONE; }
	return package->fill_weapon_count || package->fill_fruit_count ? AP_FILL_PICKUPS : AP_FILL_NONE;
}

static bool HostFillBirth(int modelID, const s16 pos[3], const s16 angles[3])
{
	struct Model *model = GAME_TRACKER->modelPtr[modelID];
	struct Instance *inst = model ? INSTANCE_Birth3D(model, s_fillName, NULL) : NULL;
	if (!inst) { return false; }
	const SVec3 rot = {angles[0], angles[1], angles[2]};
	ConvertRotToMatrix(&inst->matrix, &rot);
	for (int axis = 0; axis < 3; ++axis) { inst->matrix.t[axis] = pos[axis]; }
	return true;
}

// Whether a pool entry is one of the added crates. A loaded checkpoint may move them.
static bool HostFillIs(const struct Instance *inst) { return inst->model && !strncmp(inst->name, s_fillName, sizeof s_fillName); }

static void HostFillRemove(void)
{
	struct Instance *next;
	for (struct Instance *i = (struct Instance *)GAME_TRACKER->JitPools.instance.taken.first; i; i = next)
	{
		next = i->next;
		if (HostFillIs(i)) { INSTANCE_Death(i); }
	}
}

// On every start and restart. All the crates of a track stand, or none.
void ArchipelagoSession_SpawnFill(void)
{
	struct GameTracker *g = GAME_TRACKER;
	const enum APFill fill = ArchipelagoSession_Fill(g->levelID);
	memset(&s_fill, 0, sizeof s_fill);
	if (fill == AP_FILL_NONE) { return; }
	const ctr_content_package *package = HostFillPackage(g->levelID);
	s_fill.level = g->levelID;
	bool stands = true;
	if (fill == AP_FILL_TIME_CRATES)
	{
		stands = g->timeCratesInLEV == 0;
		for (int i = 0; stands && i < package->fill_crate_count; ++i)
		{
			const ctr_content_fill_crate *crate = &package->fill_crates[i];
			static const s16 models[] = {STATIC_TIME_CRATE_01, STATIC_TIME_CRATE_02, STATIC_TIME_CRATE_03};
			stands = HostFillBirth(models[crate->type - 1], crate->pos, crate->rot);
		}
		if (stands) { g->timeCratesInLEV = s_fill.timeCrates = package->fill_crate_count; }
	}
	else
	{
		const int count = package->fill_weapon_count + package->fill_fruit_count;
		for (int i = 0; stands && i < count; ++i)
		{
			struct FillPickup *to = &s_fill.pickups[i];
			const int fruit = i - package->fill_weapon_count;
			to->model = fruit < 0 ? PU_RANDOM_CRATE : PU_FRUIT_CRATE;
			memcpy(to->pos, fruit < 0 ? package->fill_weapons[i].pos : package->fill_fruit[fruit].pos, sizeof to->pos);
			memcpy(to->rot, fruit < 0 ? package->fill_weapons[i].rot : package->fill_fruit[fruit].rot, sizeof to->rot);
			stands = HostFillBirth(to->model, to->pos, to->rot);
		}
		if (stands)
		{
			s_fill.count = count;
			s_fill.weapons = package->fill_weapon_count;
		}
	}
	if (!stands)
	{
		HostFillRemove();
		s_fill.failed = true;
		AP_LogLine("[TrackFill] could not place this track's added crates\n");
	}
}

bool ArchipelagoSession_FillFailed(void) { return s_fill.failed; }

static bool HostFillLive(const struct GameTracker *g) { return g && s_fill.level && s_fill.level == g->levelID; }

// Only a complete spawn of weapon or Wumpa crates populates the pickup list.
int AP_TrapHostHasFillPickups(const struct GameTracker *g) { return HostFillLive(g) && s_fill.count > 0; }
int AP_TrackFillRaceActive(const struct GameTracker *g) { return HostFillLive(g) && s_fill.timeCrates > 0; }
int AP_RelicArtIsFill(const struct Instance *inst) { return inst && s_fill.timeCrates > 0 && HostFillIs(inst); }

void AP_TrackFillCollide(struct GameTracker *g)
{
	const struct Driver *d = AP_TrackFillRaceActive(g) ? HostDriving() : NULL;
	if (!d) { return; }
	for (struct Instance *i = (struct Instance *)g->JitPools.instance.taken.first; i; i = i->next)
	{
		// A collected crate has no size left.
		const s32 *at = i->matrix.t;
		if (!HostFillIs(i) || i->scale.x != 0x1000 || !HostDroveThrough(d, (int[]){at[0], at[1], at[2]}, &s_timeCrateBox)) { continue; }
		struct ScratchpadStruct touch = {0};
		touch.Input1.modelID = DYNAMIC_PLAYER;
		RB_CrateTime_LInC(i, d->instSelf->thread, &touch);
	}
}

void AP_TrackFillTick(struct GameTracker *g)
{
	// The numbered crates collect these themselves, before a face changes.
	if (!AP_RelicRuntimeActive()) { AP_TrackFillCollide(g); }
}

static struct Instance *HostFillInstance(const struct GameTracker *g, const struct FillPickup *pickup)
{
	for (struct Instance *i = (struct Instance *)g->JitPools.instance.taken.first; i; i = i->next)
	{
		if (HostFillIs(i) && i->matrix.t[0] == pickup->pos[0] && i->matrix.t[1] == pickup->pos[1] && i->matrix.t[2] == pickup->pos[2]) { return i; }
	}
	return NULL;
}

// Their checks follow those of the level's own crates, in the room's order.
int AP_TrackFillWeaponCount(struct GameTracker *g) { return HostFillLive(g) ? s_fill.weapons : 0; }
struct Instance *AP_TrackFillWeaponOrdinal(struct GameTracker *g, int index)
{
	return HostFillLive(g) && (unsigned)index < (unsigned)s_fill.weapons ? HostFillInstance(g, &s_fill.pickups[index]) : NULL;
}

static struct Instance *HostFillWeaponAt(const s16 pos[3], int yaw)
{
	for (int i = 0; HostFillLive(GAME_TRACKER) && i < s_fill.weapons; ++i)
	{
		const struct FillPickup *pickup = &s_fill.pickups[i];
		if (!memcmp(pickup->pos, pos, sizeof pickup->pos) && pickup->rot[1] == yaw) { return HostFillInstance(GAME_TRACKER, pickup); }
	}
	return NULL;
}

static s16 HostFillClamp(int value) { return (s16)(value < -32768 ? -32768 : value > 32767 ? 32767 : value); }

// Gives the crates near a search the hit boxes a level bakes for its own. Far
// ones keep an empty box, so most searches cost one comparison per crate.
static bool HostFillHitboxes(const struct GameTracker *g, const struct BoundingBox *search)
{
	const int reach = FILL_HIT_RADIUS + FILL_HIT_LIFT;
	bool any = false;
	for (int row = 0; row < s_fill.count; ++row)
	{
		const struct FillPickup *pickup = &s_fill.pickups[row];
		struct BSP *hit = &s_fillHitboxes[row];
		*hit = (struct BSP){.flag = BSP_HITBOX_USE_Y_AXIS, .box = {.min = {32767, 32767, 32767}, .max = {-32768, -32768, -32768}}};
		bool inReach = true;
		for (int axis = 0; axis < 3; ++axis)
		{
			inReach &= pickup->pos[axis] - reach <= CTR_VECTOR_DATA(&search->max)[axis] && CTR_VECTOR_DATA(&search->min)[axis] <= pickup->pos[axis] + reach;
		}
		struct Instance *inst = inReach ? HostFillInstance(g, pickup) : NULL;
		if (!inst) { continue; }
		s_fillDefs[row] = (struct InstDef){.model = inst->model, .scale = {0x1000, 0x1000, 0x1000}, .ptrInstance = inst, .modelID = pickup->model,
		                                   .pos = {pickup->pos[0], pickup->pos[1], pickup->pos[2]}};
		hit->flag = FILL_HIT_FLAGS;
		hit->data.hitbox.radius = FILL_HIT_RADIUS;
		hit->data.hitbox.unk18 = FILL_HIT_RADIUS * FILL_HIT_RADIUS;
		hit->data.hitbox.instDef = &s_fillDefs[row];
		for (int axis = 0; axis < 3; ++axis)
		{
			const int center = pickup->pos[axis] + CTR_MipsSra(inst->matrix.m[axis][1] * FILL_HIT_LIFT, 12);
			CTR_VECTOR_DATA(&hit->data.hitbox.center)[axis] = HostFillClamp(center);
			CTR_VECTOR_DATA(&hit->box.min)[axis] = HostFillClamp(center - FILL_HIT_RADIUS);
			CTR_VECTOR_DATA(&hit->box.max)[axis] = HostFillClamp(center + FILL_HIT_RADIUS);
		}
		any = true;
	}
	memset(&s_fillHitboxes[s_fill.count], 0, sizeof s_fillHitboxes[0]);
	return any;
}

// Runs after a search of the level's own tree, through the same leaf tests, so
// karts, rockets, bombs and explosions meet these crates as they meet any other.
void ArchipelagoSession_SearchFill(const struct BSP *root, CollBspLeafCallback callback, struct ScratchpadStruct *sps)
{
	const struct GameTracker *g = GAME_TRACKER;
	if (!s_fill.count || !HostFillLive(g) || sdata->Loading.stage != LOAD_IDLE || !g->level1 || !g->level1->ptr_mesh_info ||
	    root != g->level1->ptr_mesh_info->bspRoot) { return; }
	const bool solid = callback == COLL_FIXED_BSPLEAF_TestInstance ||
	    ((callback == COLL_FIXED_BSPLEAF_TestQuadblocks || callback == COLL_MOVED_BSPLEAF_TestQuadblocks) &&
	     (sps->Union.QuadBlockColl.searchFlags & COLL_SEARCH_TEST_INSTANCES));
	const bool burst = callback == PROC_PerBspLeaf_CheckInstances && sps->Union.ThBuckColl.funcCallback == RB_Burst_CollLevInst;
	// What the level's own tree already reported keeps its turn.
	if ((!solid && !burst) || (solid && sps->boolDidTouchHitbox) ||
	    !HostFillHitboxes(g, solid ? &sps->bbox : &sps->Union.ThBuckColl.bbox)) { return; }
	struct BSP leaf = {.flag = BSP_NODE_FLAG_LEAF};
	leaf.data.leaf.bspHitboxArray = s_fillHitboxes;
	(solid ? COLL_FIXED_BSPLEAF_TestInstance : PROC_PerBspLeaf_CheckInstances)(&leaf, sps);
}
