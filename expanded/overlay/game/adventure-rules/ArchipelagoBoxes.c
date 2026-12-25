#include <common.h>
#include "ArchipelagoBoxes.h"
#include "ArchipelagoBoxModel.h"
#include <ap_box_spot_logic.h>
#include <ap_boxes.h>
#include <ap_world_number.h>

void RB_CrateAny_ThTick_Explode(struct Thread *t);

enum { BOX_LIMIT = AP_BOX_SPOT_MAX_NUMBER, BOX_GHOST_ALPHA = 0xa00 };
struct APStandingBox
{
	struct Instance *inst;
	struct APBoxSpot spot;
	unsigned crateFlags; // what its weapon crate gets back
};
static struct APStandingBox s_boxes[BOX_LIMIT];
static struct Level *s_boxLevel;
static int s_boxCount;
static unsigned s_boxAttempt;

// Called before the engine clears or replaces the JIT pools. Only forget
// handles here. Returning individual objects to an expired pool is unsafe.
void ArchipelagoBoxes_Reset(void)
{
	memset(s_boxes, 0, sizeof s_boxes);
	s_boxLevel = NULL;
	s_boxCount = 0;
	s_boxAttempt = 0;
	if (s_boxPlace.pageCount) { NativeVramExtension_Free(&s_boxPlace); }
	s_boxReady = false;
}

static bool BoxLevelReady(void)
{
	return sdata && sdata->Loading.stage == LOAD_IDLE && GAME_TRACKER && GAME_TRACKER->level1 &&
	       !(GAME_TRACKER->gameMode1 & (LOADING | MAIN_MENU | ADVENTURE_ARENA));
}

static bool BoxLocal(const struct Driver *owner)
{
	return owner && BoxLevelReady() && s_boxLevel == GAME_TRACKER->level1 &&
	       GAME_TRACKER->numPlyrCurrGame == 1 && owner == GAME_TRACKER->drivers[0] &&
	       !(GAME_TRACKER->gameMode1 & (PAUSE_ALL | GAME_CUTSCENE | END_OF_RACE)) &&
	       !(owner->actionsFlagSet & ACTION_BOT);
}

static void BoxRemove(struct APStandingBox *box)
{
	if (box->inst)
	{
		INSTANCE_Death(box->inst);
		box->inst = NULL;
		if (box->spot.crate) { box->spot.crate->flags |= box->crateFlags; }
	}
}

static void BoxGhost(struct APStandingBox *box, bool ghost)
{
	box->spot.ghost = ghost;
	box->inst->flags &= ~GHOST_DRAW_TRANSPARENT;
	if (ghost) { box->inst->flags |= GHOST_DRAW_TRANSPARENT; }
	box->inst->alphaScale = ghost ? BOX_GHOST_ALPHA : 0;
}

static void BoxStand(struct APStandingBox *box, const struct APBoxSpot *spot)
{
	struct Model *model = BoxModel(spot->color);
	const struct APBoxSpot *old = &box->spot;
	if (box->inst && (old->code != spot->code || old->x != spot->x || old->y != spot->y ||
	                  old->z != spot->z || old->yaw != spot->yaw || old->crate != spot->crate || box->inst->model != model))
		BoxRemove(box);

	if (!box->inst)
	{
		struct Instance *inst = INSTANCE_Birth3D(model, "apbox", NULL);
		if (!inst) { return; } // Try again when a slot is free. No invisible hitbox.
		SVec3 rot = {0, (s16)spot->yaw, 0};
		ConvertRotToMatrix(&inst->matrix, &rot);
		inst->matrix.t[0] = spot->x;
		inst->matrix.t[1] = spot->y + s_boxLift;
		inst->matrix.t[2] = spot->z;
		box->inst = inst;
		if (spot->crate)
		{
			box->crateFlags = spot->crate->flags & DRAW_COLLISION_MASK;
			spot->crate->flags &= ~DRAW_COLLISION_MASK;
		}
	}
	box->spot = *spot;
	BoxGhost(box, spot->ghost);
}

static bool BoxBreak(int index)
{
	struct APStandingBox *box = &s_boxes[index];
	if (!box->inst || box->spot.ghost || !ArchipelagoSession_BreakBox(index, box->spot.code)) { return false; }
	if (GAME_TRACKER->modelPtr[STATIC_CRATE_EXPLOSION])
	{
		struct Instance *fx = INSTANCE_BirthWithThread(STATIC_CRATE_EXPLOSION, NULL, SMALL, OTHER,
		                                               RB_CrateAny_ThTick_Explode, 0, NULL);
		if (fx)
		{
			fx->colorRGBA = 0xfafafa0;
			fx->alphaScale = 0x1000;
			fx->matrix = box->inst->matrix;
			PlaySound3D(HOWL_SFX_TIME_CRATE_BREAK, fx);
		}
	}
	BoxRemove(box);
	return true;
}

// The AP box has no baked BSP entry. All contacts use the rendered centre
// (including its floor lift), and only the local driver can send a check.
static void BoxContacts(const struct Instance *source, int radius)
{
	const s32 *p = source->matrix.t;
	for (int i = 0; i < s_boxCount; ++i)
	{
		if (!s_boxes[i].inst || s_boxes[i].spot.ghost) { continue; }
		const s32 *q = s_boxes[i].inst->matrix.t;
		if (AP_BoxMap_WithinRadius(q[0], q[1], q[2], p[0], p[1], p[2], radius)) { BoxBreak(i); }
	}
}

void ArchipelagoBoxes_Frame(void)
{
	if (!BoxLevelReady()) { return; }
	if (s_boxLevel && s_boxLevel != GAME_TRACKER->level1) { ArchipelagoBoxes_Reset(); }
	const unsigned attempt = ArchipelagoSession_BoxAttempt();
	if (s_boxCount && attempt && attempt == s_boxAttempt && ArchipelagoSession_RaceNotice())
	{
		// Retain only the markers already standing on this attempt. All
		// contacts stay disabled until live checks and permissions refresh.
		for (int i = 0; i < s_boxCount; ++i)
		{
			if (s_boxes[i].inst) { BoxGhost(&s_boxes[i], true); }
		}
		return;
	}
	s_boxAttempt = attempt;
	int count = ArchipelagoSession_BoxCount();
	if (count < 0 || count > BOX_LIMIT) { count = 0; }
	for (int i = count; i < s_boxCount; ++i) { BoxRemove(&s_boxes[i]); }
	s_boxLevel = GAME_TRACKER->level1;
	s_boxCount = count;
	if (!count) { return; }
	for (int i = 0; i < count; ++i)
	{
		struct APBoxSpot spot = {0};
		if (!ArchipelagoSession_Box(i, &spot) || spot.code <= 0 || spot.number < 1 || spot.number > BOX_LIMIT)
			BoxRemove(&s_boxes[i]);
		else
			BoxStand(&s_boxes[i], &spot);
	}
	const struct Driver *driver = GAME_TRACKER->drivers[0];
	if (BoxLocal(driver) && driver->instSelf) { BoxContacts(driver->instSelf, AP_BOX_HIT_RADIUS); }
}

void ArchipelagoBoxes_Vacuum(APBoxVacuumPull pull)
{
	if (!s_boxCount || !BoxLevelReady()) { return; }
	const struct Driver *owner = GAME_TRACKER->drivers[0];
	if (!BoxLocal(owner) || !owner->instSelf) { return; }
	for (int i = 0; i < s_boxCount; ++i)
	{
		struct APStandingBox *box = &s_boxes[i];
		if (!box->inst) { continue; }
		struct APBoxSpot current;
		if (pull && !box->spot.ghost && ArchipelagoSession_Box(i, &current) &&
		    current.code == box->spot.code && !current.ghost && pull(box->inst, owner))
		{
			// A moving box still uses AP's normal contact, weapon and check rules.
			const s32 *p = owner->instSelf->matrix.t;
			const s32 *q = box->inst->matrix.t;
			if (AP_BoxMap_WithinRadius(q[0], q[1], q[2], p[0], p[1], p[2], AP_BOX_HIT_RADIUS)) { BoxBreak(i); }
		}
		else
		{
			// End of effect, lost eligibility or out of range.
			box->inst->matrix.t[0] = box->spot.x;
			box->inst->matrix.t[1] = box->spot.y + s_boxLift;
			box->inst->matrix.t[2] = box->spot.z;
		}
	}
}

static bool BoxLocalWeapon(const struct Instance *weapon, const struct Driver *owner)
{
	return weapon && s_boxCount && BoxLocal(owner) && !(GAME_TRACKER->gameMode1 & RELIC_RACE);
}

bool ArchipelagoBoxes_Weapon(struct Instance *weapon, struct Driver *owner, int x, int y, int z)
{
	if (!BoxLocalWeapon(weapon, owner)) { return false; }
	const s32 *p = weapon->matrix.t;
	for (int i = 0; i < s_boxCount; ++i)
	{
		if (!s_boxes[i].inst || s_boxes[i].spot.ghost) { continue; }
		const s32 *q = s_boxes[i].inst->matrix.t;
		if (AP_BoxMap_SegmentWithinRadius(q[0], q[1], q[2], x, y, z, p[0], p[1], p[2], AP_BOX_HIT_RADIUS) &&
		    BoxBreak(i))
			return true;
	}
	return false;
}

void ArchipelagoBoxes_Blast(struct Instance *weapon, struct Driver *owner, int radius)
{
	if (radius > 0 && radius <= 0x3fff && BoxLocalWeapon(weapon, owner)) { BoxContacts(weapon, radius); }
}

void ArchipelagoBoxes_DrawNumbers(void)
{
	enum { LABEL_LIFT = 28 };
	if (!s_boxCount || !ArchipelagoSession_BoxNumbers() || !BoxLevelReady() || s_boxLevel != GAME_TRACKER->level1 ||
	    GAME_TRACKER->numPlyrCurrGame != 1 || (GAME_TRACKER->gameMode1 & PAUSE_ALL)) { return; }
	MATRIX *view = &GAME_TRACKER->pushBuffer[0].matrix_ViewProj;
	gte_SetRotMatrix(view);
	gte_SetTransMatrix(view);
	for (int i = 0; i < s_boxCount; ++i)
	{
		const struct APStandingBox *box = &s_boxes[i];
		char number[3];
		if (!box->inst || box->spot.ghost || !AP_BoxNumber_Text(box->spot.number - 1, number)) { continue; }
		const s32 *t = box->inst->matrix.t;
		const SVECTOR world = {.vx = (s16)t[0], .vy = (s16)(t[1] + LABEL_LIFT), .vz = (s16)t[2]};
		AP_WorldNumber_Draw(&world, number);
	}
}
