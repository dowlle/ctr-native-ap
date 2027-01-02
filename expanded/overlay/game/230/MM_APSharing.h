#pragma once
#include <game/adventure-rules/ArchipelagoReports.h>

// Keep the invitation independent of slot selection. Only a separate
// confirmation for a single category can turn that category on.
static bool MM_APSharing_Update(int *selected, u32 tapped, u32 *ot)
{
	enum { LEAVE, LAPS, RELICS, CHOICES, ROWS = 9 };
	if (FullScreenMenu_Back(tapped) || (FullScreenMenu_Confirm(tapped) && *selected == LEAVE))
	{
		ArchipelagoReports_DismissOffer();
		RECTMENU_ClearInputAndTaps();
		return true;
	}
	if (FullScreenMenu_Confirm(tapped))
	{
		ArchipelagoReports_Review(*selected == LAPS ? AP_SHARE_AI : AP_SHARE_RELICS);
		*selected = LEAVE;
		RECTMENU_ClearInputAndTaps();
	}
	else if (tapped & (BTN_DOWN | BTN_UP))
	{
		*selected = (*selected + ((tapped & BTN_DOWN) ? 1 : CHOICES - 1)) % CHOICES;
		FullScreenMenu_PlayMoveSound();
	}

	const bool laps = strcmp(ArchipelagoReports_Value(AP_SHARE_AI), "OFF") != 0; // otherwise the kind of credit
	const bool relics = !strcmp(ArchipelagoReports_Value(AP_SHARE_RELICS), "ON");
	const char *labels[CHOICES] = {
		laps || relics ? "CONTINUE" : "NO THANKS",
		laps ? "STOP SHARING AI LAPS" : "REVIEW AI LAP SHARING",
		relics ? "STOP SHARING RELIC RUNS" : "REVIEW RELIC SHARING",
	};
	const char *lines[] = {
		"SHARE NEW RUNS WITH AP-PIE?",
		"LAPS IMPROVE AI ON CUSTOM TRACKS.",
		"RELIC RUNS HELP SET FAIR TIMES.",
		"CHOOSE EACH SEPARATELY.",
		"CHANGE SHARING IN AP OPTIONS.",
	};
	FullScreenMenu_DrawTitle("HELP IMPROVE CTR", ROWS, 0, ot);
	for (int i = 0; i < (int)len(lines); ++i)
	{
		FullScreenMenu_DrawRowLabelEnabled(lines[i], true, FullScreenMenu_RowY(i, ROWS), ot);
	}
	for (int i = 0; i < CHOICES; ++i)
	{
		const int y = FullScreenMenu_RowY(ROWS - CHOICES + i, ROWS);
		if (*selected == i) { FullScreenMenu_DrawRowHighlight(GAME_TRACKER, ot, y, 1); }
		FullScreenMenu_DrawRowLabelEnabled(labels[i], true, y, ot);
	}
	FullScreenMenu_DrawFrame(ROWS);
	ContentMenu_DrawNotice("* SELECT    ^ CONTINUE", ot);
	return false;
}
