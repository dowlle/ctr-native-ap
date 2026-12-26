// Included by ArchipelagoSession.c. The letters of tracks without their own: Slide
// Coliseum, Turbo Track and custom tracks, at the positions of native AP or the room. Their models come from LOAD_BorrowedModels.c.
#include <ap_trial_letter_anchors.h>

int RB_CtrLetter_ThCollide(struct Thread *letterTh, struct Thread *driverTh, void *funcThCollide, struct ScratchpadStruct *sps);

// The pickup box of the three letters in Crash Cove, from their position.
static const struct BoundingBox s_letterBox = {.min = {-82, -19, -82}, .max = {82, 145, 82}};

static const s16 (*HostPlacedLetters(int level))[4]
{
	return ArchipelagoSession_Challenge() == AP_CHALLENGE_CTR && s_ap.attempt.host_level == level
	           ? ap_xvenue_letter_anchors(ap_content_plan_pad(s_ap.attempt.physical)) : NULL;
}

bool ArchipelagoSession_ReplacesLetters(int level) { return HostPlacedLetters(level) != NULL; }

bool ArchipelagoSession_OriginLetters(int level)
{
	return HostPlacedLetters(level) && ap_content_plan_pad(s_ap.attempt.physical)->letter_glyphs[0];
}

int ArchipelagoSession_BorrowsLetters(int level)
{
	if (HostPlacedLetters(level)) { return 1; }
	return (level == SLIDE_COLISEUM || level == TURBO_TRACK) && ArchipelagoSession_Challenge() == AP_CHALLENGE_CTR &&
	       s_ap.attempt.host_level == level;
}

static SVec3 LetterDriverPoint(const Vec3 *position, const Vec3 *center)
{
	return (SVec3){(s16)((position->x >> 8) + center->x), (s16)((position->y >> 8) + center->y),
	               (s16)((position->z >> 8) + center->z)};
}

// The player while pickups count, or NULL.
static struct Driver *HostDriving(void)
{
	const struct GameTracker *g = GAME_TRACKER;
	struct Driver *d = g->drivers[0];
	return sdata->Loading.stage != LOAD_IDLE || (g->gameMode1 & (PAUSE_ALL | START_OF_RACE | END_OF_RACE)) ||
	       !d || !d->instSelf || !d->instSelf->thread || (d->actionsFlagSet & (ACTION_RACE_FINISHED | ACTION_WARP)) ? NULL : d;
}

// Whether this frame's path crossed a box around `at`. Objects placed outside
// the level's own list have no hit box in its collision tree.
static bool HostDroveThrough(const struct Driver *d, const int at[3], const struct BoundingBox *around)
{
	const SVec3 from = LetterDriverPoint(&d->posPrev, &d->originToCenter);
	const SVec3 to = LetterDriverPoint(&d->posCurr, &d->originToCenter);
	const struct BoundingBox box = {
		.min = {(s16)(at[0] + around->min.x), (s16)(at[1] + around->min.y), (s16)(at[2] + around->min.z)},
		.max = {(s16)(at[0] + around->max.x), (s16)(at[1] + around->max.y), (s16)(at[2] + around->max.z)},
	};
	return AP_TrialLetterHit(&from, &to, &box);
}

static void HostLetterTick(struct Thread *t)
{
	if (t->flags & THREAD_FLAG_DEAD) { return; }
	RB_CtrLetter_ThTick(t);
	struct Driver *d = HostDriving();
	const s32 *at = t->inst->matrix.t;
	if (!d || !HostDroveThrough(d, (int[]){at[0], at[1], at[2]}, &s_letterBox)) { return; }
	struct ScratchpadStruct touch = {0};
	touch.Input1.modelID = DYNAMIC_PLAYER;
	RB_CtrLetter_ThCollide(t, d->instSelf->thread, NULL, &touch);
}

void ArchipelagoSession_SpawnLetters(void)
{
	if (!ArchipelagoSession_BorrowsLetters(GAME_TRACKER->levelID)) { return; }
	const s16 (*placed)[4] = HostPlacedLetters(GAME_TRACKER->levelID);
	const int track = GAME_TRACKER->levelID - SLIDE_COLISEUM;
	for (int i = 0; i < 3; ++i)
	{
		struct Instance *inst = !GAME_TRACKER->modelPtr[STATIC_C + i] ? NULL :
		    INSTANCE_BirthWithThread(STATIC_C + i, "ap-letter", SMALL, STATIC, HostLetterTick, sizeof(struct CtrLetter), NULL);
		if (!inst)
		{
			HostChallengeRefused("AP LETTERS UNAVAILABLE", AP_XROUTE_E_PLACEMENTS);
			return;
		}
		struct CtrLetter *letter = inst->thread->object;
		*letter = (struct CtrLetter){.rot = {0, placed ? placed[i][3] : AP_TRIAL_LETTER_YAW[track][i], 0}};
		ConvertRotToMatrix(&inst->matrix, &letter->rot);
		for (int axis = 0; axis < 3; ++axis) { inst->matrix.t[axis] = placed ? placed[i][axis] : AP_TRIAL_LETTER_POS[track][i][axis]; }
		inst->scale = (SVec3){0x1800, 0x1800, 0x1800};
		inst->colorRGBA = 0xffc8000;
		inst->flags = DRAW_COLLISION_MASK | DRAW_TRANSPARENT | USE_SPECULAR_LIGHT;
		inst->thread->funcThCollide = (void *)RB_CtrLetter_ThCollide;
	}
}
