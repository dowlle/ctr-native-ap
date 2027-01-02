// The normal Adventure profile loader merges unlocks. Only reuse its view,
// navigation and transition into the hub. An AP slot is a server binding.
#include <platform/archipelago_card.h>
#include <game/adventure-rules/AdventureSession.h>
#include <game/adventure-rules/ArchipelagoHub.h>
#include <game/adventure-rules/ArchipelagoKart.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include "menu-helpers/MM_ContentMenu.c"
#include "custom-content/APSeedCache.h"
#include <platform/custom-content/ap_seed_import.h>
#include <platform/archipelago_link.h>
#include <platform/native_credits.h>
#include "MM_ArchipelagoSolo.c"

enum APMenuPage { AP_WAIT_CARD, AP_SHARING, AP_SLOTS, AP_CREDITS, AP_SLOT_CONTENT, AP_THIS_SEED, AP_CLEAR, AP_SWITCH, AP_REPLACE, AP_SETUP, AP_SOLO, AP_SOLO_STARTING, AP_CONNECTING, AP_LOADING };
enum APMenuRow { AP_SERVER, AP_PLAYER, AP_PASSWORD, AP_JOIN, AP_PLAY_SOLO, AP_ROWS };
static struct APMenuState
{
	enum APMenuPage page;
	int slot, row;
	int shareRow;
	struct APProfile profile;
	char password[AP_CARD_PASSWORD];
	bool editing, reveal, resumeOther;
	char editedAddress[AP_CARD_ADDRESS]; // the server before it was edited
	int target;
	unsigned long long other, replacing;
	struct APProfile previews[MEMCARD_ADV_PROFILE_COUNT];
	struct APSeedRequirement seed;
	struct APSeedImport importJob;
	enum APSeedMatch seedMatch;
	enum APMenuPage seedReturn;
	bool contentFromSeed, seedReady;
	char seedSource[128];
	const char *notice;
	char refusal[256];
	const struct NativeCredits *credits;
	int creditTop;
	bool linked; // a room link waits for its slot
	char linkAddress[AP_CARD_ADDRESS], linkPlayer[AP_CARD_PLAYER];
} s_apMenuState;

// The file sets a batch import fetches. Fixed until the import is closed.
static struct APSeedRequirement s_apMissing[AP_SEED_IMPORT_MAX];
static int s_apMissingCount;

// Keep only the credential-free offer for an explicit retry after Back.
static struct { char address[AP_CARD_ADDRESS], player[AP_CARD_PLAYER]; u32 frame; } s_apLastLink;

static void MM_AP_TakeLink(void)
{
	if (*s_apLastLink.address && (u32)(sdata->frameCounter - s_apLastLink.frame) > 15u * 60 * 30)
	{
		memset(&s_apLastLink, 0, sizeof(s_apLastLink));
	}
	if (ArchipelagoLink_Waiting() && ArchipelagoLink_Take(s_apMenuState.linkAddress, s_apMenuState.linkPlayer))
	{
		s_apLastLink.frame = sdata->frameCounter;
		s_apMenuState.linked = true;
		strcpy(s_apLastLink.address, s_apMenuState.linkAddress);
		strcpy(s_apLastLink.player, s_apMenuState.linkPlayer);
	}
}

static bool MM_AP_LinkFits(const struct APProfile *p)
{
	return !strcmp(p->player, s_apMenuState.linkPlayer) && ArchipelagoLink_SameServer(p->address, s_apMenuState.linkAddress);
}

static void MM_AP_Update(struct RectMenu *menu);
static struct RectMenu s_apMenu = {
	.stringIndexTitle = -1,
	.state = EXECUTE_FUNCPTR | DISABLE_INPUT_ALLOW_FUNCPTRS,
	.funcPtr = MM_AP_Update,
};

static void MM_AP_Begin(void)
{
	memset(&s_apMenuState, 0, sizeof(s_apMenuState));
	APSeedRequirements_Reset();
	MM_AP_TakeLink();
	FullScreenMenu_SetShadedFrame(true);
	MM_DESIRED_MENU = &s_apMenu;
	RECTMENU_ClearInputAndTaps();
}

static struct AdvProgress *MM_AP_Preview(int slot)
{
	struct MemcardData *mem = (struct MemcardData *)sdata->ptrToMemcardBuffer2;
	return &mem->profile.advProgress[slot];
}

// Borrow the same border caption as Expanded's custom Adventure saves.
const char *MM_AP_SlotAddress(int slot)
{
	if (!s_apMenuState.reveal || s_apMenuState.page != AP_SLOTS || (unsigned)slot >= MEMCARD_ADV_PROFILE_COUNT ||
	    MM_AP_Preview(slot)->characterID < 0) { return NULL; }
	return s_apMenuState.previews[slot].address;
}

static void MM_AP_Label(int i)
{
	struct AdvProgress *p = MM_AP_Preview(i);
	if (p->characterID < 0) { return; }
	if (s_apMenuState.reveal)
	{
		ContentText_Copy(p->name, sizeof(p->name), s_apMenuState.previews[i].player);
	}
	else { snprintf(p->name, sizeof(p->name), "AP SLOT %d", i + 1); }
}

static void MM_AP_StreamMode(bool hidden)
{
	s_apMenuState.reveal = !hidden;
	s_apMenuState.notice = APCard_SetStreamMode(hidden) ? NULL : "PRIVACY NOT SAVED";
}

static void MM_AP_ShowSlots(void)
{
	memset(s_apMenuState.password, 0, sizeof(s_apMenuState.password));
	s_apMenuState.page = AP_SLOTS;
	s_apMenuState.replacing = s_apMenuState.other = 0;
	s_apMenuState.notice = NULL;
	SelectProfile_ToggleMode(SELECT_PROFILE_SCREEN_ADV_LOAD);
	data.menuFourAdvProfiles.rowSelected = s_apMenuState.slot;
	for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; i++)
	{
		struct APProfile profile = {0};
		enum APProfileStatus status = APCard_Read(i, &profile);
		struct AdvProgress *p = MM_AP_Preview(i);
		p->characterID = status == AP_PROFILE_SAVED ? profile.face : -1;
		const char *label = status == AP_PROFILE_SAVED ? profile.player :
		                    status == AP_PROFILE_EMPTY ? "NEW GAME" : "UNREADABLE";
		snprintf(p->name, sizeof(p->name), "%.*s", (int)sizeof(p->name) - 1, label);
		s_apMenuState.previews[i] = profile;
		MM_AP_Label(i);
		if (s_apMenuState.linked && status == AP_PROFILE_SAVED && MM_AP_LinkFits(&profile)) { data.menuFourAdvProfiles.rowSelected = i; }
	}
	RECTMENU_ClearInputAndTaps();
}

static void MM_AP_Exit(void)
{
	if (s_apMenuState.credits)
	{
		NativeCredits_Release();
		s_apMenuState.credits = NULL;
	}
	if (s_apMenuState.page == AP_SLOTS) { SelectProfile_Destroy(); }
	if (s_apMenuState.page == AP_SLOT_CONTENT) { MM_CustomContent_ResetNavigation(); }
	ArchipelagoSession_Close();
	ArchipelagoSolo_Leave();
	APCard_Close();
	FullScreenMenu_SetShadedFrame(false);
	MM_MENU_MAIN.state &= ~ONLY_DRAW_TITLE;
	MM_JumpTo_Title_Returning();
	RECTMENU_ClearInputAndTaps();
}

// Expanded's browse mode still lets players toggle installed tracks. Keep
// the whole content controller outside a live room, including nested pages.
static bool MM_AP_ContentAvailable(void)
{
	return APCard_Active() && !AdventureSession_HasPadHost() && !ArchipelagoSession_Room();
}

static void MM_AP_OpenContent(struct RectMenu *menu, int slot)
{
	if (!MM_AP_ContentAvailable() || (unsigned)slot >= MEMCARD_ADV_PROFILE_COUNT)
	{
		s_apMenuState.notice = "CONTENT LOCKED IN A ROOM";
		RECTMENU_ClearInputAndTaps();
		return;
	}
	// Release the profile icons before Expanded refreshes character assets.
	// Keep the AP card mounted and give Custom Content its own menu cursor.
	s_apMenuState.slot = slot;
	s_apMenuState.contentFromSeed = s_apMenuState.page == AP_THIS_SEED;
	if (!s_apMenuState.contentFromSeed) { SelectProfile_Destroy(); }
	s_apMenuState.page = AP_SLOT_CONTENT;
	MM_CustomContent_ResetNavigation();
	MM_CustomContent_Open(menu, true);
	RECTMENU_ClearInputAndTaps();
}

static void MM_AP_SeedInspect(bool enable)
{
	if (s_apMenuState.seed.levBytes && MM_AP_ContentAvailable())
	{
		s_apMenuState.seedMatch = APSeedRequirements_Check(&s_apMenuState.seed, enable, s_apMenuState.seedSource);
	}
}

static void MM_AP_SeedStep(int direction)
{
	const struct APSeedRequirement *current = &s_apMenuState.seed;
	const int index = (current->index + current->count + direction) % current->count;
	struct APSeedRequirement next;
	if (!APSeedRequirements_Read(index, &next) || next.room != current->room || !APSeedCache_Valid(&next)) { return; }
	APSeedImport_Close(&s_apMenuState.importJob);
	s_apMenuState.seed = next;
	MM_AP_SeedInspect(false);
	FullScreenMenu_PlayMoveSound();
	RECTMENU_ClearInputAndTaps();
}

static bool MM_AP_SeedIsMissing(const struct APSeedRequirement *r)
{
	char source[128];
	const enum APSeedMatch match = APSeedRequirements_Check(r, false, source);
	return match == AP_SEED_MISSING || match == AP_SEED_EDITION;
}

// The file set on screen alone, or those this room still misses, up to one review.
static void MM_AP_SeedGather(void)
{
	s_apMissingCount = 0;
	const struct APSeedRequirement *current = &s_apMenuState.seed;
	if (current->count <= 1)
	{
		s_apMissing[s_apMissingCount++] = *current;
		return;
	}
	for (int i = 0; i < current->count && s_apMissingCount < AP_SEED_IMPORT_MAX; ++i)
	{
		struct APSeedRequirement *r = &s_apMissing[s_apMissingCount];
		if (APSeedRequirements_Read(i, r) && r->room == current->room && APSeedCache_Valid(r) && MM_AP_SeedIsMissing(r)) { ++s_apMissingCount; }
	}
}

// Show the next file set that still needs attention, or stay when none does.
static void MM_AP_SeedResume(void)
{
	MM_AP_SeedInspect(false);
	const struct APSeedRequirement first = s_apMenuState.seed;
	for (int i = 1; i < first.count && s_apMenuState.seedMatch == AP_SEED_INSTALLED; ++i)
	{
		struct APSeedRequirement next;
		if (!APSeedRequirements_Read((first.index + i) % first.count, &next) || next.room != first.room || !APSeedCache_Valid(&next)) { return; }
		s_apMenuState.seed = next;
		MM_AP_SeedInspect(false);
	}
	s_apMenuState.seedReady = s_apMenuState.seedMatch == AP_SEED_INSTALLED;
	if (s_apMenuState.seedReady) { s_apMenuState.seed = first; MM_AP_SeedInspect(false); }
}

static void MM_AP_SeedOpen(int slot)
{
	if (!MM_AP_ContentAvailable() || (unsigned)slot >= MEMCARD_ADV_PROFILE_COUNT) { return; }
	struct APProfile profile;
	struct APSeedRequirement seed = {0};
	if (APCard_Read(slot, &profile) == AP_PROFILE_SAVED) { APSeedCache_Load(slot, profile.room, &seed); }
	SelectProfile_Destroy();
	s_apMenuState.slot = slot;
	s_apMenuState.seed = seed;
	s_apMenuState.seedReturn = AP_SLOTS;
	s_apMenuState.page = AP_THIS_SEED;
	MM_AP_SeedInspect(false);
	RECTMENU_ClearInputAndTaps();
}

static void MM_AP_SeedRow(const char *label, const char *value, int row, u32 *ot)
{
	char safe[160];
	ContentText_Copy(safe, sizeof safe, value);
	const int available = FULLSCREEN_MENU_CONTENT_W - 2 * FULLSCREEN_MENU_ROW_PADDING -
	                      DecalFont_GetLineWidth((char *)label, FONT_SMALL) - FULLSCREEN_MENU_ROW_PADDING;
	ContentText_Scroll(safe, available < 298 ? available : 298, FONT_SMALL, sdata->frameCounter);
	int y = FullScreenMenu_RowY(row, 7);
	FullScreenMenu_DrawRowLabelEnabled(label, true, y, ot);
	FullScreenMenu_DrawValueText(safe, y, ot);
}

static void MM_AP_SeedPage(struct RectMenu *menu, u32 tapped, u32 *ot)
{
	if (!APCard_Active()) { MM_AP_Exit(); return; }
	struct APSeedImport *job = &s_apMenuState.importJob;
	const bool stop = job->stage == AP_IMPORT_FETCHING && FullScreenMenu_Back(tapped);
	if (job->stage == AP_IMPORT_FETCHING) { tapped = 0; }
	if (FullScreenMenu_Back(tapped) && (job->stage == AP_IMPORT_CHECKING || job->stage == AP_IMPORT_CONFIRM))
	{
		APSeedImport_Close(job);
		RECTMENU_ClearInputAndTaps();
		tapped = 0;
	}
	if (FullScreenMenu_Back(tapped) || !MM_AP_ContentAvailable())
	{
		APSeedImport_Close(job);
		const bool ready = s_apMenuState.seedReady;
		s_apMenuState.seedReady = false;
		APSeedRequirements_Reset();
		if (s_apMenuState.seedReturn == AP_SETUP)
		{
			// The refusal that led here named tracks that are installed now.
			if (ready) { s_apMenuState.notice = "TRACKS READY. JOIN AGAIN."; }
			s_apMenuState.page = AP_SETUP;
			RECTMENU_ClearInputAndTaps();
		}
		else { MM_AP_ShowSlots(); }
		return;
	}
	if (tapped & BTN_SQUARE)
	{
		APSeedImport_Close(job);
		MM_AP_OpenContent(menu, s_apMenuState.slot);
		return;
	}
	const struct APSeedRequirement *r = &s_apMenuState.seed;
	const bool multiple = r->count > 1;
	if (multiple && (job->stage == AP_IMPORT_IDLE || job->stage == AP_IMPORT_FAILED) && (tapped & (BTN_LEFT | BTN_RIGHT)))
	{
		MM_AP_SeedStep(tapped & BTN_RIGHT ? 1 : -1);
		tapped = 0;
	}
	char title[48] = "THIS SEED";
	if (multiple) { snprintf(title, sizeof title, "FILE SET %d/%d", r->index + 1, r->count); }
	FullScreenMenu_DrawTitle(title, 7, 0, ot);
	if (!r->room || !r->levBytes)
	{
		FullScreenMenu_DrawRowLabelEnabled(r->room ? "TRACKS READY AT LAST JOIN" : "CONNECT TO CHECK REQUIRED TRACKS",
		                                   true, FullScreenMenu_RowY(3, 7), ot);
		FullScreenMenu_DrawRowLabelEnabled("RACER LOOKS USE LOCAL FILES", true, FullScreenMenu_RowY(4, 7), ot);
		ContentMenu_DrawNotice("[ CUSTOM CONTENT   ^ BACK", ot);
	}
	else
	{
		const char *const status[] = {"NOT INSTALLED", "DIFFERENT EDITION", "REQUIRED MODE UNAVAILABLE",
		                              "INSTALLED BUT DISABLED", "COULD NOT ENABLE", "EXACT FILES ENABLED"};
		const bool missing = s_apMenuState.seedMatch == AP_SEED_MISSING || s_apMenuState.seedMatch == AP_SEED_EDITION;
		if (missing && (job->stage != AP_IMPORT_IDLE || (tapped & BTN_R1)))
		{
			const bool lookup = (tapped & BTN_R1) != 0;
			if (lookup && (job->stage == AP_IMPORT_IDLE || job->stage == AP_IMPORT_FAILED)) { MM_AP_SeedGather(); }
			APSeedImport_Update(job, s_apMissing, s_apMissingCount, lookup, (tapped & BTN_CROSS) != 0, stop);
			if (job->stage == AP_IMPORT_REVIEW)
			{
				static struct NativeContentImportFolder folders[AP_SEED_IMPORT_MAX];
				const int count = APSeedImport_Folders(job, s_apMissing, folders);
				MM_AP_OpenContent(menu, s_apMenuState.slot);
				MM_ContentImport_ReviewSeedFolders(folders, count);
				// Expanded's synchronous folder preparation now owns its copy.
				APSeedImport_Close(job);
				return;
			}
		}
		else if (tapped & BTN_CROSS)
		{
			MM_AP_SeedInspect(s_apMenuState.seedMatch == AP_SEED_DISABLED || s_apMenuState.seedMatch == AP_SEED_ENABLE_FAILED);
			RECTMENU_ClearInputAndTaps();
		}
		char lev[64], vrm[64];
		snprintf(lev, sizeof lev, "%u B   %.12s", (unsigned)r->levBytes, r->lev);
		snprintf(vrm, sizeof vrm, "%u B   %.12s", (unsigned)r->vrmBytes, r->vrm);
		char track[48] = "TRACK";
		if (multiple) { snprintf(track, sizeof track, "TRACK %d/%d", r->course, r->courses); }
		MM_AP_SeedRow(track, r->title, 0, ot);
		MM_AP_SeedRow("AUTHOR", *r->author ? r->author : "UNKNOWN", 1, ot);
		const char *role = !r->count ? "EDITION" : r->relic ? "RELIC RACE" : "STANDARD";
		MM_AP_SeedRow(role, *r->revision ? r->revision : "SEE FILE HASHES", 2, ot);
		MM_AP_SeedRow("LEV", lev, 3, ot);
		MM_AP_SeedRow("VRM", vrm, 4, ot);
		MM_AP_SeedRow("SOURCE", s_apMenuState.seedSource, 5, ot);
		MM_AP_SeedRow("LIBRARY", *job->message ? job->message : status[s_apMenuState.seedMatch], 6, ot);
		const bool disabled = s_apMenuState.seedMatch == AP_SEED_DISABLED || s_apMenuState.seedMatch == AP_SEED_ENABLE_FAILED;
		const char *prompt = disabled ? "* ENABLE   [ CONTENT   ^ BACK" : "* RECHECK   [ CONTENT   ^ BACK";
		if (missing) { prompt = "R1 CHECK SAPHI   [ CONTENT   ^ BACK"; }
		if (multiple)
		{
			prompt = missing ? "LEFT/RIGHT FILE  R1 GET ALL MISSING  ^ BACK" :
			         disabled ? "LEFT/RIGHT FILE  * ENABLE  [ CONTENT  ^ BACK" :
			                    "LEFT/RIGHT FILE  * CHECK  [ CONTENT  ^ BACK";
		}
		if (job->stage == AP_IMPORT_CHECKING) { prompt = "^ CANCEL"; }
		if (job->stage == AP_IMPORT_CONFIRM) { prompt = job->available > 1 ? "* DOWNLOAD ALL   ^ CANCEL" : "* DOWNLOAD LEV AND VRM   ^ CANCEL"; }
		if (job->stage == AP_IMPORT_FETCHING) { prompt = job->stopping ? "PLEASE WAIT" : "^ STOP AFTER THIS TRACK"; }
		ContentMenu_DrawNotice(prompt, ot);
	}
	FullScreenMenu_DrawFrame(7);
}

static void MM_AP_Choose(int slot)
{
	struct APProfile *p = &s_apMenuState.profile;
	memset(p, 0, sizeof(*p));
	enum APProfileStatus status = APCard_Read(slot, p);
	if (status == AP_PROFILE_INVALID)
	{
		s_apMenuState.notice = "CANNOT READ THIS SLOT";
		return;
	}
	if (s_apMenuState.linked && status == AP_PROFILE_SAVED && strcmp(p->player, s_apMenuState.linkPlayer))
	{
		s_apMenuState.notice = "ANOTHER PLAYER'S SLOT. CHOOSE AN EMPTY ONE.";
		return;
	}
	SelectProfile_Destroy();
	s_apMenuState.slot = slot;
	s_apMenuState.page = AP_SETUP;
	s_apMenuState.notice = NULL;
	s_apMenuState.row = status == AP_PROFILE_SAVED ? AP_JOIN : AP_SERVER;
	strcpy(s_apMenuState.password, p->password);
	if (status == AP_PROFILE_EMPTY)
	{
#if defined(CTR_AP_TEST_DEFAULTS)
		strcpy(p->address, "ws://localhost:38281");
		strcpy(p->player, "AppieCTR");
#endif
		p->hub = N_SANITY_BEACH;
	}
	if (s_apMenuState.linked)
	{
		// A link has no password. The one this slot kept is for its own server.
		if (!MM_AP_LinkFits(p)) { memset(s_apMenuState.password, 0, sizeof(s_apMenuState.password)); }
		strcpy(p->address, s_apMenuState.linkAddress);
		strcpy(p->player, s_apMenuState.linkPlayer);
		s_apMenuState.row = AP_JOIN;
		s_apMenuState.notice = "FROM YOUR ROOM LINK.  * START  ^ BACK";
	}
	RECTMENU_ClearInputAndTaps();
}

static void MM_AP_Stop(const char *reason)
{
	ArchipelagoSession_Close();
	ArchipelagoSolo_Leave();
	s_apMenuState.page = AP_SETUP;
	s_apMenuState.notice = reason;
	RECTMENU_ClearInputAndTaps();
}

static void MM_AP_Connect(const char *address, const char *player, const char *password)
{
	char journal[AP_CARD_PATH];
	struct APProfile *p = &s_apMenuState.profile;
	if (!APCard_Journal(s_apMenuState.slot, journal) ||
	    ArchipelagoSession_Connect("ctr-expanded-ap040", address, player, password, journal) != 0)
	{
		MM_AP_Stop("CANNOT START CONNECTION. CHECK SERVER AND SAVE FOLDER.");
		return;
	}
	// The first poll occurs on the next frame. Bind before receiving slot_data.
	ArchipelagoSession_ExpectRoom(s_apMenuState.other ? s_apMenuState.other : p->room);
	s_apMenuState.page = AP_CONNECTING;
	s_apMenuState.notice = "CONNECTING   ^ CANCEL";
	s_apMenuState.linked = false;
	ArchipelagoLink_NoteRoom(p->address, p->player);
}

static void MM_AP_Join(void)
{
	APSeedRequirements_Reset();
	struct APProfile *p = &s_apMenuState.profile;
	if (!APCard_ValidSetup(p))
	{
		s_apMenuState.notice = "CHECK SERVER AND PLAYER";
		return;
	}
	ArchipelagoSolo_Leave(); // one room at a time, also after a refused join
	if (ArchipelagoSolo_IsRoom(p->address))
	{
		s_apMenuState.page = AP_SOLO_STARTING;
		s_apMenuState.notice = "STARTING YOUR SOLO ROOM   ^ CANCEL";
		return;
	}
	MM_AP_Connect(p->address, p->player, s_apMenuState.password);
}

// The private server answers in a second or so.
static void MM_AP_SoloStarting(void)
{
	struct ArchipelagoSoloEndpoint endpoint;
	switch (ArchipelagoSolo_Start(&s_apMenuState.profile, s_apMenuState.password, &endpoint))
	{
	case AP_SOLO_HOST_STARTING: break;
	case AP_SOLO_HOST_READY: MM_AP_Connect(endpoint.uri, endpoint.player, endpoint.password); break;
	case AP_SOLO_HOST_FAILED:
		snprintf(s_apMenuState.refusal, sizeof(s_apMenuState.refusal), "%s", ArchipelagoSolo_Error());
		MM_AP_Stop(s_apMenuState.refusal);
		break;
	}
}

// A solo room keeps its slot: choosing it again resumes that one.
static void MM_AP_SoloPlay(void)
{
	struct APProfile *p = &s_apMenuState.profile;
	int slot = ArchipelagoSolo_FindSlot(s_solo230.play, s_solo230.playAs);
	char address[AP_CARD_ADDRESS];
	ArchipelagoSolo_Address(address, s_solo230.play);
	struct APProfile saved;
	if (slot >= 0)
	{
		if (APCard_Read(slot, &saved) != AP_PROFILE_SAVED || strcmp(saved.address, address) ||
		    strcmp(saved.player, s_solo230.playAs))
		{
			Solo_Text("PLAY SOLO", "The saved profile changed. Choose the room again.", SOLO_ROOM);
			return;
		}
		*p = saved;
		snprintf(s_apMenuState.password, sizeof(s_apMenuState.password), "%s", p->password);
	}
	else
	{
		// Opening the library never grants permission to replace a profile.
		// Prefer the selected slot, then look for an empty one on this card.
		for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; i++)
		{
			const int candidate = (s_apMenuState.slot + i) % MEMCARD_ADV_PROFILE_COUNT;
			if (APCard_Read(candidate, &saved) == AP_PROFILE_EMPTY)
			{
				slot = candidate;
				break;
			}
		}
		if (slot < 0)
		{
			Solo_Text("NO EMPTY AP SLOT", "A new player needs an empty AP slot. Your rooms and profiles are unchanged. You can still resume a saved player.", SOLO_ROOM);
			return;
		}
		memset(p, 0, sizeof(*p));
		p->hub = N_SANITY_BEACH;
		strcpy(p->address, address);
		snprintf(p->player, sizeof(p->player), "%s", s_solo230.playAs);
		snprintf(s_apMenuState.password, sizeof(s_apMenuState.password), "%s", s_solo230.password);
	}
	s_apMenuState.slot = slot;
	s_apMenuState.page = AP_SETUP;
	s_apMenuState.row = AP_JOIN;
	RECTMENU_ClearInputAndTaps();
	MM_AP_Join();
}

// The Solo library is available from saved profiles too. A pending room
// switch or incoming link keeps its own setup flow.
static int MM_AP_Rows(void)
{
	return s_apMenuState.linked || s_apMenuState.other || s_apMenuState.replacing ? AP_PLAY_SOLO : AP_ROWS;
}

static bool MM_AP_RowOpen(int row)
{
	const struct APProfile *p = &s_apMenuState.profile;
	if (row == AP_SERVER) { return !ArchipelagoSolo_IsRoom(p->address); }
	return row != AP_PLAYER || (!p->room && !s_apMenuState.other && !ArchipelagoSolo_IsRoom(p->address));
}

static void MM_AP_Mismatch(unsigned long long room)
{
	MM_AP_Stop(NULL);
	if (s_apMenuState.other || !s_apMenuState.profile.room || !room)
	{
		MM_AP_ShowSlots();
		s_apMenuState.notice = "ROOM CHANGED AGAIN";
		return;
	}
	s_apMenuState.other = room;
	s_apMenuState.target = -1;
	s_apMenuState.resumeOther = false;
	for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; ++i)
	{
		struct APProfile p;
		enum APProfileStatus status = APCard_Read(i, &p);
		if (status == AP_PROFILE_SAVED && p.room == room && !strcmp(p.player, s_apMenuState.profile.player))
		{
			s_apMenuState.target = i;
			s_apMenuState.resumeOther = true;
			break;
		}
		if (status == AP_PROFILE_EMPTY && s_apMenuState.target < 0) { s_apMenuState.target = i; }
	}
	s_apMenuState.page = AP_SWITCH;
}

static void MM_AP_Switch(bool replace)
{
	int slot = replace ? s_apMenuState.slot : s_apMenuState.target;
	struct APProfile existing;
	enum APProfileStatus status = APCard_Read(slot, &existing);
	struct APProfile *p = &s_apMenuState.profile;
	if (replace ? (status != AP_PROFILE_SAVED || existing.room != p->room) :
	    s_apMenuState.resumeOther ? (status != AP_PROFILE_SAVED || existing.room != s_apMenuState.other ||
	                                 strcmp(existing.player, p->player)) : status != AP_PROFILE_EMPTY)
	{
		MM_AP_ShowSlots();
		s_apMenuState.notice = "SLOT CHANGED";
		return;
	}
	s_apMenuState.replacing = replace ? p->room : 0;
	p->room = !replace && s_apMenuState.resumeOther ? existing.room : 0;
	p->racer = p->room ? existing.racer : 0;
	p->hub = p->room ? existing.hub : N_SANITY_BEACH;
	s_apMenuState.slot = slot;
	s_apMenuState.page = AP_SETUP;
	s_apMenuState.row = AP_JOIN;
	MM_AP_Join();
}

static void MM_AP_Advance(void)
{
	const char *failure = ArchipelagoSession_Error();
	if (failure)
	{
		unsigned long long other = ArchipelagoSession_OtherRoom();
		if (other) { MM_AP_Mismatch(other); return; }
		if (strstr(failure, "InvalidPassword")) { failure = "INCORRECT PASSWORD. EDIT PASSWORD AND RETRY."; }
		else if (strstr(failure, "InvalidSlot")) { failure = "PLAYER NOT FOUND. CHECK NAME AND ROOM."; }
		else if (strstr(failure, "SlotAlreadyTaken")) { failure = "PLAYER ALREADY CONNECTED. CLOSE THE OTHER GAME."; }
		else if (strstr(failure, "InvalidGame")) { failure = "WRONG GAME FOR THIS PLAYER. CHECK ROOM."; }
		ContentText_Copy(s_apMenuState.refusal, sizeof(s_apMenuState.refusal), failure);
		struct APSeedRequirement seed;
		const unsigned long long expected = s_apMenuState.other ? s_apMenuState.other : s_apMenuState.profile.room;
		bool preview = APSeedRequirements_Read(0, &seed) && APSeedCache_Valid(&seed) && (!expected || expected == seed.room);
		MM_AP_Stop(s_apMenuState.refusal);
		// A refused join never binds or replaces a slot. Keep this preview
		// in memory only, and return to setup to retry after an import.
		if (preview && MM_AP_ContentAvailable())
		{
			s_apMenuState.seed = seed;
			s_apMenuState.seedReturn = AP_SETUP;
			s_apMenuState.page = AP_THIS_SEED;
			MM_AP_SeedResume();
			// Nothing was missing, so the refusal still stands.
			s_apMenuState.seedReady = false;
		}
		return;
	}
	const unsigned long long room = ArchipelagoSession_Room();
	if (!room) { return; }
	struct APProfile verified = s_apMenuState.profile;
	if ((s_apMenuState.other && s_apMenuState.other != room) || (verified.room && verified.room != room))
	{
		MM_AP_Mismatch(room);
		return;
	}
	// A room ID can arrive before its racer unlocks. Keep the saved choice until inventory is ready.
	if (!APHub_Live()) { return; }
	if (ArchipelagoSolo_IsRoom(verified.address) && !s_apMenuState.other && !s_apMenuState.replacing)
	{
		struct APProfile current;
		enum APProfileStatus status = APCard_Read(s_apMenuState.slot, &current);
		if (verified.room ? (status != AP_PROFILE_SAVED || current.room != verified.room ||
		                     strcmp(current.address, verified.address) || strcmp(current.player, verified.player)) :
		                    status != AP_PROFILE_EMPTY)
		{
			MM_AP_Stop("AP SLOT CHANGED. RETURN TO PROFILES.");
			return;
		}
	}
	ArchipelagoSession_ApplyOptions(APCard_Options());
	verified.room = room;
	strcpy(verified.password, s_apMenuState.password);
	verified.racer = ArchipelagoKart_ResumeRacer(s_apMenuState.profile.room ? s_apMenuState.profile.racer : -1);
	verified.face = ArchipelagoKart_EngineRacer(verified.racer);
	if (s_apMenuState.replacing ? !APCard_Replace(s_apMenuState.slot, s_apMenuState.replacing, &verified) :
	    !APCard_Save(s_apMenuState.slot, &verified))
	{
		MM_AP_Stop("CANNOT SAVE AP PROFILE");
		return;
	}
	memset(s_apMenuState.password, 0, sizeof(s_apMenuState.password));
	struct APSeedRequirement seed;
	if (!APSeedRequirements_Read(0, &seed)) { seed = (struct APSeedRequirement){.room = room}; }
	APSeedRequirements_Reset();
	if (seed.room == room) { APSeedCache_Store(s_apMenuState.slot, &seed); }
	struct GameTracker *gGT = GAME_TRACKER;
	sdata->advProfileIndex = s_apMenuState.slot;
	sdata->advProgress.characterID = verified.face;
	sdata->advProgress.HubLevYouSavedOn = verified.hub;
	snprintf(sdata->advProgress.name, sizeof(sdata->advProgress.name), "%.*s",
	         (int)sizeof(sdata->advProgress.name) - 1, verified.player);
	ArchipelagoKart_Seat();
	gGT->numPlyrNextGame = 1;
	gGT->podiumRewardID = NOFUNC;
	gGT->gameMode1 |= ADVENTURE_MODE;
	gGT->gameMode2 &= ~CHEAT_ALL;
	gGT->currLEV = verified.hub;
	memcpy(gGT->prevNameEntered, sdata->advProgress.name, sizeof(gGT->prevNameEntered));
	memcpy(gGT->currNameEntered, sdata->advProgress.name, sizeof(gGT->currNameEntered));
	s_apMenuState.page = AP_LOADING;
	FullScreenMenu_SetShadedFrame(false);
	RECTMENU_ClearInputAndTaps();
	MM_DESIRED_MENU = QueueLoadTrack_GetMenuPtr();
}

// A room that moved to another port keeps its password. The one this slot
// saved never goes to another host.
static void MM_AP_ServerEdited(void)
{
	const struct APProfile *p = &s_apMenuState.profile;
	if (!*s_apMenuState.editedAddress || !*p->password || strcmp(s_apMenuState.password, p->password) ||
	    ArchipelagoLink_SameHost(s_apMenuState.editedAddress, p->address)) { return; }
	memset(s_apMenuState.password, 0, sizeof(s_apMenuState.password));
	s_apMenuState.notice = "NEW SERVER: SAVED PASSWORD LEFT OUT";
}

static void MM_AP_SetupInput(u32 tapped)
{
	struct APProfile *p = &s_apMenuState.profile;
	char *fields[] = {p->address, p->player, s_apMenuState.password};
	size_t limits[] = {sizeof(p->address), sizeof(p->player), sizeof(s_apMenuState.password)};
	int row = s_apMenuState.row;
	if (s_apMenuState.editing)
	{
		if (tapped & (BTN_TRIANGLE | BTN_START | BTN_CIRCLE | BTN_CROSS))
		{
			if (!(tapped & (BTN_TRIANGLE | BTN_START))) { snprintf(fields[row], limits[row], "%s", NativeTextEdit_Value()); }
			NativeTextEdit_Close();
			s_apMenuState.editing = false;
		}
		else { ContentMenu_PollTextEdit(&s_apMenuState.editing, fields[row], limits[row]); }
		if (!s_apMenuState.editing)
		{
			if (row == AP_SERVER) { MM_AP_ServerEdited(); }
			RECTMENU_ClearInputAndTaps();
		}
		return;
	}
	if (tapped & BTN_L1) { MM_AP_StreamMode(s_apMenuState.reveal); }
	else if (FullScreenMenu_Back(tapped)) { MM_AP_ShowSlots(); }
	else if (tapped & (BTN_UP | BTN_DOWN))
	{
		const int rows = MM_AP_Rows();
		int step = tapped & BTN_DOWN ? 1 : rows - 1;
		do { row = (row + step) % rows; } while (!MM_AP_RowOpen(row));
		s_apMenuState.row = row;
	}
	else if (FullScreenMenu_Confirm(tapped))
	{
		s_apMenuState.notice = NULL;
		if (row == AP_JOIN) { MM_AP_Join(); }
		else if (row == AP_PLAY_SOLO)
		{
			s_apMenuState.notice = Solo_Begin(p->room && !s_apMenuState.reveal ? "" : p->player);
			if (!s_apMenuState.notice) { s_apMenuState.page = AP_SOLO; }
		}
		else if (MM_AP_RowOpen(row))
		{
			strcpy(s_apMenuState.editedAddress, p->address);
			s_apMenuState.editing = NativeTextEdit_BeginForGame(fields[row], limits[row]);
			if (!s_apMenuState.editing) { s_apMenuState.notice = "TEXT ENTRY UNAVAILABLE"; }
		}
	}
}

// Browse the same packaged roll without changing level, player or room.
static void MM_AP_Credits(u32 tap, u32 *ot)
{
	enum { ROWS = 9 };
	const struct NativeCredits *page = s_apMenuState.credits;
	if (FullScreenMenu_Back(tap) || !page)
	{
		if (page) { NativeCredits_Release(); }
		s_apMenuState.credits = NULL;
		s_apMenuState.page = AP_SLOTS;
		RECTMENU_ClearInputAndTaps();
		return;
	}
	const u32 move = FullScreenMenu_NavWithRepeat(tap, (u32)sdata->gGamepads->gamepad[0].buttonsHeldCurrFrame);
	int top = s_apMenuState.creditTop;
	if (move & BTN_DOWN) { ++top; }
	if (move & BTN_UP) { --top; }
	if (tap & BTN_R1) { top += ROWS; }
	if (tap & BTN_L1) { top -= ROWS; }
	if (top > page->count - ROWS) { top = page->count - ROWS; }
	if (top < 0) { top = 0; }
	s_apMenuState.creditTop = top;
	FullScreenMenu_DrawTitle("CTR ARCHIPELAGO CREDITS", ROWS, 0, ot);
	for (int i = 0; i < ROWS && top + i < page->count; ++i)
	{
		const struct NativeCreditLine *line = &page->lines[top + i];
		if (!line->text) { continue; }
		char text[160];
		ContentText_Copy(text, sizeof(text), line->text);
		ContentText_Scroll(text, FULLSCREEN_MENU_CONTENT_W - 24, FONT_SMALL, sdata->frameCounter);
		DecalFont_DrawLineOT(text, 256, FullScreenMenu_RowY(i, ROWS), FONT_SMALL,
		                     JUSTIFY_CENTER | (line->heading ? ORANGE : WHITE), ot);
	}
	FullScreenMenu_DrawFrame(ROWS);
	ContentMenu_DrawNotice("UP/DOWN SCROLL  L1/R1 PAGE  ^ BACK", ot);
}

#include "MM_APSharing.h"
static void MM_AP_Update(struct RectMenu *menu)
{
	u32 *ot = GAME_TRACKER->backBuffer->otMem.uiOT;
	u32 tapped = (u32)sdata->gGamepads->gamepad[0].buttonsTapped;
	const char *title = LANG_GetString(LNG_EXPANDED_ARCHIPELAGO);
	switch (s_apMenuState.page)
	{
	case AP_WAIT_CARD:
		if (FullScreenMenu_Back(tapped)) { MM_AP_Exit(); }
		else if (APCard_Open())
		{
			s_apMenuState.reveal = !APCard_StreamMode();
			if (sdata->gGamepads->gamepad[0].buttonsHeldCurrFrame & BTN_L1) { s_apMenuState.reveal = false; }
			if (!s_apMenuState.linked && ArchipelagoReports_ShouldOffer())
			{
				s_apMenuState.page = AP_SHARING;
				RECTMENU_ClearInputAndTaps();
			}
			else { MM_AP_ShowSlots(); }
		}
		else { ContentMenu_DrawNotice("WAITING FOR MEMORY CARD", ot); }
		return;
	case AP_SHARING:
		if (MM_APSharing_Update(&s_apMenuState.shareRow, tapped, ot)) { MM_AP_ShowSlots(); }
		return;
	case AP_THIS_SEED:
		MM_AP_SeedPage(menu, tapped, ot);
		return;
	case AP_SLOT_CONTENT:
		if (MM_AP_ContentAvailable() && MM_CustomContent_Update(menu))
		{
			RECTMENU_ClearInputAndTaps();
			return;
		}
		if (!APCard_Active()) { MM_AP_Exit(); return; }
		MM_CustomContent_ResetNavigation();
		if (s_apMenuState.contentFromSeed && MM_AP_ContentAvailable())
		{
			s_apMenuState.page = AP_THIS_SEED;
			MM_AP_SeedResume();
			RECTMENU_ClearInputAndTaps();
			return;
		}
		MM_AP_ShowSlots();
		return;
	case AP_CREDITS:
		MM_AP_Credits(tapped, ot);
		if (s_apMenuState.page != AP_SLOTS) { return; }
		tapped = 0;
		/* fall through */
	case AP_SLOTS:
	{
		struct RectMenu *slots = &data.menuFourAdvProfiles;
		MM_AP_TakeLink();
		if (tapped & BTN_R2)
		{
			s_apMenuState.credits = NativeCredits_LoadText();
			if (s_apMenuState.credits)
			{
				s_apMenuState.creditTop = 0;
				s_apMenuState.page = AP_CREDITS;
				RECTMENU_ClearInputAndTaps();
				MM_AP_Credits(0, ot);
				return;
			}
			s_apMenuState.notice = "CREDITS UNAVAILABLE. CHECK THE INSTALLATION.";
		}
		if ((tapped & BTN_L2) && !s_apMenuState.linked && *s_apLastLink.address)
		{
			strcpy(s_apMenuState.linkAddress, s_apLastLink.address);
			strcpy(s_apMenuState.linkPlayer, s_apLastLink.player);
			s_apMenuState.linked = true;
			s_apMenuState.notice = NULL;
			for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; ++i)
			{
				if (MM_AP_LinkFits(&s_apMenuState.previews[i])) { slots->rowSelected = i; break; }
			}
			RECTMENU_ClearInputAndTaps();
			tapped = 0;
		}
		if (tapped & BTN_R1) { MM_AP_SeedOpen(slots->rowSelected); return; }
		if (tapped & BTN_SQUARE)
		{
			MM_AP_OpenContent(menu, slots->rowSelected);
			return;
		}
		if (tapped & BTN_L1)
		{
			MM_AP_StreamMode(s_apMenuState.reveal);
			for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; ++i) { MM_AP_Label(i); }
			RECTMENU_ClearInputAndTaps();
		}
		if (tapped & BTN_SELECT)
		{
			struct APProfile profile;
			if (APCard_Read(slots->rowSelected, &profile) != AP_PROFILE_EMPTY)
			{
				s_apMenuState.slot = slots->rowSelected;
				SelectProfile_Destroy();
				s_apMenuState.page = AP_CLEAR;
				RECTMENU_ClearInputAndTaps();
			}
			return;
		}
		if (SelectProfile_InputLogic(slots, MEMCARD_ADV_PROFILE_COUNT, 0))
		{
			if (slots->rowSelected < 0) { MM_AP_Exit(); }
			else { MM_AP_Choose(slots->rowSelected); }
			return;
		}
		DecalFont_DrawLineOT((char *)title, 256, 24, FONT_BIG, JUSTIFY_CENTER | ORANGE, ot);
		DecalFont_DrawLineOT(!s_apMenuState.linked && *s_apLastLink.address ? "L2 USE LAST LINK     R2 CREDITS" : "R2 CREDITS",
		                     256, 44, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
		for (int i = 0; i < MEMCARD_ADV_PROFILE_COUNT; i++)
		{
			SelectProfile_DrawAdvProfile(MM_AP_Preview(i), (i & 1) * 0xea + 0x1a, (i >> 1) * 0x43 + 0x3c,
			                             i == slots->rowSelected, i, 0, slots->drawStyle);
		}
		ContentMenu_DrawNotice(s_apMenuState.notice ? s_apMenuState.notice :
		                       s_apMenuState.linked ? "ROOM LINK: CHOOSE A SLOT   ^ CANCEL" :
		                       s_apMenuState.reveal ? "R1 THIS SEED  [ CONTENT  L1 HIDE  SELECT CLEAR" :
		                                              "R1 THIS SEED  [ CONTENT  L1 SHOW  SELECT CLEAR", ot);
		return;
	}
	case AP_CLEAR:
	{
		char prompt[64];
		snprintf(prompt, sizeof(prompt), "CLEAR AP SLOT %d?", s_apMenuState.slot + 1);
		FullScreenMenu_DrawTitle(prompt, 1, 0, ot);
		FullScreenMenu_DrawRowLabelEnabled("PENDING CHECKS WILL BE KEPT", true, FullScreenMenu_RowY(0, 1), ot);
		FullScreenMenu_DrawFrame(1);
		ContentMenu_DrawNotice("*   CLEAR     ^   CANCEL", ot);
		if (FullScreenMenu_Back(tapped)) { MM_AP_ShowSlots(); }
		else if (tapped & BTN_CROSS)
		{
			bool cleared = APCard_Clear(s_apMenuState.slot);
			if (cleared) { APSeedCache_Clear(s_apMenuState.slot); }
			MM_AP_ShowSlots();
			if (!cleared) { s_apMenuState.notice = "CANNOT CLEAR AP SLOT"; }
		}
		return;
	}
	case AP_SWITCH:
	case AP_REPLACE:
	{
		bool replace = s_apMenuState.page == AP_REPLACE;
		char prompt[64];
		if (replace) { snprintf(prompt, sizeof(prompt), "REPLACE AP SLOT %d?", s_apMenuState.slot + 1); }
		else if (s_apMenuState.target >= 0)
		{
			snprintf(prompt, sizeof(prompt), "%s AP SLOT %d", s_apMenuState.resumeOther ? "RESUME" : "USE EMPTY", s_apMenuState.target + 1);
		}
		else { strcpy(prompt, "NO EMPTY AP SLOT"); }
		FullScreenMenu_DrawTitle(replace ? "CONFIRM" : "DIFFERENT ROOM", 2, 0, ot);
		FullScreenMenu_DrawRowLabelEnabled(prompt, true, FullScreenMenu_RowY(0, 2), ot);
		FullScreenMenu_DrawRowLabelEnabled(replace ? "SERVER SAVE AND CHECKS KEPT" : "CURRENT SLOT UNCHANGED", true, FullScreenMenu_RowY(1, 2), ot);
		FullScreenMenu_DrawFrame(2);
		ContentMenu_DrawNotice(replace ? "* REPLACE  ^ CANCEL" : s_apMenuState.resumeOther ? "* RESUME  ^ BACK" :
		                       s_apMenuState.target < 0 ? "[ REPLACE  ^ BACK" : "* USE  [ REPLACE  ^ BACK", ot);
		if (FullScreenMenu_Back(tapped)) { MM_AP_ShowSlots(); }
		else if (!replace && !s_apMenuState.resumeOther && (tapped & BTN_SQUARE))
		{
			s_apMenuState.page = AP_REPLACE;
			RECTMENU_ClearInputAndTaps();
		}
		else if ((tapped & BTN_CROSS) && (replace || s_apMenuState.target >= 0)) { MM_AP_Switch(replace); }
		return;
	}
	case AP_SETUP:
		MM_AP_SetupInput(tapped);
		break;
	case AP_SOLO:
		if (!APCard_Active()) { MM_AP_Exit(); return; }
		switch (Solo_Update(tapped, (u32)sdata->gGamepads->gamepad[0].buttonsHeldCurrFrame, ot))
		{
		case SOLO_STAY: break;
		case SOLO_LEAVE: s_apMenuState.page = AP_SETUP; RECTMENU_ClearInputAndTaps(); break;
		case SOLO_PLAY: MM_AP_SoloPlay(); break;
		}
		return;
	case AP_SOLO_STARTING:
		if (FullScreenMenu_Back(tapped)) { MM_AP_Stop("CANCELLED"); }
		else { MM_AP_SoloStarting(); }
		break;
	case AP_CONNECTING:
		if (FullScreenMenu_Back(tapped)) { MM_AP_Stop("CANCELLED"); }
		else { MM_AP_Advance(); }
		break;
	case AP_LOADING:
		return;
	}
	if (s_apMenuState.page != AP_SETUP && s_apMenuState.page != AP_SOLO_STARTING && s_apMenuState.page != AP_CONNECTING) { return; }
	struct APProfile *p = &s_apMenuState.profile;
	const char *labels[] = {"SERVER", "PLAYER", "PASSWORD", p->room ? "RESUME" : "NEW GAME", "PLAY SOLO"};
	const int rows = MM_AP_Rows();
	const bool solo = ArchipelagoSolo_IsRoom(p->address);
	const char *values[] = {solo ? "PLAY SOLO" : p->address, p->player, *s_apMenuState.password ? "SET" : "NONE"};
	FullScreenMenu_DrawTitle(title, rows, 0, ot);
	for (int i = 0; i < rows; i++)
	{
		int y = FullScreenMenu_RowY(i, rows);
		bool selected = i == s_apMenuState.row;
		if (selected) { FullScreenMenu_DrawRowHighlight(GAME_TRACKER, ot, y, 1); }
		FullScreenMenu_DrawRowLabelEnabled(labels[i], MM_AP_RowOpen(i), y, ot);
		if (i == AP_JOIN || i == AP_PLAY_SOLO) { continue; }
		const char *edit = NULL;
		if (selected && s_apMenuState.editing)
		{
			edit = NativeTextEdit_Value();
		}
		char safe[256];
		bool masked = i != AP_PASSWORD && !s_apMenuState.reveal && !(solo && i == AP_SERVER);
		if (edit && (i == AP_PASSWORD || masked)) { APUI_Password(safe, sizeof(safe), edit); }
		else { ContentText_Copy(safe, sizeof(safe), masked ? "HIDDEN" : edit ? edit : values[i]); }
		if (edit) { FullScreenMenu_DrawEditableValue(safe, 310, y, ot); }
		else
		{
			ContentText_Scroll(safe, 310, FONT_SMALL, sdata->frameCounter);
			FullScreenMenu_DrawValueText(safe, y, ot);
		}
	}
	if (s_apMenuState.editing) { ContentMenu_DrawNotice("* ACCEPT  ^ CANCEL  ENTER/ESC", ot); }
	else if (s_apMenuState.notice) { ContentMenu_DrawNotice(s_apMenuState.notice, ot); }
	else if (s_apMenuState.page == AP_SETUP) { ContentMenu_DrawNotice(s_apMenuState.reveal ? "L1 HIDE  * SELECT  ^ BACK" : "L1 DETAILS  * SELECT  ^ BACK", ot); }
	FullScreenMenu_DrawFrame(rows);
}
