// AP pause pages use Expanded's full-screen list, text and input helpers.
// Node identity is a physical entrance. Never infer it from the route title.
#include <game/adventure-rules/ArchipelagoHub.h>
#include <game/adventure-rules/ArchipelagoKart.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include <game/adventure-rules/ArchipelagoShop.h>
#include <ap_race_structure_logic.h>
#include <ap_item_flags.h>
#include <ap_tracker_checks.h>
#include <text/content_text.h>
#include "menu-helpers/MM_FullScreenMenu.c"

#include <platform/archipelago_card.h>
#include <platform/archipelago_solo.h>
#include "APHubPrompts.h"
#include "APRacerPortraits.h"
#include "APHubMap.h"

enum HubPage { HUB_ROOT, HUB_TRACKER, HUB_ACTIONS, HUB_CHECKS, HUB_TRAVEL, HUB_RACER, HUB_SETUP, HUB_SHOP, HUB_LOOKS, HUB_REPORT, HUB_REPORT_SEND, HUB_SHARED, HUB_HITS, HUB_ITEMS, HUB_ROSTER, HUB_HINTS, HUB_GOALS, HUB_WUMPA, HUB_REMAINING, HUB_WEAPONS, HUB_LETTERS, HUB_RELICS, HUB_RIVALS };
static const enum HubPage s_trackerTabs[] = {
	HUB_LETTERS, HUB_RELICS, HUB_WEAPONS, HUB_ITEMS, HUB_ROSTER,
	HUB_RIVALS, HUB_WUMPA, HUB_HINTS, HUB_GOALS, HUB_REMAINING
};
enum { HUB_TAB_COUNT = 5 + len(s_trackerTabs) };
_Static_assert(len(s_trackerTabs) == HUB_RIVALS - HUB_ITEMS + 1, "list every tracker page");
enum HubOption { HUB_RESUME, HUB_OPEN_TRACKER, HUB_OPEN_TRAVEL, HUB_OPEN_RACER, HUB_OPEN_SETUP, HUB_OPEN_SHOP, HUB_SAVE, HUB_OPTIONS, HUB_QUIT };
static const char *const s_hubNames[] = {"GEM STONE VALLEY", "N. SANITY BEACH", "THE LOST RUINS", "GLACIER PARK", "CITADEL CITY"};
// Travel order is presentation only. The AP room numbers Gem Stone Valley first.
static const int s_travelHub[] = {1, 0, 2, 3, 4};
// Colours of the original tracker.
static const char *const s_checkWords[] = {"OUT OF LOGIC", "IN LOGIC", "UNKNOWN", "DONE", "NO CHECK"};
static const int s_checkColors[] = {CORTEX_RED, LIGHT_GREEN, CRASH_BLUE, GRAY, GRAY};
static const char *const s_reportReasons[] = {"I CANNOT REACH IT", "EASIER THAN SHOWN", "OTHER LOGIC MISMATCH"};
static struct RectMenu s_hubPause;
static struct RectMenu s_raceSetup;
static struct RectMenu s_hubSave;
static struct
{
	enum HubPage page, parent;
	struct RectMenu *racePause;
	bool atPad, accepted, reportable, readyOnly, pauseShop;
	struct APHubGuide guide;
	int acceptedMode, focusCheck, hitShortcut;
	int weapons, weaponsLeft, hits, hitsLeft;
	struct FullScreenMenu_Scroll scroll;
	struct APRacerPicker picker;
	s16 cursor, root, nodes[5], action, lookParent;
	int hub, physical, firstRow, route, check, pads[AP_HUB_NODES];
	struct ArchipelagoShopRow offer;
	u32 opened, since;
	const char *message;
} s_hubUI;

static void HubPage_Open(enum HubPage page, int cursor)
{
	if (page == HUB_HITS || (page == HUB_CHECKS && s_hubUI.page != HUB_REPORT && s_hubUI.page != HUB_REPORT_SEND))
	{
		s_hubUI.focusCheck = -1;
	}
	s_hubUI.page = page;
	s_hubUI.picker.count = 0;
	if (page == HUB_RACER || page == HUB_ROSTER) { cursor = APRacer_Open(&s_hubUI.picker, cursor); }
	s_hubUI.firstRow = 0;
	s_hubUI.route = 0;
	s_hubUI.cursor = (s16)cursor;
	s_hubUI.scroll = (struct FullScreenMenu_Scroll){.visibleRows = page == HUB_TRACKER ? 7 : 9};
	if (page == HUB_TRACKER) { APHubMap_Prepare(s_hubUI.hub); }
	s_hubUI.opened = s_hubUI.since = sdata->frameCounter;
	s_hubUI.message = NULL;
	s_hubUI.reportable = false;
	s_hubUI.guide.valid = false;
	RECTMENU_ClearInputAndTaps();
}

static bool HubPage_Activity(int activity, struct APHubRow *row)
{
	return s_hubUI.atPad ? APHub_AtPad(s_hubUI.hub, s_hubUI.physical, activity, row) :
	                       APHub_Row(s_hubUI.hub, s_hubUI.physical, activity, row);
}

static int HubPage_Local(int index)
{
	if (s_hubUI.page == HUB_HITS) { return APHub_HitIndex(s_hubUI.hub, s_hubUI.physical, index); }
	return APHub_LocalIndex(s_hubUI.hub, s_hubUI.physical, index);
}

static bool HubPage_ShopAllowed(void)
{
	const struct GameTracker *g = GAME_TRACKER;
	return g_config.saveAnywhere && APHub_CanSave() && ArchipelagoShop_Count(ArchipelagoShop_CurrentHub()) > 0 &&
	       !(g->cameraDC[0].flags & CAMERA_FLAG_TRANSITION_AWAY) && !(g->gameMode2 & VEH_FREEZE_PODIUM) &&
	       g->podiumRewardID == NOFUNC && sdata->AkuHint_RequestedHint == -1 && !sdata->AkuAkuHintState &&
	       !sdata->XA_State && (!g->drivers[0] || g->drivers[0]->kartState != KS_WARP_PAD);
}

static int HubPage_Count(void)
{
	struct APHubRow row;
	switch (s_hubUI.page)
	{
	case HUB_ROOT: return HUB_QUIT + 1;
	case HUB_TRACKER: return APHub_Nodes(s_hubUI.hub, s_hubUI.pads);
	case HUB_ACTIONS:
	case HUB_HITS:
	case HUB_CHECKS:
		if (!HubPage_Activity(0, &row)) { return 0; }
		if (s_hubUI.page == HUB_ACTIONS) { return row.activities; }
		if (s_hubUI.page == HUB_HITS) { return row.hits; }
		s_hubUI.weapons = row.shared - row.hits;
		s_hubUI.weaponsLeft = row.sharedLeft - row.hitsLeft;
		s_hubUI.hits = row.hits;
		s_hubUI.hitsLeft = row.hitsLeft;
		s_hubUI.hitShortcut = row.total - row.shared + !!s_hubUI.weapons;
		return s_hubUI.hitShortcut + !!row.hits;
	case HUB_WEAPONS:
	case HUB_SHARED: return APHub_WeaponRow(-1, NULL, 0, NULL, 0, NULL);
	case HUB_LETTERS: return APHub_Guide(&s_hubUI.guide, AP_GUIDE_LETTERS, s_hubUI.readyOnly);
	case HUB_RELICS: return APHub_Guide(&s_hubUI.guide, AP_GUIDE_RELICS, false);
	case HUB_RIVALS: return APHub_Guide(&s_hubUI.guide, AP_GUIDE_RIVALS, false);
	case HUB_TRAVEL: return len(s_hubNames);
	case HUB_ROSTER:
	case HUB_RACER: return s_hubUI.picker.count ? s_hubUI.picker.count : ArchipelagoKart_RosterCount();
	case HUB_LOOKS: return ArchipelagoKart_LookCount(s_hubUI.lookParent);
	case HUB_ITEMS:
	{
		char unused[8];
		enum APHubCheckState state;
		return APHub_ItemRow(-1, unused, sizeof(unused), unused, sizeof(unused), &state);
	}
	case HUB_GOALS:
	case HUB_WUMPA:
	case HUB_REMAINING: return APHub_Summary(s_hubUI.page - HUB_GOALS, 0, NULL, 0, NULL, 0);
	case HUB_HINTS: return APHub_Hints() > 0 ? APHub_Hints() : 0;
	case HUB_SETUP: return 5;
	case HUB_REPORT: return len(s_reportReasons);
	case HUB_REPORT_SEND: return 1;
	case HUB_SHOP: return ArchipelagoShop_Count(ArchipelagoShop_CurrentHub());
	}
	return 0;
}

static void HubPage_Resume(struct RectMenu *menu)
{
	RECTMENU_ClearInputAndTaps();
	RECTMENU_Hide(menu);
	GAME_TRACKER->cooldownFromUnpauseUntilPause = 5;
	if (s_hubUI.atPad) { return; }
	ElimBG_Deactivate(GAME_TRACKER);
	GAME_TRACKER->gameMode1 &= ~PAUSE_1;
	MainFrame_TogglePauseAudio(0);
}

static void HubPage_Back(struct RectMenu *menu)
{
	if (s_hubUI.atPad && s_hubUI.page == HUB_ACTIONS) { HubPage_Resume(menu); return; }
	switch (s_hubUI.page)
	{
	case HUB_ROOT: HubPage_Resume(menu); break;
	case HUB_LOOKS: HubPage_Open(HUB_RACER, s_hubUI.lookParent); break;
	case HUB_HITS:
	case HUB_SHARED: HubPage_Open(HUB_CHECKS, s_hubUI.check); break;
	case HUB_SHOP:
		if (s_hubUI.pauseShop) { HubPage_Open(HUB_ROOT, s_hubUI.root); break; }
		RECTMENU_ClearInputAndTaps();
		RECTMENU_Hide(menu);
		break;
	case HUB_CHECKS:
		if (s_hubUI.parent == HUB_ACTIONS) { HubPage_Open(HUB_ACTIONS, s_hubUI.action); break; }
		HubPage_Open(HUB_TRACKER, s_hubUI.nodes[s_hubUI.hub]);
		break;
	case HUB_ACTIONS: HubPage_Open(HUB_TRACKER, s_hubUI.nodes[s_hubUI.hub]); break;
	case HUB_REPORT: HubPage_Open(HUB_CHECKS, s_hubUI.check); break;
	case HUB_REPORT_SEND: HubPage_Open(HUB_REPORT, s_hubUI.route); break;
	case HUB_TRACKER:
	case HUB_TRAVEL:
	case HUB_RACER:
	case HUB_ITEMS:
	case HUB_ROSTER:
	case HUB_GOALS:
	case HUB_WUMPA:
	case HUB_REMAINING:
	case HUB_HINTS:
	case HUB_LETTERS:
	case HUB_RELICS:
	case HUB_RIVALS:
	case HUB_WEAPONS:
	case HUB_SETUP: HubPage_Open(HUB_ROOT, s_hubUI.root); break;
	}
}

static void HubPage_Choose(struct RectMenu *menu)
{
	int i = s_hubUI.cursor;
	switch (s_hubUI.page)
	{
	case HUB_ROOT:
		s_hubUI.root = (s16)i;
		switch (i)
		{
		case HUB_RESUME: HubPage_Resume(menu); break;
		case HUB_OPEN_TRACKER: HubPage_Open(HUB_TRACKER, s_hubUI.nodes[s_hubUI.hub]); break;
		case HUB_OPEN_TRAVEL:
			for (int j = 0; j < (int)len(s_travelHub); ++j)
			{
				if (GAME_TRACKER->levelID == GEM_STONE_VALLEY + s_travelHub[j]) { HubPage_Open(HUB_TRAVEL, j); break; }
			}
			break;
		case HUB_OPEN_RACER: HubPage_Open(HUB_RACER, ArchipelagoKart_Racer()); break;
		case HUB_OPEN_SETUP: HubPage_Open(HUB_SETUP, 0); break;
		case HUB_OPEN_SHOP:
			if (ArchipelagoShop_Count(ArchipelagoShop_CurrentHub()) <= 0) { s_hubUI.message = "NO SHOP AVAILABLE"; break; }
			if (!HubPage_ShopAllowed()) { s_hubUI.message = "SHOP AT THE HUB SAVE POINT"; break; }
			s_hubUI.pauseShop = true;
			ArchipelagoShop_Opened();
			HubPage_Open(HUB_SHOP, 0);
			break;
		case HUB_SAVE:
			s_hubUI.message = APHub_CanSave() && APCard_RememberHub(sdata->advProfileIndex, ArchipelagoSession_Room(), GAME_TRACKER->levelID)
			                  ? "AP HUB SAVED" : "CANNOT SAVE AP HUB";
			break;

		case HUB_OPTIONS: MM_ConfigMenu_Open(menu, CONFIG_MENU_PAUSE); break;
		case HUB_QUIT:
			RECTMENU_ClearInputAndTaps();
			sdata->ptrDesiredMenu = &data.menuQuit;
			data.menuQuit.rowSelected = 1;
			break;
		}
		break;
	case HUB_TRACKER:
		s_hubUI.physical = s_hubUI.pads[i];
		s_hubUI.parent = HUB_TRACKER;
		HubPage_Open(APHub_LaunchesEnabled() ? HUB_ACTIONS : HUB_CHECKS, 0);
		break;
	case HUB_ACTIONS:
		if (s_hubUI.atPad)
		{
			struct APHubRow row;
			if (HubPage_Activity(i, &row) && row.launch)
			{
				s_hubUI.action = (s16)i;
				s_hubUI.acceptedMode = row.mode;
				s_hubUI.accepted = true;
				HubPage_Resume(menu);
			}
			break;
		}
		if (APHub_Launch(s_hubUI.hub, s_hubUI.physical, i)) { HubPage_Resume(menu); }
		break;
	case HUB_ROSTER:
	case HUB_ITEMS:
	case HUB_GOALS:
	case HUB_WUMPA:
	case HUB_REMAINING:
	case HUB_HINTS:
	case HUB_LETTERS:
	case HUB_RELICS:
	case HUB_RIVALS:
	case HUB_HITS:
	case HUB_SHARED:
	case HUB_WEAPONS: break;
	case HUB_CHECKS:
		if (HubPage_Local(i) < 0)
		{
			s_hubUI.check = i;
			HubPage_Open(i == s_hubUI.hitShortcut ? HUB_HITS : HUB_SHARED, 0);
		}
		else { HubPage_Back(menu); }
		break;
	case HUB_REPORT:
		HubPage_Open(HUB_REPORT_SEND, 0);
		s_hubUI.route = i;
		break;
	case HUB_REPORT_SEND: break; // Square sends, so a double press cannot
	case HUB_TRAVEL:
		if (APHub_Travel(s_travelHub[i])) { HubPage_Resume(menu); }
		break;
	case HUB_RACER:
		if (s_hubUI.picker.count) { i = s_hubUI.picker.ids[i]; }
		if (ArchipelagoKart_LookCount(i) > 1)
		{
			s_hubUI.lookParent = (s16)i;
			HubPage_Open(HUB_LOOKS, ArchipelagoKart_LookIndex(i));
			break;
		}
		if (APHub_Select(i)) { HubPage_Resume(menu); }
		else { s_hubUI.message = "WAIT FOR THE HUB AND CONNECTION"; }
		break;
	case HUB_LOOKS:
		if (APHub_SelectLook(s_hubUI.lookParent, i)) { HubPage_Resume(menu); }
		else { s_hubUI.message = "SKIN UNAVAILABLE OR HUB BUSY"; }
		break;
	case HUB_SETUP: break;
	case HUB_SHOP:
		if (ArchipelagoShop_Status() == ARCHIPELAGO_SHOP_READY && !ArchipelagoShop_Buying() &&
		    ArchipelagoShop_Row(ArchipelagoShop_CurrentHub(), i, &s_hubUI.offer) &&
		    s_hubUI.offer.state == ARCHIPELAGO_SHOP_ROW_FOR_SALE)
		{
			s_hubUI.message = ArchipelagoShop_Buy(&s_hubUI.offer) == ARCHIPELAGO_SHOP_BUY_SENT
			                  ? NULL : "PURCHASE UNAVAILABLE   CHECK PRICE AND BALANCE";
		}
		break;
	}
}

static void HubPage_Row(const void *context, int i, int y, bool selected, u32 *ot)
{
	(void)context;
	const char *label = "";
	char text[640], value[96] = "", title[600] = "";
	bool enabled = true, done = false;
	int tone = -1; // a check colour, or the page's own
	enum APHubCheckState state;
	struct APHubRow row;
	struct ArchipelagoShopRow offer;
	int hub = s_hubUI.hub;
	switch (s_hubUI.page)
	{
	case HUB_ROOT:
	{
		static const char *const options[] = {"RESUME", "TRACKER", "TRAVEL", "SELECT RACER", "KART SETUP", "WUMPA SHOP", "SAVE", "OPTIONS", "QUIT"};
		label = options[i];
		if (i == HUB_RESUME)
		{
			const int port = ArchipelagoSolo_Port();
			if (port) { snprintf(value, sizeof(value), "PORT %d", port); }
		}
		if (i == HUB_OPEN_RACER) { snprintf(value, sizeof(value), "%s", ArchipelagoKart_RacerName(ArchipelagoKart_Racer())); }
		if (i == HUB_OPEN_SHOP)
		{
			long long balance, lifetime;
			// A locked shop still offers directions. Confirm must reach the
			// guarded handler even when Save Anywhere is off.
			enabled = ArchipelagoShop_Count(ArchipelagoShop_CurrentHub()) > 0;
			if (ArchipelagoShop_Status() == ARCHIPELAGO_SHOP_ABSENT) { strcpy(value, "OFF"); }
			else if (ArchipelagoShop_Status() == ARCHIPELAGO_SHOP_REFUSED) { strcpy(value, "UNAVAILABLE"); }
			else if (!HubPage_ShopAllowed()) { strcpy(value, "SAVE POINT"); }
			else if (ArchipelagoShop_Wallet(&balance, &lifetime)) { snprintf(value, sizeof(value), "%lld WUMPA", balance); }
			else { strcpy(value, "SYNCING"); }
		}
		if (i == HUB_SAVE) { snprintf(value, sizeof(value), "AP SLOT %d", sdata->advProfileIndex + 1); }

		break;
	}
	case HUB_LETTERS:
	case HUB_RELICS:
	case HUB_RIVALS:
		if (!APHub_GuideRow(&s_hubUI.guide, i, title, sizeof(title), value, sizeof(value), NULL, 0)) { return; }
		label = title;
		done = s_hubUI.page == HUB_RIVALS && !strcmp(value, "JOINED");
		break;
	case HUB_WEAPONS:
	case HUB_SHARED:
	case HUB_ITEMS:
		if ((s_hubUI.page == HUB_ITEMS ? APHub_ItemRow : APHub_WeaponRow)(i, title, sizeof(title), value, sizeof(value), &state) <= i) { return; }
		label = title;
		done = state == AP_CHECK_DONE;
		if (!done && state != AP_CHECK_ABSENT) { tone = s_checkColors[state]; }
		break;
	case HUB_GOALS:
	case HUB_WUMPA:
	case HUB_REMAINING:
		if (APHub_Summary(s_hubUI.page - HUB_GOALS, i, title, sizeof(title), value, sizeof(value)) <= i) { return; }
		label = title;
		if (s_hubUI.page == HUB_WUMPA)
		{
			char route[8];
			APHub_Route(AP_ROUTES_WUMPA, i, 0, route, sizeof(route), &state);
			if (state != AP_CHECK_ABSENT)
			{
				strcpy(value, s_checkWords[state]);
				tone = s_checkColors[state];
			}
		}
		break;
	case HUB_HINTS:
		if (!APHub_Hint(i, title, sizeof(title), &done)) { return; }
		label = title;
		strcpy(value, done ? "FOUND" : "OPEN");
		if (!done)
		{
			char route[8];
			APHub_Route(AP_ROUTES_HINTS, i, 0, route, sizeof(route), &state);
			if (state < AP_CHECK_DONE)
			{
				strcpy(value, s_checkWords[state]);
				tone = s_checkColors[state];
			}
		}
		break;
	case HUB_TRACKER:
		if (!APHub_Row(hub, s_hubUI.pads[i], 0, &row)) { return; }
		label = row.title;
		done = row.remaining == row.sharedLeft;
		snprintf(value, sizeof(value), "%d/%d LEFT", row.remaining - row.sharedLeft, row.total - row.shared);
		break;
	case HUB_ACTIONS:
		if (!HubPage_Activity(i, &row)) { return; }
		label = row.activity;
		enabled = row.launch;
		done = row.complete;
		strcpy(value, enabled ? (done ? "REPLAY" : "START") : row.supported ? "LOCKED" : "UNAVAILABLE");
		break;
	case HUB_HITS:
	case HUB_CHECKS:
	{
		const int index = HubPage_Local(i);
		if (index < 0)
		{
			if (s_hubUI.page == HUB_HITS) { return; }
			const bool hits = i == s_hubUI.hitShortcut;
			label = hits ? "SHARED HIT CHECKS" : "SHARED WEAPON CHECKS";
			const int left = hits ? s_hubUI.hitsLeft : s_hubUI.weaponsLeft;
			snprintf(value, sizeof(value), "%d/%d LEFT", left, hits ? s_hubUI.hits : s_hubUI.weapons);
			done = !left;
			break;
		}
		label = s_hubUI.page == HUB_HITS ? APHub_HitLabel(hub, s_hubUI.physical, index) :
		                                  APHub_CheckLabel(hub, s_hubUI.physical, index, &done);
		state = APHub_CheckState(hub, s_hubUI.physical, index);
		strcpy(value, s_checkWords[state]);
		tone = s_checkColors[state];
		break;
	}
	case HUB_REPORT: label = s_reportReasons[i]; break;
	case HUB_REPORT_SEND: return;
	case HUB_TRAVEL:
	{
		char price[32];
		int target = s_travelHub[i];
		label = s_hubNames[target];
		enabled = APHub_CanTravel(target, price, sizeof(price));
		if (!enabled) { snprintf(value, sizeof(value), "%s", price); }
		else if (GAME_TRACKER->levelID == GEM_STONE_VALLEY + target) { strcpy(value, "HERE"); }
		break;
	}
	case HUB_ROSTER:
	case HUB_RACER: return;
	case HUB_LOOKS:
		label = ArchipelagoKart_Look(s_hubUI.lookParent, i, NULL);
		enabled = label != NULL;
		done = enabled && ArchipelagoKart_LookIndex(s_hubUI.lookParent) == i;
		if (done) { strcpy(value, "SELECTED"); }
		else if (!i) { strcpy(value, "DEFAULT"); }
		break;
	case HUB_SETUP:
	{
		if (i == 3)
		{
			label = "BOOST";
			strcpy(value, ArchipelagoKart_BoostName(ArchipelagoKart_Boost(0)));
			break;
		}
		if (i == 4)
		{
			label = "SLIDE TURBOS";
			int limit = ArchipelagoKart_SlideTurbo(0);
			if (limit < 0) { strcpy(value, "UNAVAILABLE"); }
			else { snprintf(value, sizeof(value), "%d", limit); }
			break;
		}
		static const char *const names[] = {"SPEED", "ACCELERATION", "TURNING"};
		static const char *const ranks[] = {"VERY LOW", "LOW", "MEDIUM", "HIGH", "VERY HIGH"};
		int rank = ArchipelagoKart_Stat(i, 0);
		label = names[i];
		strcpy(value, rank >= 0 && rank < 5 ? ranks[rank] : "UNAVAILABLE");
		break;
	}
	case HUB_SHOP:
		if (!ArchipelagoShop_Row(ArchipelagoShop_CurrentHub(), i, &offer)) { return; }
		label = offer.text;
		enabled = ArchipelagoShop_Status() == ARCHIPELAGO_SHOP_READY && !ArchipelagoShop_Buying() &&
		          offer.state == ARCHIPELAGO_SHOP_ROW_FOR_SALE;
		done = offer.state == ARCHIPELAGO_SHOP_ROW_SOLD;
		if (done) { strcpy(value, "SOLD"); }
		else if (offer.state == ARCHIPELAGO_SHOP_ROW_PENDING) { strcpy(value, "PENDING"); }
		else if (offer.state == ARCHIPELAGO_SHOP_ROW_LOCKED) { snprintf(value, sizeof(value), "BANK %d", offer.unlock); }
		else { snprintf(value, sizeof(value), "%d WUMPA", offer.price); }
		break;
	}
	// Kart tiers such as "SUPER PAD FIRE" are long, and a track has a state for
	// each of its three letters. Gates can ask for "10 PURPLE TOKENS", and a room
	// can have over 1000 checks. A cut value never scrolls into view.
	const bool wide = s_hubUI.page == HUB_LETTERS || s_hubUI.page == HUB_TRAVEL || s_hubUI.page == HUB_GOALS ||
	                  s_hubUI.page == HUB_WUMPA || s_hubUI.page == HUB_REMAINING;
	const int room = wide ? 264 : s_hubUI.page == HUB_ITEMS || s_hubUI.page == HUB_SETUP || s_hubUI.page == HUB_RELICS ? 190 : 156;
	ContentText_Trim(value, room, FONT_SMALL);
	int width = FULLSCREEN_MENU_VALUE_X - FULLSCREEN_MENU_LABEL_X - 12 - DecalFont_GetLineWidth(value, FONT_SMALL);
	if (selected)
	{
		ContentText_Copy(text, sizeof(text), label ? label : "");
		ContentText_Scroll(text, width, FONT_SMALL, sdata->frameCounter - s_hubUI.since);
	}
	else { ContentText_Fit(text, sizeof(text), label, width, FONT_SMALL); }
	if (s_hubUI.page == HUB_SHOP && enabled && offer.known)
	{
		// Respect the shop's trap disguise. Never inspect raw scout flags here.
		static const int colors[] = {
			[AP_ITEM_CLASS_PROGRESSION] = N_GIN_PURPLE, [AP_ITEM_CLASS_USEFUL] = CRASH_BLUE,
			[AP_ITEM_CLASS_TRAP] = CORTEX_RED, [AP_ITEM_CLASS_FILLER] = POLAR_CYAN,
		};
		if (selected) { s_selectedRowDisabled = false; }
		DecalFont_DrawLineOT(text, FULLSCREEN_MENU_LABEL_X, y, FONT_SMALL, colors[AP_ItemFlagsClass(offer.flags)], ot);
	}
	else { FullScreenMenu_DrawRowLabelEnabled(text, enabled, y, ot); }
	FullScreenMenu_DrawValueTextColored(value, y, tone >= 0 ? tone : done ? (s_hubUI.page == HUB_ACTIONS ? GRAY : LIGHT_GREEN) : enabled ? WHITE : GRAY, ot);
}

static int HubPage_NodeColor(int node)
{
	switch (node)
	{
	case AP_TRACKER_NODE_IN: return LIGHT_GREEN;
	case AP_TRACKER_NODE_PARTIAL: return ORANGE;
	case AP_TRACKER_NODE_OUT: return CORTEX_RED;
	case AP_TRACKER_NODE_UNKNOWN: return CRASH_BLUE;
	default: return GRAY;
	}
}

// The words of the map colours, each in its own colour.
static void HubPage_Legend(int y, u32 *ot)
{
	static const struct { const char *text; int color; } words[] = {
		{"IN LOGIC", LIGHT_GREEN}, {"PARTLY", ORANGE}, {"OUT", CORTEX_RED}, {"UNKNOWN", CRASH_BLUE}, {"DONE", GRAY},
	};
	enum { GAP = 14 };
	const bool partial = ArchipelagoSession_Options().partialPads;
	int width = -GAP;
	for (int i = 0; i < (int)len(words); ++i)
	{
		if (i != 1 || partial) { width += DecalFont_GetLineWidth((char *)words[i].text, FONT_SMALL) + GAP; }
	}
	for (int i = 0, x = 256 - width / 2; i < (int)len(words); ++i)
	{
		if (i == 1 && !partial) { continue; }
		DecalFont_DrawLineOT((char *)words[i].text, x, y, FONT_SMALL, words[i].color, ot);
		x += DecalFont_GetLineWidth((char *)words[i].text, FONT_SMALL) + GAP;
	}
}

// Keep the physical entrance visible alongside its shuffled destination.
// The two bottom lines still work when the retail disc map cannot be read.
static void HubPage_Tracker(const char *title, int count, u32 *ot)
{
	const int hub = s_hubUI.hub, cursor = s_hubUI.cursor;
	const int end = FullScreenMenu_VisibleEnd(&s_hubUI.scroll, count);
	FullScreenMenu_BeginRowDraw(cursor);
	struct APHubRow row;
	char label[200], value[96], detail[384];
	if (APHub_Row(hub, s_hubUI.pads[cursor], 0, &row))
	{
		snprintf(detail, sizeof(detail), "%s   %s   %s", APHub_Where(row.physical),
		         *row.reason ? row.reason : row.activity, row.rewards);
		ContentText_Copy(label, sizeof(label), detail);
		ContentText_Scroll(label, 426, FONT_SMALL, sdata->frameCounter - s_hubUI.since);
		DecalFont_DrawLineOT(label, 256, 169, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
	}
	HubPage_Legend(184, ot);
	const bool mapped = APHubMap_Draw(hub, s_hubUI.pads, count, cursor, ot);
	const int left = mapped ? 209 : FULLSCREEN_MENU_LABEL_X;
	for (int i = s_hubUI.scroll.offset; i < end; i++)
	{
		if (!APHub_Row(hub, s_hubUI.pads[i], 0, &row)) { continue; }
		int y = 55 + 15 * (i - s_hubUI.scroll.offset);
		bool selected = i == cursor;
		if (!row.total && row.physical == AP_HUB_GARAGE && !hub) { strcpy(value, "OFF"); }
		else if (!row.remaining && row.total) { strcpy(value, "DONE"); }
		else if (*row.reason && !row.launch && APHub_LaunchesEnabled()) { strcpy(value, "LOCK"); }
		else if (row.sharedLeft && row.remaining == row.sharedLeft) { strcpy(value, "SHARED"); }
		else { snprintf(value, sizeof(value), "%d/%d", row.total - row.shared - (row.remaining - row.sharedLeft), row.total - row.shared); }
		int width = FULLSCREEN_MENU_VALUE_X - left - 12 - DecalFont_GetLineWidth(value, FONT_SMALL);
		ContentText_Copy(label, sizeof(label), row.title);
		if (selected) { ContentText_Scroll(label, width, FONT_SMALL, sdata->frameCounter - s_hubUI.since); }
		else { ContentText_Trim(label, width, FONT_SMALL); }
		DecalFont_DrawLineOT(label, left, y, FONT_SMALL, selected ? WHITE : ORANGE, ot);
		FullScreenMenu_DrawValueTextColored(value, y, HubPage_NodeColor(row.node), ot);
		if (selected)
		{
			RECT box = {left - 5, y - 2, FULLSCREEN_MENU_VALUE_X - left + 10, 12};
			CTR_Box_DrawClearBox(&box, &sdata->menuRowHighlight_Normal, TRANS_50_DECAL, ot, &GAME_TRACKER->backBuffer->primMem);
		}
	}
	FullScreenMenu_DrawTitle(title, 11, 0, ot);
	FullScreenMenu_DrawFrame(11);
}

// Everything one report sends, said before it is sent.
static void HubPage_Report(const char *title, u32 *ot)
{
	static const char *const lines[] = {
		"SEND ONE PRIVATE REPORT TO AP-PIE FOR REVIEW?", "",
		"IT HAS THIS PICKUP, YOUR REASON, THE RULES,", "YOUR RACER AND YOUR UPGRADES.",
		"NO NAME AND NO SEED. A RANDOM ID LINKS THE", "REPORTS OF THIS GAME. OPTIONS CAN RESET IT.",
		"AP-PIE KEEPS IT FOR UP TO 30 DAYS.",
	};
	bool done;
	char check[160];
	enum { ROWS = 11 };
	FullScreenMenu_BeginRowDraw(-1);
	const char *label = APHub_ReportLabel(s_hubUI.hub, s_hubUI.physical, s_hubUI.focusCheck, &done);
	ContentText_Copy(check, sizeof(check), label ? label : "");
	ContentText_Scroll(check, 426, FONT_SMALL, sdata->frameCounter - s_hubUI.opened);
	DecalFont_DrawLineOT(check, 256, 60, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
	DecalFont_DrawLineOT((char *)s_reportReasons[s_hubUI.route], 256, 74, FONT_SMALL, JUSTIFY_CENTER | LIGHT_GREEN, ot);
	for (int i = 0; i < (int)len(lines); ++i)
	{
		DecalFont_DrawLineOT((char *)lines[i], 256, 96 + 13 * i, FONT_SMALL, JUSTIFY_CENTER | (i ? WHITE : ORANGE), ot);
	}
	FullScreenMenu_DrawTitle(title, ROWS, 0, ot);
	FullScreenMenu_DrawFrame(ROWS);
}

// The drive-on selector uses the classic AP race menu. The surrounding
// callback keeps Square available for Checks instead of treating it as Back.
static void HubPage_DrawPad(int count, u32 *ot)
{
	static const s16 labels[AP_RS_COUNT] = {LNG_TROPHY_RACE, LNG_CTR_CHALLENGE_TITLE, LNG_RELIC_RACE};
	static struct MenuRow rows[AP_RS_COUNT + 1];
	static struct RectMenu menu = {
		.stringIndexTitle = LNG_CHOOSE_RACE_TYPE,
		.posX_curr = 0x100, .posY_curr = 0x6c,
		.state = RECTMENU_STATE_CENTERED, .rows = rows, .drawStyle = FULLSCREEN_MENU_DRAW_STYLE_FLAT,
	};
	if (count <= 0 || count > AP_RS_COUNT || (unsigned)s_hubUI.cursor >= (unsigned)count) { return; }
	struct APHubRow current = {0};
	for (int i = 0; i < count; ++i)
	{
		struct APHubRow row;
		if (!HubPage_Activity(i, &row) || (unsigned)row.mode >= AP_RS_COUNT) { return; }
		if (i == s_hubUI.cursor) { current = row; }
		// This menu is drawn only. The grey tint never gates input. Choice
		// and warp both recheck the actual AP row, including cleared races.
		rows[i].stringIndex = (s16)(labels[row.mode] | ((row.complete || !row.launch) ? MENU_ROW_LOCKED : 0));
	}
	rows[count].stringIndex = RECTMENU_STRING_NONE;
	menu.rowSelected = s_hubUI.cursor;
	s16 width = 0;
	RECTMENU_GetWidth(&menu, &width, 0);
	RECTMENU_DrawSelf(&menu, 0, 0, width);

	char *hint = !current.launch ? AP_HUB_PROMPT_CHECKS :
	             current.complete ? "* REPLAY  [ CHECKS  ^ BACK" : "* START  [ CHECKS  ^ BACK";
	const int w = DecalFont_GetLineWidth(hint, FONT_SMALL) + 12;
	const int y = menu.posY_curr + menu.height / 2 + 11;
	RECT box = {menu.posX_curr - w / 2, y - 2, w, data.font_charPixHeight[FONT_SMALL] + 4};
	DecalFont_DrawLineOT(hint, menu.posX_curr, y, FONT_SMALL, JUSTIFY_CENTER | ORANGE, ot);
	RECTMENU_DrawInnerRect(&box, menu.drawStyle, ot);
	if (*current.rewards)
	{
		char summary[96];
		snprintf(summary, sizeof(summary), "%s   %s", current.activity, current.rewards);
		ContentText_Scroll(summary, 426, FONT_SMALL, sdata->frameCounter - s_hubUI.since);
		box.w = DecalFont_GetLineWidth(summary, FONT_SMALL) + 12;
		box.x = menu.posX_curr - box.w / 2;
		box.y += box.h + 2;
		DecalFont_DrawLineOT(summary, menu.posX_curr, box.y + 2, FONT_SMALL, JUSTIFY_CENTER | WHITE, ot);
		RECTMENU_DrawInnerRect(&box, menu.drawStyle, ot);
	}
}

// A detail longer than the prompt line moves past its controls instead of being cut.
static void HubPage_ScrollDetail(char *line, const char *controls)
{
	ContentText_Scroll(line, AP_HUB_PROMPT_WIDTH - DecalFont_GetLineWidth((char *)controls, FONT_SMALL) - DecalFont_GetLineWidth("  ", FONT_SMALL),
	                   FONT_SMALL, sdata->frameCounter - s_hubUI.since);
}

// Route and tab controls can consume the whole prompt. Such a detail gets its
// own scrolling line above them, as for the shop balance.
static void HubPage_ScrollLine(char *line)
{
	for (char *c = line; *c; ++c) { if (*c == '~') { *c = '?'; } }
	ContentText_Scroll(line, AP_HUB_PROMPT_WIDTH, FONT_SMALL, sdata->frameCounter - s_hubUI.since);
}

static int HubPage_Tab(void)
{
	if (s_hubUI.page == HUB_TRACKER)
	{
		for (int i = 0; i < (int)len(s_travelHub); ++i)
		{
			if (s_travelHub[i] == s_hubUI.hub) { return i; }
		}
	}
	for (int i = 0; i < (int)len(s_trackerTabs); ++i)
	{
		if (s_trackerTabs[i] == s_hubUI.page) { return i + 5; }
	}
	return 0;
}

static int HubPage_Routes(void)
{
	if (s_hubUI.page == HUB_HINTS) { return AP_ROUTES_HINTS; }
	if (s_hubUI.page == HUB_WUMPA) { return AP_ROUTES_WUMPA; }
	if (s_hubUI.page == HUB_WEAPONS || s_hubUI.page == HUB_SHARED) { return AP_ROUTES_WEAPONS; }
	return -1;
}

static int HubPage_Route(int route, char *line, int size)
{
	if (s_hubUI.page == HUB_CHECKS)
	{
		return APHub_CheckRoute(s_hubUI.hub, s_hubUI.physical, HubPage_Local(s_hubUI.cursor), route, line, size);
	}
	if (s_hubUI.page == HUB_HITS)
	{
		return APHub_HitRoute(s_hubUI.hub, s_hubUI.physical, HubPage_Local(s_hubUI.cursor), route, line, size);
	}
	enum APHubCheckState state;
	return APHub_Route(HubPage_Routes(), s_hubUI.cursor, route, line, size, &state);
}

static void HubPage_TabHeader(u32 *ot)
{
	const int tab = HubPage_Tab();
	const bool live = APHub_Live();
	char line[160], status[96] = "", bank[48];
	if (!live)
	{
		ArchipelagoSession_HubStatus(status, sizeof(status), bank, sizeof(bank));
		if (!strncmp(status, "AP ", 3) && status[3] >= '0' && status[3] <= '9') { strcpy(status, "AP SYNCING"); }
	}
	const char *hint = s_hubUI.page == HUB_RELICS ? "+ DONE   ? OPEN   - OFF" :
	                   s_hubUI.page == HUB_LETTERS ? "WAIT ITEM   GET READY   OK DONE" :
	                   s_hubUI.page == HUB_WEAPONS ? "SHARED ACROSS TRACKS" :
	                   tab == 0 ? "L1 REMAINING   R1 VALLEY" :
	                   tab == 4 ? "L1 GLACIER   R1 LETTERS" :
	                   tab < 5 ? "5 HUBS   LETTERS   RELICS   MORE" :
	                   s_hubUI.page == HUB_REMAINING ? "L1 GOALS   R1 BEACH" : "";
	// Keep the tab and online indicator fixed while a long key scrolls.
	// A reconnect message can take the whole line, so scroll it with the key.
	char detail[144];
	snprintf(line, sizeof(line), "%d/%d   %s", tab + 1, HUB_TAB_COUNT, live ? "AP ONLINE   " : "");
	snprintf(detail, sizeof(detail), "%s%s%s", status, *status && *hint ? "   " : "", hint);
	ContentText_Scroll(detail, 426 - DecalFont_GetLineWidth(line, FONT_SMALL), FONT_SMALL, sdata->frameCounter - s_hubUI.opened);
	strncat(line, detail, sizeof(line) - strlen(line) - 1);
	DecalFont_DrawLineOT(line, 256, 4, FONT_SMALL, JUSTIFY_CENTER | (live ? WHITE : ORANGE), ot);
}

// A check that more than one race can pay. The line at the bottom already has
// the reason and the report button, so the ways to it go above the title.
static void HubPage_CheckRoutes(u32 *ot)
{
	char route[160], line[200];
	const int routes = HubPage_Route(s_hubUI.route, route, sizeof(route));
	if (routes < 2) { return; }
	const char *controls = "LEFT/RIGHT ROUTE ";
	snprintf(line, sizeof(line), "%d/%d  %s", s_hubUI.route % routes + 1, routes, route);
	const int width = DecalFont_GetLineWidth((char *)controls, FONT_SMALL);
	ContentText_Scroll(line, 426 - width, FONT_SMALL, sdata->frameCounter - s_hubUI.since);
	const int left = 256 - (width + DecalFont_GetLineWidth(line, FONT_SMALL)) / 2;
	DecalFont_DrawLineOT((char *)controls, left, 4, FONT_SMALL, ORANGE, ot);
	DecalFont_DrawLineOT(line, left + width, 4, FONT_SMALL, WHITE, ot);
}

static void HubPage_SetupDetail(int i, char *line, int size)
{
	static const char *const ranks[] = {"VERY LOW", "LOW", "MEDIUM", "HIGH", "VERY HIGH"};
	const char *earned = NULL;
	char name[64], text[64];
	bool perRacer, held;
	if (i == 4)
	{
		if (ArchipelagoKart_TreeRow(0, name, sizeof(name), text, sizeof(text), &held)) { earned = text; }
		if (!ArchipelagoKart_Boost(0)) { snprintf(line, size, "ENABLE BOOST FIRST"); return; }
	}
	else
	{
		const int rank = ArchipelagoKart_Received(i == 3 ? -1 : i, &perRacer);
		if (rank >= 0) { earned = i == 3 ? ArchipelagoKart_BoostName(rank) : ranks[rank < 4 ? rank : 4]; }
	}
	const char *when = s_hubUI.racePause ? "ON RESUME" : "NEXT LOAD";
	if (earned) { snprintf(line, size, "EARNED %s   %s", earned, when); }
	else { snprintf(line, size, "APPLIES %s", when); }
}

// The page name with the whole racer beside it. A long pair is drawn smaller to
// stay in its frame. Only a room's own long name then still has to scroll.
static void HubPage_SetupTitle(int count, u32 *ot)
{
	enum { TITLE_WIDTH = 424 };
	const int smallest = FP(0.75);
	static const char prefix[] = "KART SETUP   ";
	char name[96], line[sizeof(prefix) + sizeof(name)];
	const char *racer = ArchipelagoKart_RacerName(ArchipelagoKart_Racer());
	ContentText_Copy(name, sizeof(name), racer ? racer : "");
	const int before = DecalFont_GetLineWidth((char *)prefix, FONT_BIG);
	const int width = before + DecalFont_GetLineWidth(name, FONT_BIG);
	int scale = width > TITLE_WIDTH ? TITLE_WIDTH * FP(1) / width : FP(1);
	if (scale < smallest)
	{
		scale = smallest;
		ContentText_Scroll(name, TITLE_WIDTH * FP(1) / smallest - before, FONT_BIG, sdata->frameCounter - s_hubUI.opened);
	}
	snprintf(line, sizeof(line), "%s%s", prefix, name);
	const int y = FullScreenMenu_TitleY(FullScreenMenu_ScrollRows(&s_hubUI.scroll, count)) +
	              data.font_charPixHeight[FONT_BIG] * (FP(1) - scale) / FP(2);
	DecalFont_DrawLineScaledOT(line, FULLSCREEN_MENU_TITLE_X, y, FONT_BIG, JUSTIFY_CENTER | ORANGE, scale, ot);
}

static void HubPage_Draw(int count)
{
	static const char *const titles[] = {"ARCHIPELAGO", "TRACKER", "ACTIVITIES", "CHECKS", "TRAVEL", "SELECT RACER", "KART SETUP", "WUMPA SHOP",
		"SELECT SKIN", "WHAT SEEMS WRONG?", "REPORT WRONG LOGIC", "SHARED WEAPON CHECKS", "SHARED HIT CHECKS", "ITEMS OWNED", "RACERS", "HINTS", "GOALS", "WUMPA AND SHOPS", "REMAINING CHECKS",
		"WEAPON CHECKS", "LETTERS", "RELIC RACES", "RIVALS"};
	const char *heading = titles[s_hubUI.page];
	const char *footer = NULL;
	const char *controls = AP_HUB_PROMPT_SELECT;
	bool ownLine = false;
	char line[240] = "", title[180], teamTitle[64];
	struct APHubRow row;
	u32 *ot = GAME_TRACKER->backBuffer->otMem.uiOT;
	if (s_hubUI.atPad && s_hubUI.page == HUB_ACTIONS && count > 0)
	{
		HubPage_DrawPad(count, ot);
		return;
	}
	if (s_hubUI.page == HUB_TRACKER)
	{
		heading = s_hubNames[s_hubUI.hub];
		controls = APHub_LaunchesEnabled() ? AP_HUB_PROMPT_TRACKER : AP_HUB_PROMPT_INSPECT;
	}
	else if (s_hubUI.page == HUB_ROOT) { controls = AP_HUB_PROMPT_ROOT; }
	else if (s_hubUI.page == HUB_LOOKS) { footer = ArchipelagoKart_RacerName(s_hubUI.lookParent); }
	else if (s_hubUI.page == HUB_REPORT_SEND) { controls = "[ SEND ONCE   ^ BACK"; }
	else if (s_hubUI.page >= HUB_SHARED)
	{
		const bool shared = s_hubUI.page == HUB_SHARED || s_hubUI.page == HUB_HITS;
		controls = shared ? AP_HUB_PROMPT_BACK : AP_HUB_PROMPT_TABS;
		if (s_hubUI.page == HUB_HITS && count > 0) { s_hubUI.focusCheck = HubPage_Local(s_hubUI.cursor); }
		if (s_hubUI.page == HUB_LETTERS || s_hubUI.page == HUB_RELICS || s_hubUI.page == HUB_RIVALS)
		{
			if (s_hubUI.page == HUB_LETTERS)
			{
				heading = s_hubUI.readyOnly ? "READY TO REVISIT" : "LETTERS";
				controls = s_hubUI.readyOnly ? "[ ALL  L1/R1 TAB  ^ BACK" : "[ READY  L1/R1 TAB  ^ BACK";
			}
			if (s_hubUI.page == HUB_RIVALS)
			{
				snprintf(teamTitle, sizeof(teamTitle), "RIVALS   %d/%d JOINED", count ? s_hubUI.guide.joined : 0, count);
				heading = teamTitle;
			}
			if (count && APHub_GuideRow(&s_hubUI.guide, s_hubUI.cursor, NULL, 0, NULL, 0, line, sizeof(line)))
			{
				HubPage_ScrollLine(line);
				ownLine = true;
				footer = line;
			}
		}
		if ((s_hubUI.page == HUB_HITS || HubPage_Routes() >= 0) && count > 0)
		{
			char route[160];
			const int routes = HubPage_Route(s_hubUI.route, route, sizeof(route));
			if (routes > 1) { snprintf(line, sizeof(line), "%d/%d  %s", s_hubUI.route % routes + 1, routes, route); }
			else { snprintf(line, sizeof(line), "%s", route); }
			if (routes)
			{
				if (routes > 1) { controls = shared ? "LEFT/RIGHT ROUTE  ^ BACK" : "L/R ROUTE  L1/R1 TAB  ^ BACK"; }
				HubPage_ScrollLine(line);
				ownLine = true;
				footer = line;
			}
		}
		if (s_hubUI.page == HUB_GOALS && s_hubUI.cursor >= 7)
		{
			footer = "CHECKS DO NOT COUNT AS WINS";
			ownLine = true;
		}
	}
	else if (s_hubUI.page == HUB_ACTIONS && HubPage_Activity(s_hubUI.cursor, &row))
	{
		heading = row.title;
		controls = *row.reason ? AP_HUB_PROMPT_CHECKS : row.complete ? AP_HUB_PROMPT_REPLAY : AP_HUB_PROMPT_START;
		snprintf(line, sizeof(line), "%s%s%s", row.reason, *row.rewards && *row.reason ? "  " : "",
		         *row.rewards ? row.rewards : *row.reason ? "" : APHub_Where(s_hubUI.physical));
		HubPage_ScrollDetail(line, controls);
		footer = line;
	}
	else if (s_hubUI.page == HUB_CHECKS)
	{
		const char *track = count ? APHub_CheckTrack(s_hubUI.physical) : NULL;
		if (track && *track)
		{
			snprintf(row.title, sizeof(row.title), "CHECKS   %s", track);
			heading = row.title;
		}
		controls = s_hubUI.reportable ? AP_HUB_PROMPT_REPORT : AP_HUB_PROMPT_BACK;
		const int index = HubPage_Local(s_hubUI.cursor);
		if (count) { s_hubUI.focusCheck = index; }
		if (count && index < 0)
		{
			controls = "* OPEN  ^ BACK";
			strcpy(line, "ONCE ACROSS ALL TRACKS");
		}
		else { APHub_CheckReason(s_hubUI.hub, s_hubUI.physical, index, line, sizeof(line)); }
		HubPage_ScrollDetail(line, controls);
		footer = *line ? line : APHub_Where(s_hubUI.physical);
	}
	else if (s_hubUI.page == HUB_SETUP)
	{
		heading = "KART SETUP   CURRENT";
		if (s_hubUI.racePause)
		{
			HubPage_SetupTitle(count, ot);
			heading = "";
		}
		if (s_hubUI.cursor < 3 && ArchipelagoKart_Rule() == AP_KART_FIXED) { controls = "FIXED BY ROOM   ^ BACK"; }
		else
		{
			controls = AP_HUB_PROMPT_SETUP;
			HubPage_SetupDetail(s_hubUI.cursor, line, sizeof(line));
			HubPage_ScrollDetail(line, controls);
			footer = line;
		}
	}
	else if (s_hubUI.page == HUB_SHOP)
	{
		controls = "* BUY  ^ BACK";
		long long balance, lifetime, code;
		enum ArchipelagoShopOutcome outcome = ArchipelagoShop_TakeOutcome(&code);
		if (outcome == ARCHIPELAGO_SHOP_OUTCOME_BOUGHT) { s_hubUI.message = "PURCHASE COMPLETE"; }
		if (outcome == ARCHIPELAGO_SHOP_OUTCOME_NOT_BOUGHT) { s_hubUI.message = "NO CHARGE"; }
		if (ArchipelagoShop_Buying()) { footer = "WAITING FOR CONFIRMATION"; }
		else if (ArchipelagoShop_Status() == ARCHIPELAGO_SHOP_OFFLINE) { footer = "OFFLINE"; }
		else if (!ArchipelagoShop_Wallet(&balance, &lifetime)) { footer = "WAITING FOR WALLET"; }
		else
		{
			snprintf(line, sizeof(line), "%lld WUMPA  %lld TOTAL", balance, lifetime);
			footer = line;
		}
	}
	if ((s_hubUI.page == HUB_RACER || s_hubUI.page == HUB_ROSTER) && count > 0)
	{
		snprintf(line, sizeof(line), "%d/%d", s_hubUI.cursor + 1, count);
		const int racer = s_hubUI.picker.count ? s_hubUI.picker.ids[s_hubUI.cursor] : s_hubUI.cursor;
		if (s_hubUI.picker.count)
		{
			snprintf(teamTitle, sizeof(teamTitle), "YOUR TEAM   %d/%d UNLOCKED", APRacer_Unlocked(&s_hubUI.picker), count);
			heading = teamTitle;
		}
		if (s_hubUI.page == HUB_RACER && ArchipelagoKart_LookCount(racer) > 1)
		{
			snprintf(line, sizeof(line), "%d/%d   CHOOSE SKIN", s_hubUI.cursor + 1, count);
		}
		footer = line;
		if (count > AP_RACER_COLUMNS * AP_RACER_VISIBLE_ROWS)
		{
			controls = s_hubUI.page == HUB_ROSTER ? "L2/R2 JUMP  L1/R1 TAB  ^ BACK" : "L2/R2 JUMP  * SELECT  ^ BACK";
		}
		if (s_hubUI.page == HUB_ROSTER)
		{
			char detail[sizeof(line)];
			APHub_RacerDetail(racer, detail, sizeof(detail));
			if (*detail)
			{
				controls = AP_HUB_PROMPT_TABS;
				strcpy(line, detail);
				HubPage_ScrollDetail(line, controls);
			}
		}
	}
	if (s_hubUI.page == HUB_TRACKER || s_hubUI.page >= HUB_ITEMS) { HubPage_TabHeader(ot); }
	if (s_hubUI.page == HUB_CHECKS && count > 0) { HubPage_CheckRoutes(ot); }
	if (s_hubUI.page == HUB_CHECKS)
	{
		ContentText_Copy(title, sizeof(title), heading);
		ContentText_Scroll(title, 424, FONT_BIG, sdata->frameCounter - s_hubUI.opened);
	}
	else { ContentText_Fit(title, sizeof(title), heading, 424, FONT_BIG); }
	if (s_hubUI.message) { footer = s_hubUI.message; controls = NULL; }
	// The balance and the lifetime total do not fit beside the buttons, nor do these details.
	if ((s_hubUI.page == HUB_SHOP || ownLine) && footer && controls) { FullScreenMenu_DrawPromptLines(controls, footer, ot); }
	else { APHub_DrawPrompt(footer, controls, ot); }
	const int style = s_frameDrawStyle;
	if (s_hubUI.page == HUB_SHOP)
	{
		s_frameDrawStyle = SELECT_PROFILE_DRAW_STYLE_GREEN;
	}
	if (!count)
	{
		const char *empty = !APHub_Live() ? "WAITING FOR AP" :
		                    s_hubUI.page == HUB_LETTERS && s_hubUI.readyOnly ? "NO LETTERS READY TO REVISIT" :
		                    s_hubUI.page != HUB_HINTS ? "NO ENTRIES" :
		                    APHub_Hints() < 0 ? "WAITING FOR HINTS" : "NO HINTS YET";
		FullScreenMenu_DrawMessage(title, empty, GAME_TRACKER, ot);
	}
	else if (s_hubUI.page == HUB_RACER || s_hubUI.page == HUB_ROSTER)
	{
		APRacer_DrawGrid(title, count, s_hubUI.cursor, s_hubUI.firstRow,
		                 s_hubUI.picker.count ? s_hubUI.picker.ids : NULL, ot);
	}
	else if (s_hubUI.page == HUB_TRACKER) { HubPage_Tracker(title, count, ot); }
	else if (s_hubUI.page == HUB_REPORT_SEND) { HubPage_Report(title, ot); }
	else { FullScreenMenu_DrawScreen(title, 0, &s_hubUI.scroll, count, s_hubUI.cursor, HubPage_Row, NULL, GAME_TRACKER, ot); }
	s_frameDrawStyle = style;
}

// Follow the selected check by its plan index when a remote item, race or
// report changes the ordering. The shared shortcuts stay at the bottom.
static void HubPage_FollowCheck(int count)
{
	if ((s_hubUI.page != HUB_CHECKS && s_hubUI.page != HUB_HITS) || count <= 0 || s_hubUI.focusCheck < 0 ||
	    HubPage_Local(s_hubUI.cursor) == s_hubUI.focusCheck) { return; }
	for (int i = 0; i < count; ++i)
	{
		if (HubPage_Local(i) == s_hubUI.focusCheck)
		{
			s_hubUI.cursor = (s16)i;
			FullScreenMenu_FollowScroll(&s_hubUI.scroll, &s_hubUI.cursor, count);
			return;
		}
	}
}

static bool RaceSetupAvailable(void)
{
	const struct GameTracker *game = GAME_TRACKER;
	return game && game->numPlyrCurrGame == 1 && game->drivers[0] &&
	       !(game->gameMode1 & (ADVENTURE_ARENA | MAIN_MENU | GAME_CUTSCENE | END_OF_RACE | LOADING)) &&
	       sdata->Loading.stage == LOAD_IDLE && APHub_Live() && ArchipelagoKart_DriverClass(0) >= 0;
}

static void MM_APHub_Update(struct RectMenu *menu)
{
	// Physical pads keep the hub running. A rejected pause can leave the
	// pause timer set, and only paused frames count it down.
	if ((menu->state & NEEDS_TO_CLOSE) || (!s_hubUI.atPad && GAME_TRACKER->cooldownfromPauseUntilUnpause)) { return; }
	struct GamepadBuffer *pad = &sdata->gGamepads->gamepad[0];
	u32 tap = (u32)pad->buttonsTapped;
	if (s_hubUI.racePause && (!RaceSetupAvailable() || FullScreenMenu_Back(tap)))
	{
		// Back and Start leave the race paused. Never forward the tap to Resume.
		RECTMENU_ClearInputAndTaps();
		sdata->ptrDesiredMenu = s_hubUI.racePause;
		s_hubUI.racePause = NULL;
		return;
	}
	if (s_hubUI.atPad && (tap & BTN_START)) { HubPage_Resume(menu); return; }
	if (s_hubUI.page == HUB_LETTERS && (tap & BTN_SQUARE))
	{
		s_hubUI.readyOnly = !s_hubUI.readyOnly;
		HubPage_Open(HUB_LETTERS, 0);
		tap = 0;
	}
	int count = HubPage_Count();
	HubPage_FollowCheck(count);
	if (FullScreenMenu_Back(tap)) { HubPage_Back(menu); goto redraw; }
	if (s_hubUI.page == HUB_ROOT && (tap & BTN_SQUARE))
	{
		s_hubUI.root = s_hubUI.cursor;
		HubPage_Open(HUB_TRACKER, s_hubUI.nodes[s_hubUI.hub]);
		goto redraw;
	}
	if ((s_hubUI.page == HUB_TRACKER || s_hubUI.page >= HUB_ITEMS) && (tap & (BTN_L1 | BTN_R1)))
	{
		const int tab = (HubPage_Tab() + (tap & BTN_L1 ? HUB_TAB_COUNT - 1 : 1)) % HUB_TAB_COUNT;
		if (tab < 5)
		{
			s_hubUI.hub = s_travelHub[tab];
			HubPage_Open(HUB_TRACKER, s_hubUI.nodes[s_hubUI.hub]);
		}
		else
		{
			const enum HubPage page = s_trackerTabs[tab - 5];
			HubPage_Open(page, page == HUB_ROSTER ? ArchipelagoKart_Racer() : 0);
		}
		goto redraw;
	}
	if (!count) { HubPage_Draw(0); return; }
	if (s_hubUI.cursor < 0 || s_hubUI.cursor >= count) { s_hubUI.cursor = 0; }
	int old = s_hubUI.cursor;
	if (s_hubUI.atPad && s_hubUI.page == HUB_ACTIONS)
	{
		// Match the original clamped Up/Down links. Replays are selectable
		// even when returning from a disabled row in the Checks list.
		const u32 move = FullScreenMenu_NavWithRepeat(tap, (u32)pad->buttonsHeldCurrFrame);
		if ((move & BTN_UP) && old > 0) { --s_hubUI.cursor; }
		else if ((move & BTN_DOWN) && old + 1 < count) { ++s_hubUI.cursor; }
		if (old != s_hubUI.cursor) { FullScreenMenu_PlayMoveSound(); }
		FullScreenMenu_BeginRowDraw(s_hubUI.cursor);
	}
	else if (s_hubUI.page == HUB_RACER || s_hubUI.page == HUB_ROSTER)
	{
		APRacer_Navigate(pad, &s_hubUI.cursor, count, &s_hubUI.firstRow, s_hubUI.picker.count != 0);
	}
	else { FullScreenMenu_NavScroll(pad, &s_hubUI.scroll, &s_hubUI.cursor, count); }
	if (s_hubUI.cursor != old) { s_hubUI.since = sdata->frameCounter; s_hubUI.message = NULL; s_hubUI.route = 0; }
	if (s_hubUI.page == HUB_TRACKER) { s_hubUI.nodes[s_hubUI.hub] = s_hubUI.cursor; }
	if (s_hubUI.page == HUB_ACTIONS) { s_hubUI.action = s_hubUI.cursor; }
	if ((s_hubUI.page == HUB_TRACKER || s_hubUI.page == HUB_ACTIONS) && (tap & BTN_SQUARE))
	{
		if (s_hubUI.page == HUB_TRACKER) { s_hubUI.physical = s_hubUI.pads[s_hubUI.cursor]; }
		s_hubUI.parent = s_hubUI.page;
		HubPage_Open(HUB_CHECKS, 0);
		goto redraw;
	}
	if (s_hubUI.page == HUB_CHECKS)
	{
		const int index = HubPage_Local(s_hubUI.cursor);
		s_hubUI.reportable = index >= 0 && APHub_ReportOpen(s_hubUI.hub, s_hubUI.physical, index);
		if (s_hubUI.reportable && (tap & BTN_SQUARE))
		{
			s_hubUI.check = s_hubUI.cursor;
			HubPage_Open(HUB_REPORT, 0);
			goto redraw;
		}
	}
	else if (s_hubUI.page == HUB_REPORT_SEND && (tap & BTN_SQUARE))
	{
		const bool sent = APHub_ReportSend(AP_REPORT_UNREACHABLE + s_hubUI.route);
		HubPage_Open(HUB_CHECKS, s_hubUI.check);
		s_hubUI.message = sent ? "REPORT QUEUED FOR AP-PIE" : "REPORT UNAVAILABLE   NOTHING QUEUED";
		goto redraw;
	}
	if ((s_hubUI.page == HUB_HITS || s_hubUI.page == HUB_CHECKS || HubPage_Routes() >= 0) && (tap & (BTN_LEFT | BTN_RIGHT)))
	{
		char route[8];
		const int routes = HubPage_Route(0, route, sizeof(route));
		if (routes > 1)
		{
			s_hubUI.route = (s_hubUI.route + (tap & BTN_LEFT ? routes - 1 : 1)) % routes;
			s_hubUI.since = sdata->frameCounter;
			FullScreenMenu_PlayMoveSound();
		}
	}
	if (s_hubUI.page == HUB_SETUP && (tap & (BTN_LEFT | BTN_RIGHT)))
	{
		int direction = tap & BTN_LEFT ? -1 : 1;
		int rank = s_hubUI.cursor == 3 ? ArchipelagoKart_Boost(direction) :
		           s_hubUI.cursor == 4 ? ArchipelagoKart_SlideTurbo(direction) : ArchipelagoKart_Stat(s_hubUI.cursor, direction);
		if (rank < 0) { OtherFX_Play(MENU_SFX_LOCKED, 1); }
		else { FullScreenMenu_PlayMoveSound(); }
	}
	if (old == s_hubUI.cursor && FullScreenMenu_Confirm(tap)) { HubPage_Choose(menu); goto redraw; }
	HubPage_Draw(count);
	return;

redraw:
	// Page transitions consume input once but still paint this frame.
	if (menu->state & NEEDS_TO_CLOSE) { return; }
	count = HubPage_Count();
	HubPage_FollowCheck(count);
	if (count > 0) { FullScreenMenu_FollowScroll(&s_hubUI.scroll, &s_hubUI.cursor, count); }
	HubPage_Draw(count);
}

// Expanded rebuilds the pause rows on each open, including optional Chaos Rules.
// Insert after Resume without touching the source rows or the active highlight.
struct RectMenu *MM_APHub_RacePause(struct RectMenu *menu)
{
	static struct MenuRow rows[CHAOS_PAUSE_ROW_CAPACITY + 1];
	if (!RaceSetupAvailable() || menu->rows == rows) { return menu; }
	int n = 0;
	while (n < CHAOS_PAUSE_ROW_CAPACITY && menu->rows[n].stringIndex != RECTMENU_STRING_NONE) { ++n; }
	if (!n || n >= CHAOS_PAUSE_ROW_CAPACITY || menu->rows[0].stringIndex != LNG_RESUME) { return menu; }
	for (int i = 0; i <= n; ++i)
	{
		const s16 label = i == 1 ? LNG_EXPANDED_AP_KART_SETUP : menu->rows[i ? i - 1 : 0].stringIndex;
		rows[i] = (struct MenuRow){label, (char)(i ? i - 1 : n), (char)(i == n ? 0 : i + 1), (char)i, (char)i};
	}
	rows[n + 1] = (struct MenuRow){.stringIndex = RECTMENU_STRING_NONE};
	menu->rows = rows;
	return menu;
}

bool MM_APHub_InKartSetup(void)
{
	return sdata->ptrActiveMenu == &s_raceSetup || sdata->ptrDesiredMenu == &s_raceSetup;
}

void MM_APHub_OpenKartSetup(struct RectMenu *parent)
{
	RECTMENU_ClearInputAndTaps();
	if (!RaceSetupAvailable()) { OtherFX_Play(MENU_SFX_LOCKED, 1); return; }
	memset(&s_hubUI, 0, sizeof(s_hubUI));
	s_hubUI.racePause = parent;
	s_raceSetup = FullScreenMenu_Create(MM_APHub_Update);
	FullScreenMenu_SetShadedFrame(false);
	HubPage_Open(HUB_SETUP, 0);
	sdata->ptrDesiredMenu = &s_raceSetup;
}

struct RectMenu *MM_APHub_Pause(void)
{
	memset(&s_hubUI, 0, sizeof(s_hubUI));
	s_hubUI.hub = GAME_TRACKER->levelID - GEM_STONE_VALLEY;
	if ((unsigned)s_hubUI.hub >= len(s_hubNames)) { s_hubUI.hub = 1; }
	s_hubPause = FullScreenMenu_Create(MM_APHub_Update);
	FullScreenMenu_SetShadedFrame(false);
	HubPage_Open(HUB_ROOT, 0);
	return &s_hubPause;
}

enum APPadDecision MM_APHub_PadReady(int physical, bool prompted)
{
	struct GameTracker *g = GAME_TRACKER;
	int hub = g->levelID - GEM_STONE_VALLEY;
	struct APHubRow row;
	if (prompted)
	{
		if (!s_hubUI.atPad || s_hubUI.hub != hub || s_hubUI.physical != physical) { return AP_PAD_RELEASE; }
		if (!(s_hubPause.state & NEEDS_TO_CLOSE)) { return AP_PAD_WAIT; }
		if (!s_hubUI.accepted) { return AP_PAD_RELEASE; }
		s_hubUI.accepted = false;
		return APHub_AtPad(hub, physical, s_hubUI.action, &row) && row.mode == s_hubUI.acceptedMode &&
		       APHub_SelectPad(hub, physical, s_hubUI.action) ? AP_PAD_COMMIT : AP_PAD_RELEASE;
	}
	if (!APHub_AtPad(hub, physical, 0, &row)) { return AP_PAD_RELEASE; }
	if (!row.choose) { return APHub_SelectPad(hub, physical, row.preferred) ? AP_PAD_COMMIT : AP_PAD_RELEASE; }
	if (g->gameMode1 & PAUSE_ALL || sdata->ptrActiveMenu || sdata->ptrDesiredMenu || sdata->AkuAkuHintState) { return AP_PAD_RELEASE; }
	struct RectMenu *menu = MM_APHub_Pause();
	s_hubUI.atPad = true;
	s_hubUI.physical = physical;
	s_hubUI.action = (s16)row.preferred;
	HubPage_Open(HUB_ACTIONS, row.preferred);
	RECTMENU_Show(menu);
	return AP_PAD_WAIT;
}

void MM_APHub_Save(void)
{
	memset(&s_hubUI, 0, sizeof(s_hubUI));
	s_hubSave = FullScreenMenu_Create(MM_APHub_Update);
	ArchipelagoShop_Opened();
	HubPage_Open(HUB_SHOP, 0);
	RECTMENU_Show(&s_hubSave);
}
