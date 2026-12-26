#pragma once

#include <text/content_text.h>
#include "menu-helpers/MM_FullScreenMenu.c"

// DecalFont uses *, [ and ^ for Cross, Square and Triangle. Shoulders
// and the directional pad have no retail artwork in this font.
#define AP_HUB_PROMPT_ROOT    "* SELECT  [ TRACKER  ^ RESUME"
#define AP_HUB_PROMPT_TRACKER "L1/R1 TAB *OPEN [CHECKS ^BACK"
#define AP_HUB_PROMPT_INSPECT "L1/R1 TAB  * INSPECT  ^ BACK"
#define AP_HUB_PROMPT_TABS    "L1/R1 TAB   ^ BACK"
#define AP_HUB_PROMPT_SELECT  "* SELECT   ^ BACK"
#define AP_HUB_PROMPT_SETUP   "LEFT/RIGHT EDIT  ^ BACK"
#define AP_HUB_PROMPT_START   "* START  [ CHECKS  ^ BACK"
#define AP_HUB_PROMPT_REPLAY  "* REPLAY  [ CHECKS  ^ BACK"
#define AP_HUB_PROMPT_CHECKS  "[ CHECKS  ^ BACK"
#define AP_HUB_PROMPT_REPORT  "[ REPORT  ^ BACK"
#define AP_HUB_PROMPT_BACK    "^ BACK"

// Reserve the complete legend first. Expanded wraps at 400 pixels and the
// second line would be below the screen. Only trusted legends contain glyphs.
enum { AP_HUB_PROMPT_WIDTH = 390 };
static inline void APHub_DrawPrompt(const char *detail, const char *controls, u32 *ot)
{
	if (!controls) { controls = ""; }
	if (!detail || !*detail)
	{
		FullScreenMenu_DrawPrompt(controls, ot);
		return;
	}

	char line[256];
	const char *gap = *controls ? "  " : "";
	int reserved = DecalFont_GetLineWidth((char *)controls, FONT_SMALL) + DecalFont_GetLineWidth((char *)gap, FONT_SMALL);
	ContentText_Copy(line, sizeof(line), detail);
	// Prevent an inline colour escape in a room label from affecting the legend.
	for (char *c = line; *c; ++c)
	{
		if (*c == '~') { *c = '?'; }
	}
	ContentText_Trim(line, AP_HUB_PROMPT_WIDTH - reserved, FONT_SMALL);
	size_t used = strlen(line);
	snprintf(line + used, sizeof(line) - used, "%s%s", used ? gap : "", controls);
	FullScreenMenu_DrawPrompt(line, ot);
}
