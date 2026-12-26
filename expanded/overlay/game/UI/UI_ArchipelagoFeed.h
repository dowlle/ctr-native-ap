#pragma once

#include <game/adventure-rules/ArchipelagoSession.h>

// The continue prompt and the two-row retry menu share the space above this
// footer. Reserve it only on result screens with a reward to show.
enum { AP_RESULT_PAD = 3, AP_RESULT_MARGIN = 4 };

static inline int UI_ArchipelagoResults_Inset(const struct GameTracker *game)
{
	if (game->numPlyrCurrGame != 1 || !(game->gameMode1 & ADVENTURE_MODE) ||
	    !((game->gameMode1 & END_OF_RACE) || (game->hudFlags & HUD_FLAG_CUP_STANDINGS)) ||
	    (game->gameMode1 & (PAUSE_ALL | START_OF_RACE | LOADING | GAME_CUTSCENE | MAIN_MENU | ADVENTURE_ARENA)) ||
	    sdata->Loading.stage != LOAD_IDLE || !ArchipelagoSession_SentCount())
	{
		return 0;
	}
	return data.font_charPixHeight[FONT_SMALL] + 2 * AP_RESULT_PAD;
}

void UI_ArchipelagoFeed_Draw(struct GameTracker *game);
void UI_ArchipelagoPause_Draw(struct GameTracker *game);
// The items a finished race sent, on every results screen.
void UI_ArchipelagoResults_Draw(struct GameTracker *game);
