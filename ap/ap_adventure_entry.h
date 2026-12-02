// Game mode state of an Adventure session, shared by the title's Adventure row
// (MM_MenuFlow.c) and by every other way into the Adventure save rows (Play Solo,
// room links). MainInit_Drivers only spawns CPUs, and the race checks, DeathLink
// and race stakes only run, when ADVENTURE_MODE is set, so a path into a save
// that skips this leaves the session without them.
#ifndef AP_ADVENTURE_ENTRY_H
#define AP_ADVENTURE_ENTRY_H

static inline void AP_AdventureEntry_Apply(struct GameTracker *gGT)
{
	// Same end state as the title Adventure row: other modes off, Adventure on.
	gGT->gameMode1 &= ~(BATTLE_MODE | TIME_TRIAL | ADVENTURE_ARENA | ARCADE_MODE | ADVENTURE_CUP);
	gGT->gameMode1 |= ADVENTURE_MODE;
	// Cup kind off and item cheats off.
	gGT->gameMode2 &= ~(CUP_ANY_KIND | CHEAT_WUMPA | CHEAT_MASK | CHEAT_TURBO | CHEAT_ENGINE | CHEAT_BOMBS);
	// Intentionally disables the 1-lap cheat in Adventure.
	gGT->numLaps = 3;
}

#endif
