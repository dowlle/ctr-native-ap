// Part of ArchipelagoSession.c. Says in the item feed what a received item
// opened, by the rules of ap/ap_unlock_reasons_logic.h. The answers come from
// the functions the pads, garages and gates ask themselves.
#include <ap_oxide_cutscene.h>
#include <ap_oxide_encounter.h>

// The hub behind each gate, counted from Gem Stone Valley, in the bit order of ap_hub_gates.h.
static const struct { const char *name; int hub, pad; } s_openDoors[AP_UNLOCK_DOOR_COUNT] = {
	{"Gem Stone Valley", 0, -1}, {"Glacier Park", 3, -1}, {"Citadel City", 4, -1}, {"Cup Room", 0, 100},
};
static const char *const s_openGarages[AP_UNLOCK_GARAGE_COUNT] = {"Ripper Roo", "Papu Papu", "Komodo Joe", "Pinstripe", "Oxide"};

// A race that runs now does not close the other pads.
static ap_xroute_session HostOpensIdle(void)
{
	ap_xroute_session idle = s_ap.session;
	idle.active = 0;
	return idle;
}

static void HostOpensCapture(AP_UnlockWatch *now)
{
	const ap_xroute_session idle = HostOpensIdle();
	const unsigned known = s_ap.opens.valid ? s_ap.opens.watch.padOpen : 0;
	memset(now, 0, sizeof(*now));
	for (int slot = 0; slot < AP_UNLOCK_PAD_COUNT; ++slot)
	{
		const unsigned bit = 1u << slot;
		const ctr_content_pad *pad = ap_content_plan_pad(AP_UnlockSlotPad(slot));
		if (!pad || !ap_content_pad_rule_met(pad, s_ap.counts) || (pad->racer_lock >= 0 && !HostRacer(pad->racer_lock))) { continue; }
		if (ap_content_pad_hub_met(pad, s_ap.counts))
		{
			ap_xroute_pad_view view;
			// Items never close a pad again, so an open one is not asked twice.
			if (!(known & bit) && ap_xroute_pad_view_of(&idle, &s_io, pad->physical, pad->hub, 0, &view) != AP_XROUTE_OK) { continue; }
			now->padOpen |= bit;
			// Only a track has a second stage, so a hidden pad keeps that to itself.
			if (pad->has_stage2 && ap_content_stage2_owned(pad, s_ap.counts) >= pad->stage2_count && !HostHiddenNode(pad->physical))
			{
				now->padStage2 |= bit;
			}
		}
		else if (HostCanLoad(pad->physical))
		{
			// The last gate on the way is the one that will release it.
			const unsigned route = AP_GateRoute(pad->hub - GEM_STONE_VALLEY, pad->physical);
			for (int door = AP_UNLOCK_DOOR_COUNT - 1; door >= 0; --door)
			{
				if (route & (1u << door)) { now->padsBehindDoor[door] |= bit; break; }
			}
		}
	}
	for (int door = 0; door < AP_UNLOCK_DOOR_COUNT; ++door)
	{
		if (APHub_Open(s_openDoors[door].hub, s_openDoors[door].pad)) { now->doorsReady |= 1u << door; }
	}
	for (int garage = 0; garage < AP_UNLOCK_GARAGE_COUNT; ++garage)
	{
		const int hub = AP_UnlockGarageHub(garage);
		ap_xroute_boss_view view;
		if (ap_xroute_boss_view_of(&idle, &s_io, garage, GEM_STONE_VALLEY + hub, 0, &view) != AP_XROUTE_OK) { continue; }
		*(APHub_Open(hub, -1) ? &now->garagesOpen : &now->garagesBehindDoor) |= 1u << garage;
	}
}

// A hidden pad or garage keeps its secret: only its hub is named.
static const char *HostOpensName(const AP_UnlockEvent *event)
{
	static char place[64];
	switch (event->kind)
	{
	case AP_UNLOCK_DOOR: return s_openDoors[event->index].name;
	case AP_UNLOCK_SHOP: return s_summaryHubs[event->index];
	case AP_UNLOCK_GARAGE:
		if (!HostHiddenNode(AP_CONTENT_GARAGE_CUP_PAD + event->index)) { return s_openGarages[event->index]; }
		snprintf(place, sizeof(place), "%s BOSS", s_summaryHubs[AP_WumpaShopHubOfLevel(GEM_STONE_VALLEY + AP_UnlockGarageHub(event->index))]);
		return place;
	default:
	{
		const ctr_content_pad *pad = ap_content_plan_pad(AP_UnlockSlotPad(event->index));
		return HostHiddenNode(pad->physical) ? APHub_Where(pad->physical) : APHub_Destination(pad);
	}
	}
}

// "GLACIER PARK DOOR OPEN +3 PADS". The retail font has no parentheses.
static void HostOpensLine(AP_UnlockEvent event, int more, int pads, bool held)
{
	enum { MAX_NAME = 24, MAX_GLYPHS = 40 }; // a docked row, as in HostReceiptSource
	if (!ArchipelagoSession_FeedEnabled()) { return; }
	char suffix[AP_FEED_TEXT_CAP], name[128], line[AP_FEED_TEXT_CAP];
	AP_UnlockReasonLine(suffix, sizeof(suffix), event.kind, "", more, pads);
	int length = 0;
	for (const char *c = suffix; *c; ++c) { if (*c != '(' && *c != ')') { suffix[length++] = *c; } }
	suffix[length] = '\0';
	AP_RewardTextName(HostOpensName(&event), name, sizeof(name) - 1);
	int used = 0;
	AP_RewardTextCopyCut(line, &used, name, MAX_GLYPHS - length < MAX_NAME ? MAX_GLYPHS - length : MAX_NAME);
	snprintf(line + used, sizeof(line) - used, "%s", suffix);
	AP_FeedLine *row = AP_FeedLinesEnqueueNotice(&s_ap.feed, line, HOST_FEED_OPEN, 1, held);
	row->keepUnseen = 1;
	row->unimportant = event.kind == AP_UNLOCK_SHOP;
}

// `received`: an item was just counted. Every other change is adopted without
// a line, so it never appears behind an unrelated receipt. Only what waited
// for its gate is still announced then.
static void HostOpensUpdate(bool received)
{
	AP_UnlockWatch now;
	AP_UnlockEvent events[AP_UNLOCK_GARAGE_COUNT + AP_UNLOCK_DOOR_COUNT + 2 * AP_UNLOCK_PAD_COUNT];
	HostOpensCapture(&now);
	const int count = received && s_ap.opens.valid ? AP_UnlockDiff(&s_ap.opens.watch, &now, events, (int)len(events)) : 0;

	// Every garage and every gate that releases waiting pads has its own line.
	unsigned rose = 0, pads = 0, doors = 0;
	for (int i = 0; i < count; ++i) { if (events[i].kind == AP_UNLOCK_GARAGE) { rose |= 1u << events[i].index; } }
	const unsigned garages = AP_UnlockGarageAnnounce(&s_ap.opens.garages, &now, rose);
	for (int i = 0; i < AP_UNLOCK_GARAGE_COUNT; ++i)
	{
		if (garages & (1u << i)) { HostOpensLine((AP_UnlockEvent){AP_UNLOCK_GARAGE, i}, 0, 0, true); }
	}
	for (int i = 0; i < AP_UNLOCK_DOOR_COUNT; ++i)
	{
		const unsigned released = AP_UnlockHeldForDoor(&s_ap.opens.pads[i], &now, i);
		if (!released) { continue; }
		pads |= released;
		doors |= 1u << i;
		HostOpensLine((AP_UnlockEvent){AP_UNLOCK_DOOR, i}, 0, __builtin_popcount(released), true);
	}

	// The rest shares one line, named for the first in the diff's order.
	AP_UnlockEvent first;
	int rest = 0;
	for (int i = 0; i < count; ++i)
	{
		const unsigned told = events[i].kind == AP_UNLOCK_GARAGE ? ~0u : events[i].kind == AP_UNLOCK_DOOR ? doors : pads;
		if (told & (1u << events[i].index)) { continue; }
		if (!rest++) { first = events[i]; }
	}
	if (rest) { HostOpensLine(first, rest - 1, 0, false); }
	s_ap.opens.watch = now;
	s_ap.opens.valid = true;
}

// Shelves that went on sale. Fruit counts when it is banked, also after a race.
static void HostOpensShop(void)
{
	const bool known = s_ap.opens.lifetimeKnown;
	const long long before = s_ap.opens.lifetime;
	s_ap.opens.lifetimeKnown = AP_WumpaShopUsable(&ctr_wumpa_shop) && ap_net_wumpa_ready();
	if (!s_ap.opens.lifetimeKnown) { return; }
	const long long now = s_ap.opens.lifetime = ap_net_wumpa_lifetime();
	if (!known || now <= before || s_ap.options.feed == AP_SHOW_IMPORTANT) { return; }
	AP_UnlockEvent first = {.kind = AP_UNLOCK_SHOP};
	int hubs = 0;
	for (int hub = 0; hub < AP_UNLOCK_SHOP_HUBS; ++hub)
	{
		bool opened = false;
		for (int i = 0; i < ctr_wumpa_shop.slots; ++i)
		{
			const AP_WumpaShopSlot *slot = &ctr_wumpa_shop.slot[hub][i];
			opened = opened || (slot->code && slot->unlock > before && slot->unlock <= now && !HostChecked(slot->code) && !ap_net_wumpa_bought(slot->code));
		}
		if (opened && !hubs++) { first.index = hub; }
	}
	if (hubs) { HostOpensLine(first, hubs - 1, 0, false); }
}

// Whether the room's logic has the final in reach. A room without that logic
// asks for the boost it names in ap_oxide_cutscene.h.
static bool HostFinalInLogic(void)
{
	const int state = AP_LocationLogicState(AP_BOSS_VENUE_LOCATION_BASE + 5);
	if (state != AP_PAD_LOGIC_UNKNOWN) { return state == AP_PAD_LOGIC_IN; }
	const AP_WinLogicEnv env = StakesEnv();
	const bool boost = ctr_cfg.boost_mode == AP_CAP_MODE_SHARED_GLOBAL || ctr_cfg.boost_mode == AP_CAP_MODE_PER_CHARACTER;
	const bool station = ap_content_plan_bosses()->final.legs[0].retail == OXIDE_STATION;
	return AP_WinLogicCap(&ctr_win_logic, &env, AP_OxideFinalBoostMin(boost, station, ctr_cfg.shortcut_knowledge), -1);
}

// Once per room, also after a restart. While the feed is off the line waits.
static void HostOpensFinal(void)
{
	if (!ArchipelagoSession_FeedEnabled() || !ap_net_oxide_scene_known() || ap_net_oxide_open_msg_shown() ||
	    s_ap.oxide.final || ap_net_final_won()) { return; }
	const ap_xroute_session idle = HostOpensIdle();
	ap_xroute_boss_view view;
	if (ap_xroute_boss_view_of(&idle, &s_io, AP_XROUTE_OXIDE, GEM_STONE_VALLEY, 0, &view) != AP_XROUTE_OK ||
	    !view.final || !APHub_Open(0, -1) || !HostFinalInLogic()) { return; }
	AP_FeedLinesEnqueueNotice(&s_ap.feed, "OXIDE FINAL CHALLENGE IS OPEN", HOST_FEED_OPEN, 1, 1);
	ap_net_oxide_open_msg_record();
}

// After the frame's receipts. `baseline`: the whole inventory is back.
static void HostOpensFrame(bool baseline, bool received)
{
	enum { FINAL_FRAMES = 32 };
	if (baseline)
	{
		s_ap.opens.valid = s_ap.opens.lifetimeKnown = false;
		HostOpensUpdate(false);
	}
	else if (received) { HostOpensUpdate(true); } // fruit is banked after the last receipt
	HostOpensShop();
	if (baseline || received || ++s_ap.opens.frames % FINAL_FRAMES == 0) { HostOpensFinal(); }
}
