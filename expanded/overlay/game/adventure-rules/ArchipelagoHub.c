// Part of ArchipelagoSession.c. Expanded owns the UI, warp and garage.
#include "ArchipelagoHub.h"
#include <ap_content_modes.h>
#include <ap_fasttravel_logic.h>
#include <ap_oxide_encounter.h>
#include <ap_tracker_launch_logic.h>

static ap_tl_request s_start;
static ap_ft_request s_travel;
static int s_landing = -1;
static uint64_t s_moveEpoch;
static int s_swapLevel = -1;
static SVec3 s_swapPosition;
static s16 s_swapHeading;

static void APHub_Reset(void)
{
	s_ap.choice.epoch = 0;
	AP_TLReset(&s_start);
	AP_FTReset(&s_travel);
	s_landing = -1;
	s_moveEpoch = 0;
	s_swapLevel = -1;
}

bool APHub_Live(void)
{
	return s_ap.ready && ap_net_is_connected() && ap_content_plan_active() && ap_net_doors_ready();
}

const char *APHub_Entrance(int physical)
{
	if (physical == AP_HUB_GARAGE) { return "BOSS GARAGE"; }
	if (physical >= 100 && physical < 105) { return LANG_GetString(data.AdvCups[physical - 100].lngIndex_CupName); }
	if (physical >= 0 && physical < (int)len(GAME_LEVEL_METADATA)) { return LANG_GetString(GAME_LEVEL_METADATA[physical].name_LNG); }
	return "WARP PAD";
}

// What to call the way in. The entrance of a pad has the name of the track that
// was there in the original game. On a pad the player has not found, that would
// read as the answer, so only its hub is named.
const char *APHub_Where(int physical)
{
	const ctr_content_pad *pad = physical < 0 ? NULL : ap_content_plan_pad(physical);
	if (!pad || !HostHiddenNode(physical) || pad->hub < GEM_STONE_VALLEY || pad->hub > CITADEL_CITY) { return APHub_Entrance(physical); }
	static char place[64];
	snprintf(place, sizeof(place), "%s PAD", LANG_GetString(GAME_LEVEL_METADATA[pad->hub].name_LNG));
	return place;
}

static int APHub_Node(int hub, int physical)
{
	if (!APHub_Live() || hub < 0 || hub >= AP_FT_HUBS) { return -1; }
	if (physical == AP_HUB_GARAGE) { return AP_CONTENT_GARAGE_CUP_PAD + (hub ? hub - 1 : 4); }
	if (physical < 0 || physical > 104) { return -1; }
	const ctr_content_pad *p = ap_content_plan_pad(physical);
	return p && p->occupied && p->hub == GEM_STONE_VALLEY + hub ? physical : -1;
}

int APHub_Nodes(int hub, int *physical)
{
	if (!APHub_Live() || hub < 0 || hub >= AP_FT_HUBS) { return 0; }
	int n = 0;
	for (int i = 0; i <= 104 && n < AP_HUB_NODES - 1; ++i)
	{
		if (APHub_Node(hub, i) >= 0) { physical[n++] = i; }
	}
	int count;
	if (!hub || (ap_content_plan_tracker_locations(APHub_Node(hub, AP_HUB_GARAGE), &count) && count))
	{
		physical[n++] = AP_HUB_GARAGE;
	}
	return n;
}

enum APHubFamily { AP_HUB_LOCAL, AP_HUB_WEAPON, AP_HUB_HIT };

// Classify only locations actually routed to this node. The parser validates
// the contiguous retail Hit codes and each custom racer's block.
static enum APHubFamily APHub_Family(int64_t code)
{
	const long first = AP_ItemsanityLocationCode(0, 0);
	if (code >= first && code < first + 2 * AP_ITEMSANITY_WEAPON_COUNT) { return AP_HUB_WEAPON; }
	if (ctr_cfg.hit.enabled)
	{
		const int64_t base = ctr_cfg.hit.locations[0];
		if (base > 0 && code >= base && code < base + CTR_CFG_HIT_CHARACTER_COUNT) { return AP_HUB_HIT; }
		if (code >= AP_CUSTOM_RACER_ITEM_BASE &&
		    code < AP_CUSTOM_RACER_ITEM_BASE + AP_CUSTOM_RACER_BLOCKS * AP_CUSTOM_RACER_ITEM_STRIDE &&
		    (code - AP_CUSTOM_RACER_ITEM_BASE) % AP_CUSTOM_RACER_ITEM_STRIDE == 0) { return AP_HUB_HIT; }
	}
	return AP_HUB_LOCAL;
}

const char *APHub_Check(int hub, int physical, int index, bool *done)
{
	int count, node = APHub_Node(hub, physical);
	if (node < 0) { return NULL; }
	const int64_t *ids = ap_content_plan_tracker_locations(node, &count);
	if (!ids || index < 0 || index >= count) { return NULL; }
	*done = HostChecked(ids[index]);
	const char *title = ap_content_plan_check_title(ids[index]);
	const ctr_content_pad *pad = physical >= 0 ? ap_content_plan_pad(physical) : NULL;
	if (APHidden_Check(node, ids[index]))
	{
		title = HostHiddenCheck(title);
		// Tracks from other games have letters of their own, which would give them away.
		static char letter[32];
		for (int slot = 0; pad && slot < 3; ++slot)
		{
			if (ids[index] != pad->letter_locations[slot]) { continue; }
			snprintf(letter, sizeof(letter), HOST_HIDDEN_TITLE ": Letter %d", slot + 1);
			title = letter;
		}
	}
	if (pad && title && !*done)
	{
		for (int slot = 0; slot < 3; ++slot)
		{
			if (ids[index] != pad->letter_locations[slot] || HostLetterAvailable(pad, slot)) { continue; }
			static char locked[192];
			snprintf(locked, sizeof(locked), "%.179s (NEED ITEM)", title);
			return locked;
		}
	}
	return title;
}

// Reports keep the same box numbers and race terminology as the HUD.
const char *APHub_ReportLabel(int hub, int physical, int index, bool *done)
{
	const char *title = APHub_Check(hub, physical, index, done);
	if (!title || physical < 0) { return title; }
	int count;
	const int64_t *ids = ap_content_plan_tracker_locations(APHub_Node(hub, physical), &count);
	const ctr_content_pad *pad = ap_content_plan_pad(physical);
	if (pad && ids && (unsigned)index < (unsigned)count)
	{
		static char display[256];
		for (int i = 0; i < pad->box_count; ++i)
		{
			if (ids[index] == pad->box_locations[i])
			{
				snprintf(display, sizeof(display), "AP BOX %d", i + 1);
				return display;
			}
		}
		for (int tier = 0; tier < 3; ++tier)
		{
			if (ids[index] == pad->relic_locations[tier])
			{
				static const char *const tiers[] = {"SAPPHIRE", "GOLD", "PLATINUM"};
				snprintf(display, sizeof(display), "RELIC RACE - %s", tiers[tier]);
				return display;
			}
		}
	}
	return title;
}

static const char *APHub_Destination(const ctr_content_pad *pad)
{
	if (HostHiddenNode(pad->physical)) { return HOST_HIDDEN_TITLE; }
	return pad->room_title[0] ? pad->room_title : pad->display_name;
}

// Only a single-track page has one shared destination. Cup legs and
// garage checks still need the track in each label.
const char *APHub_CheckTrack(int physical)
{
	const ctr_content_pad *pad = physical < 0 ? NULL : ap_content_plan_pad(physical);
	return pad && pad->occupied && !pad->cup ? APHub_Destination(pad) : NULL;
}

const char *APHub_CheckLabel(int hub, int physical, int index, bool *done)
{
	const char *label = APHub_ReportLabel(hub, physical, index, done);
	const char *track = APHub_CheckTrack(physical);
	if (!label || !track || !*track) { return label; }
	const size_t n = strlen(track);
	if (!strncmp(label, track, n) && !strncmp(label + n, ": ", 2) && label[n + 2])
	{
		return label + n + 2;
	}
	return label;
}

bool APHub_LaunchesEnabled(void)
{
	return APHub_Live() && ap_content_plan_pad_client()->tracker_pad_launch;
}

static void APHub_Reason(struct APHubRow *row, const char *why)
{
	size_t used = strlen(row->reason);
	snprintf(row->reason + used, sizeof(row->reason) - used, "%s%s", used ? "   " : "", why);
}

static void APHub_Need(struct APHubRow *row, const char *what, int have, int need)
{
	if (have >= need) { return; }
	char missing[56];
	snprintf(missing, sizeof(missing), "%s %d/%d", what, have, need);
	APHub_Reason(row, missing);
}

static const char *APHub_Item(unsigned mask)
{
	static const char *names[] = {"TROPHIES", "SAPPHIRE", "GOLD", "PLATINUM",
		"RED TOKENS", "GREEN TOKENS", "BLUE TOKENS", "YELLOW TOKENS", "PURPLE TOKENS",
		"RED GEMS", "GREEN GEMS", "BLUE GEMS", "YELLOW GEMS", "PURPLE GEMS", "KEYS"};
	for (int i = 0; i < AP_ITEM_INDEX_COUNT; ++i) { if (mask == (1u << i)) { return names[i]; } }
	if (mask && !(mask & ~(31u << AP_IDX_GEM_RED))) { return "GEMS"; }
	if (mask && !(mask & ~(31u << AP_IDX_TOKEN_RED))) { return "TOKENS"; }
	if (mask && !(mask & ~14u)) { return "RELICS"; }
	return "PAD ITEMS";
}

static bool APHub_Open(int hub, int physical)
{
	return AP_HubOpen(ap_content_plan_hub_gates(), hub, physical, s_ap.counts);
}

// AP's travel rules ask for a number of Keys. A drawn gate is open or shut.
static int APHub_TravelKeys(int hub)
{
	return !ap_content_plan_hub_gates()->present ? s_ap.counts[AP_IDX_KEY] : APHub_Open(hub, -1) ? 4 : -1;
}

// The first closed gate on the way to a hub, "2/3 KEYS". Also shorter, "3 KEYS".
static void APHub_GateLine(int hub, char *value, int size, bool full)
{
	const AP_HubGates *gates = ap_content_plan_hub_gates();
	int owned = s_ap.counts[AP_IDX_KEY], needed = AP_PadActivityHubKeys(hub, -1);
	const char *item = "KEYS";
	for (int i = AP_GATE_COUNT - 1; gates->present && i >= 0; i--)
	{
		const AP_HubGate *gate = &gates->gate[i];
		if (!(AP_GateRoute(hub, -1) & (1u << i)) || AP_GateMet(gate, s_ap.counts)) { continue; }
		owned = AP_GateOwned(gate, s_ap.counts);
		needed = gate->count;
		item = APHub_Item(gate->mask);
	}
	if (full) { snprintf(value, size, "%d/%d %s", owned, needed, item); }
	else { snprintf(value, size, "%d %s", needed, item); }
}

// HostGarageRequirements has already validated the type and colour.
static const char *APHub_GarageItem(int boss)
{
	const ctr_req *r = &ctr_cfg.boss_req[boss];
	if (r->type == 1) { return "TROPHIES"; }
	if (r->type == 2) { return "KEYS"; }
	if (r->type == 6) { return "TOKENS"; }
	if (r->type == 7) { return "RELICS"; }
	if (r->type == 8) { return "GEMS"; }
	const int first = r->type == 3 ? AP_IDX_TOKEN_RED : r->type == 5 ? AP_IDX_GEM_RED : AP_IDX_SAPPHIRE;
	return APHub_Item(1u << (first + r->colour));
}

// Local presentation override. This does not open a mode or change the plan.
int APHub_Selector(bool advance)
{
	if (advance) { s_ap.options.selector = (s_ap.options.selector + 1) % 3; }
	return s_ap.options.selector - 1;
}

static int APHub_NodeState(int node, bool open, const int64_t *codes, int count);
static void APHub_OxideRow(struct APHubRow *row, const struct AdventureGarageView *garage);

static const char *APHub_TokenStatus(const ctr_content_pad *pad)
{
	if (pad->ctr_location <= 0) { return "OFF"; }
	if (HostChecked(pad->ctr_location)) { return "DONE"; }
	int required;
	const int ready = HostLettersReady(pad, &required);
	return ready < required ? "WAIT" : "OPEN";
}

static bool APHub_Activity(int hub, int physical, int activity, struct APHubRow *row, bool atPad)
{
	const char *unsupported = "UNAVAILABLE IN PREVIEW";
	*row = (struct APHubRow){.physical = physical, .destination = -1};
	int node = APHub_Node(hub, physical);
	if (node < 0 || activity < 0) { return false; }
	const int64_t *ids = ap_content_plan_tracker_locations(node, &row->total);
	for (int i = 0; i < row->total; ++i)
	{
		const bool left = !HostChecked(ids[i]);
		row->remaining += left;
		const enum APHubFamily family = APHub_Family(ids[i]);
		if (family != AP_HUB_LOCAL)
		{
			++row->shared;
			row->sharedLeft += left;
			if (family == AP_HUB_HIT)
			{
				++row->hits;
				row->hitsLeft += left;
			}
		}
	}
	int level = GEM_STONE_VALLEY + hub;
	int keys = AP_PadActivityHubKeys(hub, physical);
	bool enterable = false;
	if (physical == AP_HUB_GARAGE)
	{
		if (activity) { return false; }
		if (!hub && ctr_cfg.goal_oxide == AP_OXIDE_GOAL_DISABLED)
		{
			row->activities = 1;
			strcpy(row->title, "OXIDE GARAGE");
			strcpy(row->activity, "OXIDE");
			strcpy(row->reason, "DISABLED BY SEED");
			return true;
		}
		if (hub && !row->total) { return false; }
		struct AdventureGarageView garage = {.level = -1};
		HostGarage(level, &garage);
		row->activities = 1;
		strcpy(row->activity, garage.cup ? "BOSS CUP, 4 RACES" : "BOSS RACE");
		row->destination = garage.level;
		row->supported = garage.available;
		row->complete = garage.complete;
		enterable = garage.enterable;
		strcpy(row->title, "BOSS GARAGE");
		struct AdventureUnlockProgress rule;
		if (!hub)
		{
			keys = 0; // His own Keys cover the usual way in.
			APHub_OxideRow(row, &garage);
		}
		else if (HostGarageRequirements(level, &rule))
		{
			APHub_Need(row, APHub_GarageItem(hub - 1), rule.owned, rule.needed);
		}
	}
	else
	{
		const ctr_content_pad *p = ap_content_plan_pad(physical);
		row->activities = p->cup || p->crystal ? 1 : p->mode_count;
		if (atPad && !p->cup && !p->crystal)
		{
			// Share native AP's race menu. Unchecked AP boxes count towards a
			// productive race even after the Trophy check has been awarded.
			const ctr_content_pad_client *client = ap_content_plan_pad_client();
			int seed = client->present ? client->race_type_selector : AP_RS_SELECTOR_ALWAYS;
			ap_rs_rows rows;
			ap_content_menu_rows(p, s_ap.counts, HostChecked, ap_xroute_plain_left(&s_io, p), &rows);
			if ((unsigned)activity >= (unsigned)rows.count) { return false; }
			int decision = AP_RaceSelectorDecide(&rows, AP_RaceSelectorEffective(APHub_Selector(false), seed));
			if (decision == AP_RS_NO_ROUTE) { return false; }
			row->choose = decision == AP_RS_OPEN_MENU;
			row->preferred = rows.cursor;
			row->activities = rows.count;
			activity = ap_content_mode_slot(p, rows.mode[activity]);
			if (activity < 0 || activity >= p->mode_count) { return false; }
		}
		else if (activity >= row->activities) { return false; }
		struct AdventurePadView view = {0};
		HostView(level, physical, &view);
		row->destination = view.destination;
		row->supported = HostCanLoad(physical);
		enterable = view.enterable;
		if (p->cup || p->crystal)
		{
			strcpy(row->activity, p->cup ? "GEM CUP" : "CRYSTAL CHALLENGE");
			row->complete = p->cup ? HostChecked(p->trophy_location) : !row->remaining;
		}
		else
		{
			int mode = p->modes[activity];
			row->mode = mode;
			if (mode == AP_CONTENT_MODE_CTR || mode == AP_CONTENT_MODE_RELIC)
			{
				// Probe the selected activity. Its gate may differ from the
				// first race that opens the physical pad.
				ap_xroute preview;
				int status = ap_xroute_probe_challenge(&s_ap.session, &s_io, physical, level,
				    sdata->advMultiplayer.numPlayers > ADV_MULTIPLAYER_DEFAULT_PLAYERS, mode, &preview);
				row->supported = ap_content_mode_laps(p, mode) > 0 &&
				    (status == AP_XROUTE_OK || status == AP_XROUTE_E_LOCKED || status == AP_XROUTE_E_BUSY);
				enterable = row->supported && view.enterable && status == AP_XROUTE_OK && preview.host_level >= 0;
				switch (status)
				{
				case AP_XROUTE_E_COOP: unsupported = "SOLO ONLY"; break;
				case AP_XROUTE_E_PLACEMENTS: unsupported = "PLACEMENTS UNAVAILABLE"; break;
				case AP_XROUTE_E_LETTERS: unsupported = "LETTERSANITY UNAVAILABLE"; break;
				case AP_XROUTE_E_CLOCK: unsupported = "MISSING RELIC TIMES"; break;
				default: break;
				}
			}
			else if (activity) { enterable = view.enterable && ap_content_mode_open(p, mode, s_ap.counts, HostChecked); }
			if (activity && !ap_content_first_race_won(p, HostChecked))
			{
				APHub_Reason(row, p->ctr_first && p->trophy_location > 0 ? "WIN THE RACE FIRST" :
				                  p->modes[0] == AP_CONTENT_MODE_TROPHY ? "WIN TROPHY RACE FIRST" :
				                  p->modes[0] == AP_CONTENT_MODE_CTR ? "FINISH CTR CHALLENGE FIRST" : "FINISH RELIC RACE FIRST");
			}
			if (p->stages[activity] != 1 && p->has_stage2)
			{
				APHub_Need(row, APHub_Item(p->stage2_mask), ap_content_stage2_owned(p, s_ap.counts), p->stage2_count);
			}
			const bool combined = mode == AP_CONTENT_MODE_CTR && p->ctr_first && p->trophy_location > 0;
			const char *activityName = combined ? "TROPHY + CTR" : mode == AP_CONTENT_MODE_TROPHY ? "TROPHY RACE" :
			                           mode == AP_CONTENT_MODE_CTR ? "CTR CHALLENGE" : "RELIC RACE";
			strcpy(row->activity, activityName);
			if (combined)
			{
				snprintf(row->rewards, sizeof(row->rewards), "TROPHY %s   TOKEN %s",
				         HostChecked(p->trophy_location) ? "DONE" : "OPEN",
				         APHub_TokenStatus(p));
			}
			if (mode == AP_CONTENT_MODE_CTR && ap_content_plan_checks()->lettersanity >= 2)
			{
				int required;
				const int available = HostLettersReady(p, &required);
				snprintf(row->activity, sizeof(row->activity), "%s  %d/%d ITEMS", activityName, available, required);
			}
			row->complete = !ap_content_mode_pending(p, mode, HostChecked);
		}
		const char *name = APHub_Destination(p);
		snprintf(row->title, sizeof(row->title), "%s", *name ? name : p->cup ? "GEM CUP" : "RACE");
		if (p->keys > keys) { keys = p->keys; }
		if (p->has_rule) { APHub_Need(row, APHub_Item(p->rule_mask), ap_content_rule_owned(p, s_ap.counts), p->rule_count); }
		if (p->racer_lock >= 0 && !HostRacer(p->racer_lock))
		{
			const char *racer = ArchipelagoKart_RacerName(p->racer_lock);
			APHub_Reason(row, "NEEDS RACER");
			if (racer) { APHub_Reason(row, racer); }
		}
	}
	const AP_HubGates *gates = ap_content_plan_hub_gates();
	for (int i = 0; gates->present && i < AP_GATE_COUNT; i++)
	{
		if (!(AP_GateRoute(hub, physical) & (1u << i))) { continue; }
		char gate[32];
		snprintf(gate, sizeof(gate), "GATE %s", APHub_Item(gates->gate[i].mask));
		APHub_Need(row, gate, AP_GateOwned(&gates->gate[i], s_ap.counts), gates->gate[i].count);
	}
	if (!gates->present) { APHub_Need(row, "HUB KEYS", s_ap.counts[AP_IDX_KEY], keys); }
	if (!row->supported) { APHub_Reason(row, unsupported); }
	else if (!enterable && !*row->reason) { APHub_Reason(row, "LOCKED"); }
	row->node = APHub_NodeState(node, !*row->reason && enterable, ids, row->total);
	if (!atPad && !APHub_LaunchesEnabled()) { APHub_Reason(row, "INSPECT ONLY"); }
	row->launch = !*row->reason && enterable && row->destination >= 0;
	return true;
}

bool APHub_Row(int hub, int physical, int activity, struct APHubRow *row)
{
	return APHub_Activity(hub, physical, activity, row, false);
}

static bool APHub_AtGarage(int hub, struct APHubRow *row)
{
	return APHub_Activity(hub, AP_HUB_GARAGE, 0, row, true);
}

bool APHub_AtPad(int hub, int physical, int activity, struct APHubRow *row)
{
	return physical >= 0 && hub == GAME_TRACKER->levelID - GEM_STONE_VALLEY &&
	       APHub_Activity(hub, physical, activity, row, true);
}

// Physical menus omit locked modes. Tracker indices instead refer to every
// mode in plan order. Carry the resolved mode only until HostEnter this tick.
static bool APHub_Choose(int hub, int physical, int activity, bool atPad)
{
	struct APHubRow row;
	s_ap.choice.epoch = 0;
	if (physical < 0 || GEM_STONE_VALLEY + hub != GAME_TRACKER->levelID ||
	    !APHub_Activity(hub, physical, activity, &row, atPad) || !row.launch) { return false; }
	s_ap.choice.hub = GEM_STONE_VALLEY + hub;
	s_ap.choice.pad = physical;
	s_ap.choice.mode = row.mode;
	s_ap.choice.epoch = ap_content_plan_epoch();
	return s_ap.choice.epoch != 0;
}

bool APHub_SelectPad(int hub, int physical, int activity)
{
	return APHub_Choose(hub, physical, activity, true);
}

bool APHub_Pending(void)
{
	return s_start.stage != AP_TL_IDLE || s_travel.stage != AP_FT_IDLE || s_swapLevel >= 0;
}

static int APHub_Here(void)
{
	struct GameTracker *g = GAME_TRACKER;
	if (!g || g->numPlyrCurrGame != 1 || !(g->gameMode1 & ADVENTURE_ARENA) || g->levelID < GEM_STONE_VALLEY || g->levelID > CITADEL_CITY ||
	    sdata->advMultiplayer.numPlayers > ADV_MULTIPLAYER_DEFAULT_PLAYERS) { return -1; }
	return g->levelID - GEM_STONE_VALLEY;
}

bool APHub_CanTravel(int hub, char *price, int size)
{
	APHub_GateLine(hub, price, size, false);
	return APHub_Live() && APHub_Open(hub, -1);
}

// A pad or garage owns the next load until its route returns to the hub.
// Pause can still open during the warp, before the loader becomes busy.
static bool APHub_RouteBusy(void)
{
	const struct Driver *driver = GAME_TRACKER->drivers[0];
	return !driver || driver->kartState == KS_WARP_PAD || s_ap.session.active;
}

int APHub_Hints(void)
{
	return APHub_Live() ? ap_net_hint_count() : -1;
}

bool APHub_Hint(int index, char *line, size_t capacity, bool *found)
{
	APNetHint hint;
	if (!APHub_Live() || !ap_net_hint(index, &hint)) { return false; }
	snprintf(line, capacity, "%s FOR %s   %s IN %s", hint.item, hint.local_item ? "YOU" : hint.recipient,
	         hint.check, hint.local_check ? "YOUR WORLD" : hint.finder);
	*found = hint.found;
	return true;
}

int APHub_ItemCount(int index)
{
	return APHub_Live() && (unsigned)index < AP_ITEM_INDEX_COUNT ? s_ap.counts[index] : 0;
}

int APHub_BossGoal(int *won)
{
	*won = ap_net_boss_won_known() ? AP_BossWonCount(ap_net_boss_won_bits()) : -1;
	return ctr_cfg.goal_bosses;
}

// Display and Shop order start at the beach. Tracker IDs start at Gem Stone
// Valley instead. Always translate through the bound hub level.
static const char *const s_summaryHubs[AP_FT_HUBS] = {
	"N. SANITY BEACH", "GEM STONE VALLEY", "LOST RUINS", "GLACIER PARK", "CITADEL CITY",
};

struct APHubTally { int left, total; };
static struct
{
	uint64_t session, epoch;
	unsigned revision;
	struct APHubTally hubs[AP_FT_HUBS], boxes, shops, weapons, hits, other;
} s_summary;

static void APHub_CountCheck(struct APHubTally *tally, int64_t code)
{
	tally->total++;
	tally->left += !HostChecked(code);
}

// A check can be listed on several pads. Count it once at its primary route.
// The parser appends cup alternatives after a box's individual race.
static void APHub_CountNode(int node, struct APHubTally *tally)
{
	int count;
	const int64_t *codes = ap_content_plan_tracker_locations(node, &count);
	for (int i = 0; i < count; ++i)
	{
		int n;
		const ctr_tracker_route *routes = ap_content_plan_routes(codes[i], &n);
		if (!n || routes[0].node != node) { continue; }
		switch (APHub_Family(codes[i]))
		{
		case AP_HUB_LOCAL: APHub_CountCheck(tally, codes[i]); break;
		case AP_HUB_WEAPON: APHub_CountCheck(&s_summary.weapons, codes[i]); break;
		case AP_HUB_HIT: APHub_CountCheck(&s_summary.hits, codes[i]); break;
		}
	}
}

static void APHub_UpdateTallies(void)
{
	const unsigned revision = ap_net_locations_revision();
	const uint64_t epoch = ap_content_plan_epoch();
	if (s_summary.session == s_ap.session.session_id && s_summary.epoch == epoch && s_summary.revision == revision) { return; }
	memset(&s_summary, 0, sizeof(s_summary));
	s_summary.session = s_ap.session.session_id;
	s_summary.epoch = epoch;
	s_summary.revision = revision;
	for (int id = 0; id <= 104; ++id)
	{
		const ctr_content_pad *pad = ap_content_plan_pad(id);
		if (!pad || !pad->occupied) { continue; }
		const int hub = AP_WumpaShopHubOfLevel(pad->hub);
		if (hub < 0) { continue; }
		APHub_CountNode(id, &s_summary.hubs[hub]);
		for (int b = 0; b < pad->box_count; ++b)
		{
			if (pad->box_locations[b] > 0) { APHub_CountCheck(&s_summary.boxes, pad->box_locations[b]); }
		}
	}
	s_summary.other.total = ap_net_location_count();
	s_summary.other.left = s_summary.other.total - ap_net_checked_count();
	for (int h = 0; h < AP_FT_HUBS; ++h)
	{
		const int hub = AP_WumpaShopHubLevel(h) - GEM_STONE_VALLEY;
		APHub_CountNode(AP_CONTENT_GARAGE_CUP_PAD + (hub ? hub - 1 : 4), &s_summary.hubs[h]);
		for (int i = 0; i < ArchipelagoShop_Count(h); ++i)
		{
			const int64_t code = ctr_wumpa_shop.slot[h][i].code;
			APHub_CountCheck(&s_summary.hubs[h], code);
			APHub_CountCheck(&s_summary.shops, code);
		}
		s_summary.other.total -= s_summary.hubs[h].total;
		s_summary.other.left -= s_summary.hubs[h].left;
	}
	s_summary.other.total -= s_summary.weapons.total + s_summary.hits.total;
	s_summary.other.left -= s_summary.weapons.left + s_summary.hits.left;
}

static void APHub_GoalLine(int i, char *label, int ls, char *value, int vs)
{
	switch (i)
	{
	case 0:
		snprintf(label, ls, "ROOM GOAL");
		snprintf(value, vs, "%s", s_ap.goalSent ? "MET" :
		         ap_net_slot_goal() < 0 || !s_ap.feedLive || !ap_net_boss_won_known() ||
		         (ctr_wumpa_shop.goal && !ap_net_wumpa_ready()) || ap_net_checks_in_flight() ? "SYNCING" : "IN PROGRESS");
		break;
	case 1:
		snprintf(label, ls, "PERSONAL BOSS WINS");
		if (!ctr_cfg.goal_bosses) { snprintf(value, vs, "OFF"); }
		else if (!ap_net_boss_won_known()) { snprintf(value, vs, "SYNCING"); }
		else { snprintf(value, vs, "%d/%d", AP_BossWonCount(ap_net_boss_won_bits()), ctr_cfg.goal_bosses); }
		break;
	case 2:
		snprintf(label, ls, "DISTINCT GOAL GEMS");
		if (!ctr_cfg.goal_gems) { snprintf(value, vs, "OFF"); }
		else { snprintf(value, vs, "%d/%d", ap_content_plan_gems_held(&s_ap.counts[AP_IDX_GEM_RED]), ctr_cfg.goal_gems); }
		break;
	case 3:
		snprintf(label, ls, "LIFETIME WUMPA");
		if (!ctr_wumpa_shop.goal) { snprintf(value, vs, "OFF"); }
		else if (!ap_net_wumpa_ready()) { snprintf(value, vs, "SYNCING"); }
		else { snprintf(value, vs, "%lld/%d", ap_net_wumpa_lifetime(), ctr_wumpa_shop.goal); }
		break;
	case 4:
	case 5:
	{
		const bool final = i == 5;
		const ctr_content_bosses *b = ap_content_plan_bosses();
		const bool optional = ctr_cfg.goal_oxide == AP_OXIDE_GOAL_OPTIONAL ||
		    (final ? ctr_cfg.goal_oxide == AP_OXIDE_GOAL_ANY : ctr_cfg.goal_oxide == AP_OXIDE_GOAL_FINAL && b->oxide_1_optional);
		const char *race = final ? "OXIDE FINAL" : "OXIDE 1";
		if (ctr_cfg.goal_oxide == AP_OXIDE_GOAL_DISABLED) { snprintf(label, ls, "%s", race); snprintf(value, vs, "OFF"); break; }
		if (final) { snprintf(label, ls, "%s%s", race, optional ? " (OPTIONAL)" : ""); }
		else
		{
			const int need = ctr_cfg.boss_req[AP_XROUTE_OXIDE].count;
			const int have = s_ap.counts[AP_IDX_KEY];
			snprintf(label, ls, "%s%s  KEYS %d/%d", race, optional ? " (OPT)" : "", have < need ? have : need, need);
		}
		if (!ap_net_boss_won_known()) { snprintf(value, vs, "SYNCING"); break; }
		const bool won = final ? s_ap.oxide.final || ap_net_final_won() : !!(ap_net_boss_won_bits() & AP_BOSS_WON_OXIDE_FIRST);
		struct AdventureGarageView garage = {.level = -1};
		HostGarage(GEM_STONE_VALLEY, &garage);
		if (won) { snprintf(value, vs, "WON"); }
		else if (final && s_ap.goalSent && ctr_cfg.goal_oxide == AP_OXIDE_GOAL_FINAL) { snprintf(value, vs, "GOAL MET"); }
		else if (!final && garage.final) { snprintf(value, vs, "SKIPPED"); }
		else { snprintf(value, vs, "%s", garage.final == final && garage.available && garage.enterable ? "OPEN" : "LOCKED"); }
		break;
	}
	case 6:
	{
		const ctr_content_bosses *b = ap_content_plan_bosses();
		const char *name;
		const int have = HostRelicProgress(&name);
		snprintf(label, ls, "FINAL - %s", name);
		if (ctr_cfg.goal_oxide == AP_OXIDE_GOAL_DISABLED || b->final_count <= 0) { snprintf(value, vs, "OFF"); }
		else { snprintf(value, vs, "%d/%d", have, b->final_count); }
		break;
	}
	default:
	{
		const int boss = i - 7, hub = boss + 1;
		const int index = AP_WumpaShopHubOfLevel(N_SANITY_BEACH + boss);
		if ((unsigned)boss >= AP_BOSS_WON_BOSS_COUNT || (unsigned)index >= len(s_summaryHubs)) { return; }
		const char *racer = HostHiddenNode(AP_CONTENT_GARAGE_CUP_PAD + boss) ? NULL : ArchipelagoKart_RacerName(ap_content_plan_bosses()->opponent[boss]);
		snprintf(label, ls, "%s - %s", s_summaryHubs[index], racer ? racer : "BOSS");
		struct AdventureGarageView garage = {.level = -1};
		HostGarage(N_SANITY_BEACH + boss, &garage);
		struct AdventureUnlockProgress rule;
		if (!ap_net_boss_won_known()) { snprintf(value, vs, "SYNCING"); }
		else if (ap_net_boss_won_bits() & AP_BOSS_WON_BIT(boss)) { snprintf(value, vs, "WON"); }
		else if (!garage.available) { snprintf(value, vs, "UNAVAILABLE"); }
		else if (!APHub_Open(hub, -1)) { APHub_GateLine(hub, value, vs, true); }
		else if (!garage.enterable && HostGarageRequirements(N_SANITY_BEACH + boss, &rule) && rule.owned < rule.needed)
		{
			snprintf(label, ls, "%s - %s", racer ? racer : "BOSS", APHub_GarageItem(boss));
			snprintf(value, vs, "%d/%d", rule.owned, rule.needed);
		}
		else { snprintf(value, vs, "%s", !garage.enterable ? "LOCKED" : garage.complete ? "NO WIN" : "OPEN"); }
		break;
	}
	}
}

static void APHub_ShopLine(int h, char *label, int ls, char *value, int vs)
{
	const int slots = ArchipelagoShop_Count(h);
	const int hub = AP_WumpaShopHubLevel(h) - GEM_STONE_VALLEY;
	int sold = 0, price = INT_MAX, unlock = INT_MAX;
	snprintf(label, ls, "%s", s_summaryHubs[h]);
	if (!ap_net_wumpa_ready()) { snprintf(value, vs, "SYNCING"); return; }
	for (int i = 0; i < slots; ++i)
	{
		const AP_WumpaShopSlot *slot = &ctr_wumpa_shop.slot[h][i];
		if (HostChecked(slot->code) || ap_net_wumpa_bought(slot->code)) { sold++; }
		else if (slot->unlock > ap_net_wumpa_lifetime())
		{
			if (slot->unlock < unlock) { unlock = slot->unlock; }
		}
		else if (slot->price < price) { price = slot->price; }
	}
	snprintf(label, ls, "%s  %d/%d", s_summaryHubs[h], sold, slots);
	if (sold == slots) { snprintf(value, vs, "CLEARED"); }
	else if (!APHub_Open(hub, -1)) { APHub_GateLine(hub, value, vs, true); }
	else if (ap_net_wumpa_pending()) { snprintf(value, vs, "SYNCING"); }
	else if (price == INT_MAX) { snprintf(value, vs, "BANK %d", unlock); }
	else if (price > ap_net_wumpa_balance()) { snprintf(value, vs, "NEED %lld", price - ap_net_wumpa_balance()); }
	else { snprintf(value, vs, "FROM %d", price); }
}

static int APHub_WumpaFirst(void)
{
	return (AP_WumpaBankingActive(&ctr_wumpa_shop) ? 2 : 0) + (AP_WumpaShopUsable(&ctr_wumpa_shop) ? AP_FT_HUBS : 0);
}

// The check behind a row of the Wumpa page, 0 for the bank and the shops.
static int64_t APHub_WumpaCode(int row)
{
	int fruit;
	const int64_t *checks = ap_content_plan_wumpa_checks(&fruit);
	row -= APHub_WumpaFirst();
	return row < 0 || row > fruit ? 0 : row < fruit ? checks[row] : ap_content_plan_checks()->wumpa_global;
}

int APHub_Summary(int page, int i, char *label, int labelSize, char *value, int valueSize)
{
	if (label && labelSize > 0) { label[0] = 0; }
	if (value && valueSize > 0) { value[0] = 0; }
	if (!APHub_Live() || (unsigned)page > 2) { return 0; }
	int n = 0, bank = 0, shops = 0, fruit = 0;
	if (page == 0) { n = 7 + (ap_content_plan_bosses()->present ? AP_BOSS_WON_BOSS_COUNT : 0); }
	else if (page == 1)
	{
		bank = AP_WumpaBankingActive(&ctr_wumpa_shop) ? 2 : 0;
		shops = AP_WumpaShopUsable(&ctr_wumpa_shop) ? AP_FT_HUBS : 0;
		ap_content_plan_wumpa_checks(&fruit);
		n = bank + shops + fruit + (ap_content_plan_checks()->wumpa_global > 0);
	}
	else
	{
		APHub_UpdateTallies();
		n = 1 + AP_FT_HUBS + !!s_summary.weapons.total + !!s_summary.hits.total +
		    !!s_summary.boxes.total + !!s_summary.shops.total + !!s_summary.other.total;
	}
	if (i < 0 || i >= n || !label || !value || labelSize <= 0 || valueSize <= 0) { return n; }
	if (page == 0) { APHub_GoalLine(i, label, labelSize, value, valueSize); }
	else if (page == 1)
	{
		if (i < bank)
		{
			snprintf(label, labelSize, "%s", i ? "LIFETIME BANKED" : "AVAILABLE WUMPA");
			if (!ap_net_wumpa_ready()) { snprintf(value, valueSize, "SYNCING"); }
			else { snprintf(value, valueSize, "%lld", i ? ap_net_wumpa_lifetime() : ap_net_wumpa_balance()); }
		}
		else if (i < bank + shops) { APHub_ShopLine(i - bank, label, labelSize, value, valueSize); }
		else
		{
			const int64_t code = APHub_WumpaCode(i);
			const char *name = ap_content_plan_check_title(code);
			snprintf(label, labelSize, "%s", name ? name : "REACH 10 WUMPA");
			snprintf(value, valueSize, "%s", HostChecked(code) ? "DONE" : "UNCHECKED");
		}
	}
	else
	{
		const char *name = "ALL CHECKS";
		struct APHubTally row = {ap_net_location_count() - ap_net_checked_count(), ap_net_location_count()};
		if (i > 0 && i <= AP_FT_HUBS) { name = s_summaryHubs[i - 1]; row = s_summary.hubs[i - 1]; }
		else if (i > AP_FT_HUBS)
		{
			int extra = i - AP_FT_HUBS - 1;
			if (s_summary.weapons.total && extra-- == 0) { name = "WEAPON CHECKS"; row = s_summary.weapons; }
			else if (s_summary.hits.total && extra-- == 0) { name = "HIT CHECKS"; row = s_summary.hits; }
			else if (s_summary.boxes.total && extra-- == 0) { name = "AP BOX SUBTOTAL"; row = s_summary.boxes; }
			else if (s_summary.shops.total && extra-- == 0) { name = "SHOP SUBTOTAL"; row = s_summary.shops; }
			else { name = "OTHER CHECKS"; row = s_summary.other; }
		}
		snprintf(label, labelSize, "%s", name);
		snprintf(value, valueSize, "%d/%d LEFT", row.left, row.total);
	}
	return n;
}

bool APHub_CanSave(void)
{
	return APHub_Here() >= 0 && !APHub_RouteBusy() && !APHub_Pending() &&
	       sdata->Loading.stage == LOAD_IDLE && !(GAME_TRACKER->gameMode1 & (LOADING | GAME_CUTSCENE | END_OF_RACE));
}

bool APHub_Travel(int hub)
{
	if (!APHub_Live() || APHub_Here() < 0 || APHub_RouteBusy() || APHub_Pending() ||
	    !AP_FTBegin(&s_travel, hub, APHub_TravelKeys(hub), false)) { return false; }
	s_moveEpoch = ap_content_plan_epoch();
	return true;
}

bool APHub_Launch(int hub, int physical, int activity)
{
	struct APHubRow row;
	if (APHub_Here() < 0 || APHub_RouteBusy() || APHub_Pending() ||
	    !APHub_Row(hub, physical, activity, &row) || !row.launch) { return false; }
	if (!AP_TLBegin(&s_start, APHub_Here(), hub, physical, row.destination, activity, -1)) { return false; }
	s_moveEpoch = ap_content_plan_epoch();
	return true;
}

static bool APHub_Gate(void)
{
	struct APHubRow row;
	return APHub_Row(s_start.hub, s_start.physical, s_start.activity, &row) && row.launch && row.destination == s_start.dest;
}

static bool APHub_Idle(void)
{
	struct GameTracker *g = GAME_TRACKER;
	return APHub_Here() >= 0 && !APHub_RouteBusy() && sdata->Loading.stage == LOAD_IDLE &&
	       !(g->gameMode1 & (PAUSE_ALL | LOADING | GAME_CUTSCENE | END_OF_RACE)) &&
	       !(g->gameMode2 & (GAME_MODE2_VEH_FREEZE_MASK | SPAWN_AT_BOSS)) &&
	       !(g->cameraDC[0].flags & CAMERA_FLAG_TRANSITION_AWAY) &&
	       !(g->drivers[0]->stepFlagSet & (COLL_STEP_TRIGGER_HUB_LEVEL_ID_MASK | COLL_STEP_TRIGGER_HUB_SWAP_NOW_MASK)) &&
	       !g->bool_AdvHub_NeedToSwapLEV && !sdata->queueLength && sdata->queueReady && !sdata->load_inProgress &&
	       !sdata->AkuAkuHintState && !sdata->pause_state && !sdata->ptrActiveMenu && !sdata->ptrDesiredMenu;
}

static bool APHub_ApplySelection(int previous, enum ArchipelagoKartResult result)
{
	if (result != AP_KART_RELOAD) { return result == AP_KART_UNCHANGED; }
	struct Driver *d = GAME_TRACKER->drivers[0];
	char line[128];
	snprintf(line, sizeof line, "[AP TRACE] kart reload hub=%d old=%d new=%d pending_voice=%d\n",
	         GAME_TRACKER->levelID, previous, ArchipelagoKart_Racer(), sdata->Voiceline2.first != NULL);
	AP_LogLine(line);
	// A line queued in the hub can otherwise play as the previous racer in the next race.
	Voiceline_StopAll();
	s_swapLevel = GAME_TRACKER->levelID;
	s_swapPosition = (SVec3){d->posCurr.x >> 8, (d->posCurr.y >> 8) + 0x80, d->posCurr.z >> 8};
	s_swapHeading = d->rotCurr.y;
	MainRaceTrack_RequestLoad(s_swapLevel);
	return true;
}

bool APHub_Select(int racer)
{
	if (APHub_Pending() || !APHub_Live()) { return false; }
	int previous = ArchipelagoKart_Racer();
	return APHub_ApplySelection(previous, ArchipelagoKart_Apply(racer));
}

bool APHub_SelectLook(int racer, int look)
{
	if (APHub_Pending() || !APHub_Live()) { return false; }
	int previous = ArchipelagoKart_Racer();
	return APHub_ApplySelection(previous, ArchipelagoKart_ApplyLook(racer, look));
}

void APHub_Tick(void)
{
	if (s_swapLevel >= 0)
	{
		if (sdata->Loading.stage == LOAD_IDLE) { s_swapLevel = -1; }
		return;
	}
	if (!APHub_Pending())
	{
		int racer = ArchipelagoKart_PendingRacer();
		if (racer >= 0 && APHub_Idle()) { APHub_Select(racer); }
		return;
	}
	if (!APHub_Live() || s_moveEpoch != ap_content_plan_epoch()) { APHub_Reset(); return; }
	int here = APHub_Here(), move = 0, target = -1;
	bool hold = !APHub_Idle();
	if (s_start.stage)
	{
		if (AP_TLFrame(&s_start, here, hold, hold || APHub_Gate())) { APHub_Reset(); return; }
		if (!hold && AP_TLWantsLoad(&s_start)) { target = s_start.hub; }
	}
	else
	{
		if (AP_FTFrame(&s_travel, here, hold, APHub_TravelKeys(s_travel.hub), 1, 0, 0, &move)) { APHub_Reset(); return; }
		if (move) { target = s_travel.hub; }
	}
	if (target >= 0)
	{
		s_landing = target;
		MainRaceTrack_RequestLoad(GEM_STONE_VALLEY + target);
	}
}

bool APHub_TakeGarage(void)
{
	if (!AP_TLGarageArrives(&s_start, APHub_Here()) || !APHub_Idle() || !APHub_Gate()) { return false; }
	s_landing = -1;
	AP_TLTaken(&s_start);
	return true;
}

bool APHub_TakePad(int pad, const int *position, struct Driver *driver)
{
	if (s_start.stage != AP_TL_ARRIVE || !AP_TLPadArrives(&s_start, APHub_Here(), pad, s_start.dest) ||
	    !APHub_Idle() || !APHub_Gate() || !APHub_Choose(s_start.hub, pad, s_start.activity, false)) { return false; }
	int point[3], ground;
	AP_TLKartOnPad(position, driver->posCurr.y, driver->quadBlockHeight, point, &ground);
	driver->posCurr.x = driver->posPrev.x = point[0];
	driver->posCurr.y = driver->posPrev.y = point[1];
	driver->posCurr.z = driver->posPrev.z = point[2];
	driver->quadBlockHeight = ground;
	s_landing = -1;
	for (int i = 0; i < 3; ++i) { driver->instSelf->matrix.t[i] = point[i] >> 8; }
	AP_TLTaken(&s_start);
	return true;
}

bool APHub_Spawn(struct Level *level, int levelID, SVec3 *bottom, s16 *heading)
{
	if (s_swapLevel >= 0)
	{
		int expected = s_swapLevel;
		s_swapLevel = -1;
		if (levelID != expected) { return false; }
		*bottom = s_swapPosition;
		*heading = s_swapHeading;
		return true;
	}
	if (s_landing < 0 || levelID != GEM_STONE_VALLEY + s_landing) { return false; }
	int hub = s_landing;
	s_landing = -1;
	if (!level || !APHub_Live() || s_moveEpoch != ap_content_plan_epoch() || !APHub_Open(hub, -1))
	{
		APHub_Reset();
		return false;
	}
	if (s_travel.stage) { AP_FTReset(&s_travel); }
	if (s_start.stage == AP_TL_LOADING && s_start.hub == hub && s_start.physical >= 0 && APHub_Gate())
	{
		for (struct Thread *t = GAME_TRACKER->threadBuckets[WARPPAD].thread; t; t = t->siblingThread)
		{
			if (!t->object || !t->inst || !t->inst->instDef || ((struct WarpPad *)t->object)->levelID != s_start.physical) { continue; }
			const int *pos = t->inst->matrix.t;
			*bottom = (SVec3){pos[0], pos[1] + 0x80, pos[2]};
			*heading = t->inst->instDef->rot.y;
			return true;
		}
	}
	for (unsigned i = 0; i < level->numInstances; ++i)
	{
		const struct InstDef *obj = &level->ptrInstDefs[i];
		if (obj->modelID != STATIC_SAVEOBJ) { continue; }
		int pos[] = {obj->pos.x, obj->pos.y, obj->pos.z}, out[3], facing, angle = obj->rot.y;
		if (!AP_FT_HubDropOverride(hub, out, &facing))
		{
			AP_FT_Landing(pos, MATH_Cos(angle), -MATH_Sin(angle), out);
			facing = AP_FT_Facing(angle);
		}
		*bottom = (SVec3){out[0], out[1] + 0x80, out[2]};
		*heading = (s16)facing;
		return true;
	}
	return false;
}
