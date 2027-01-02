// Shared by the isolated finish checks and the loopback room test.
#include <game/MAIN/MainGameEnd.c>
#include <game/PlayLevel.c>

enum
{
	TEST_LAPS = 3,
	TEST_DRIVERS = 3,
	RIVAL = TEST_DRIVERS - 1,
};

static struct GameTracker game;
static struct Driver drivers[TEST_DRIVERS];
static struct Instance karts[TEST_DRIVERS];
static struct Thread threads[TEST_DRIVERS];
static struct HighScoreEntry scores[6];

void BOTS_Driver_Convert(struct Driver *driver) { driver->actionsFlagSet |= ACTION_BOT; }
bool Chaos_ConsumeTeleportLapCrossing(const struct Driver *driver) { (void)driver; return false; }
void Chaos_PublishEffects(void) {}
void Chaos_Reset(void) {}
void CAM_ResetDemoCamera(void) {}
b32 GAMEPROG_CheckGhostsBeaten(s32 ghostID) { (void)ghostID; return false; }
int GAMEPROG_CustomSaveGhost(int levelID, const struct GhostHeader *ghost) { (void)levelID; (void)ghost; return 0; }
void GAMEPROG_CustomSaveHighScore(int levelID) { (void)levelID; }
uint64_t *GAMEPROG_HighScoreIdentity(const struct HighScoreEntry *entry) { (void)entry; return NULL; }
int GAMEPROG_RelicTargetTime(int levelID, int tier) { (void)levelID; (void)tier; return 0; }
void GhostTape_End(void) {}
#ifndef ADVENTURE_RETAIL_FIXTURE_H
const struct NativeTrackRegistry *NativeTrackLibrary_Current(void) { return NULL; }
const struct NativeTrackMetadata *NativeTrackRegistry_Get(const struct NativeTrackRegistry *registry, int levelID)
{
	(void)registry; (void)levelID;
	return NULL;
}
#endif
int OtherFX_Play(u32 soundID, int flags) { (void)soundID; (void)flags; return 0; }
void OtherFX_Stop2(int soundID_count) { (void)soundID_count; }
void Podium_InitModels(struct GameTracker *gGT) { (void)gGT; }
void RR_EndEvent_UnlockAward(void) {}
void SubmitName_RestoreName(s16 submitNameMode) { (void)submitNameMode; }
void UI_RaceEnd_GetDriverClock(struct Driver *driver) { (void)driver; }
void UI_SaveLapTime(int numLaps, int lapTime, s16 driverID) { (void)numLaps; (void)lapTime; (void)driverID; }
void UI_VsQuipAssignAll(void) {}
int UI_Crystal_CountCollected(const struct GameTracker *g) { return g->drivers[0]->numCrystals; }
void VehLap_UpdateProgress(struct Driver *driver) { (void)driver; }
int VehPickState_NewState(struct Driver *victim, int damageType, struct Driver *attacker, int reason)
{
	(void)victim; (void)damageType; (void)attacker; (void)reason;
	return 0;
}
void Voiceline_ClearTimeStamp(void) {}
void Voiceline_RequestPlayOwned(u32 voiceID, u32 characterID, u32 characterID2, const struct Driver *speaker)
{
	(void)voiceID; (void)characterID; (void)characterID2; (void)speaker;
}

// Resets what loading or retrying a race resets. The report count carries over.
static void StartRace(u32 mode, int humans)
{
	memset(&game, 0, sizeof(game));
	memset(drivers, 0, sizeof(drivers));
	sdata->gGT = &game;
	sdata->numPlayersFinishedRace = 0;
	sdata->ptrActiveHighScoreEntry = scores;
	game.levelID = TIGER_TEMPLE;
	game.gameMode1 = (int)(ADVENTURE_MODE | mode);
	game.numLaps = TEST_LAPS;
	game.numPlyrCurrGame = humans;
	game.threadBuckets[PLAYER].thread = &threads[0];
	for (int i = 0; i < TEST_DRIVERS; i++)
	{
		threads[i].object = &drivers[i];
		game.drivers[i] = &drivers[i];
		karts[i].thread = &threads[i];
		threads[i].modelIndex = i < humans ? DYNAMIC_PLAYER : 0;
		drivers[i].instSelf = &karts[i];
		drivers[i].driverID = i;
		drivers[i].driverRank = i;
		drivers[i].actionsFlagSet = i < humans ? 0 : ACTION_BOT;
	}
}

static void Cross(int driver) { PlayLevel_FinishRaceNow(&drivers[driver], MainGameEnd_IsCoopRace(&game)); }
