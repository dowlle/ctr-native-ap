// Part of ArchipelagoSession.c. What the tracker says about each check: done,
// in logic or not, what it misses and where it can be done.
#include <stdlib.h>
#include <ap_tracker_checks.h>
#include <ap_tracker_requirements.h>

static const char *const s_checkRacers[CTR_CFG_HIT_CHARACTER_COUNT] = {
	"CRASH", "CORTEX", "TINY", "COCO", "N. GIN", "DINGODILE", "POLAR", "PURA",
	"PINSTRIPE", "PAPU PAPU", "RIPPER ROO", "KOMODO JOE", "N. TROPY", "PENTA PENGUIN", "FAKE CRASH", "NITROS OXIDE",
};

static int TrackerLogic(int64_t code) { return AP_LocationLogicState(code); }

static enum APHubCheckState TrackerCheckState(int64_t code)
{
	if (code <= 0 || !ap_net_location_exists(code)) { return AP_CHECK_ABSENT; }
	if (HostChecked(code)) { return AP_CHECK_DONE; }
	const int logic = TrackerLogic(code);
	return logic == 0 ? AP_CHECK_OUT : logic == 1 ? AP_CHECK_IN : AP_CHECK_UNKNOWN;
}

// Every hub row asks each frame. The counts only change with a received item, a check or a boss win.
static int APHub_NodeState(int node, bool open, const int64_t *codes, int count)
{
	static struct { unsigned generation; AP_TrackerCheckCount checks; } cache[AP_CONTENT_GARAGE_CUP_PAD + AP_FT_HUBS];
	if ((unsigned)node >= len(cache)) { return AP_TRACKER_NODE_EMPTY; }
	const unsigned generation = AP_PadRedrawGen();
	if (cache[node].generation != generation)
	{
		AP_TrackerCheckCount checks = {0};
		const AP_TrackerCheckSource source = {HostChecked, TrackerLogic};
		for (int i = 0; i < count; ++i) { AP_TrackerCheckAdd(&checks, codes[i], source); }
		cache[node].checks = checks;
		cache[node].generation = generation;
	}
	return AP_TrackerNodeState(open, cache[node].checks, s_ap.options.partialPads);
}

static int64_t TrackerNodeCode(int hub, int physical, int index)
{
	int count;
	const int node = APHub_Node(hub, physical);
	const int64_t *codes = node < 0 ? NULL : ap_content_plan_tracker_locations(node, &count);
	return codes && index >= 0 && index < count ? codes[index] : 0;
}

// Global logic can include a race the player can unlock on this visit.
// In the pad list the race must actually be selectable now.
static const char *TrackerModeGate(int physical, int64_t code)
{
	const ctr_content_pad *pad = physical < 0 ? NULL : ap_content_plan_pad(physical);
	if (!pad || pad->cup || pad->crystal || code <= 0) { return NULL; }
	int mode = -1;
	if (code == pad->perfect_location) { mode = AP_CONTENT_MODE_RELIC; }
	if (code == pad->ctr_location) { mode = AP_CONTENT_MODE_CTR; }
	for (int k = 0; k < 3; ++k)
	{
		if (code == pad->relic_locations[k]) { mode = AP_CONTENT_MODE_RELIC; }
		if (code == pad->letter_locations[k]) { mode = AP_CONTENT_MODE_CTR; }
	}
	if (mode < 0 || ap_content_mode_slot(pad, mode) < 0 || ap_content_mode_open(pad, mode, s_ap.counts, HostChecked))
	{
		return NULL;
	}
	if (ap_content_mode_slot(pad, mode) > 0 && !ap_content_first_race_won(pad, HostChecked))
	{
		return pad->ctr_first && pad->trophy_location > 0 ? "WIN THE RACE FIRST" : "WIN THE FIRST EVENT";
	}
	return "CHECK THE PAD REQUIREMENTS";
}

enum APHubCheckState APHub_CheckState(int hub, int physical, int index)
{
	const int64_t code = TrackerNodeCode(hub, physical, index);
	const enum APHubCheckState state = TrackerCheckState(code);
	return state == AP_CHECK_IN && TrackerModeGate(physical, code) ? AP_CHECK_OUT : state;
}

struct TrackerEntry { int source, group; };

static int TrackerCompare(const void *a, const void *b)
{
	const struct TrackerEntry *left = a, *right = b;
	return left->group == right->group ? left->source - right->source : left->group - right->group;
}

// Only the visible list is ordered. Resolve every action back to its original
// plan index, including reports. Preserve the author's order within each group.
static int TrackerIndex(int hub, int physical, int index, enum APHubFamily family)
{
	static struct TrackerEntry *rows;
	static int capacity, cachedNode = -1, size;
	static enum APHubFamily cachedFamily;
	static uint64_t epoch;
	static unsigned generation;
	const int node = APHub_Node(hub, physical);
	if (node < 0 || index < 0) { return -1; }
	const unsigned current = AP_PadRedrawGen();
	const uint64_t plan = ap_content_plan_epoch();
	if (node != cachedNode || cachedFamily != family || generation != current || epoch != plan)
	{
		int count;
		const int64_t *ids = ap_content_plan_tracker_locations(node, &count);
		if (!ids || count <= 0) { return -1; }
		if (count > capacity)
		{
			struct TrackerEntry *next = (size_t)count > SIZE_MAX / sizeof(*rows) ? NULL :
			                            realloc(rows, (size_t)count * sizeof(*rows));
			if (!next)
			{
				// Low memory still permits browsing the original list.
				for (int i = 0; i < count; ++i)
				{
					if (APHub_Family(ids[i]) == family && index-- == 0) { return i; }
				}
				return -1;
			}
			rows = next;
			capacity = count;
		}
		size = 0;
		for (int i = 0; i < count; ++i)
		{
			if (APHub_Family(ids[i]) != family) { continue; }
			const enum APHubCheckState state = APHub_CheckState(hub, physical, i);
			const int group = state == AP_CHECK_IN ? 0 : state == AP_CHECK_DONE ? 2 : 1;
			rows[size++] = (struct TrackerEntry){i, group};
		}
		qsort(rows, size, sizeof(*rows), TrackerCompare);
		cachedNode = node;
		cachedFamily = family;
		generation = current;
		epoch = plan;
	}
	return index < size ? rows[index].source : -1;
}

int APHub_LocalIndex(int hub, int physical, int index)
{
	return TrackerIndex(hub, physical, index, AP_HUB_LOCAL);
}

int APHub_HitIndex(int hub, int physical, int index)
{
	return TrackerIndex(hub, physical, index, AP_HUB_HIT);
}

// Hit titles contain room names. Reuse the Rivals page's visibility rule,
// including its numbering when the room reserves a surprise finalist.
const char *APHub_HitLabel(int hub, int physical, int index)
{
	const int64_t code = TrackerNodeCode(hub, physical, index);
	if (APHub_Family(code) != AP_HUB_HIT) { return NULL; }
	if (APHidden_Check(APHub_Node(hub, physical), code)) { return "HIDDEN CHECK"; }
	if (code >= AP_CUSTOM_RACER_ITEM_BASE)
	{
		int number = 0;
		for (int i = 0; i < ctr_cfg.custom_racer_count + ctr_cfg.custom_rival_count; ++i)
		{
			const struct ctr_custom_racer *custom = ArchipelagoKart_Custom(AP_CUSTOM_RACER_FIRST + i);
			if (!custom || custom->surprise) { continue; }
			if (custom->rival_only) { ++number; }
			if (ctr_cfg.custom_racer_item[i] != code) { continue; }
			if (HostCustomReady(i)) { return ap_content_plan_check_title(code); }
			if (!custom->rival_only) { return "HIT CUSTOM RACER"; }
			static char masked[32];
			snprintf(masked, sizeof(masked), "HIT RIVAL %d", number);
			return masked;
		}
		return "HIDDEN CHECK";
	}
	return ap_content_plan_check_title(code);
}

void APHub_CheckReason(int hub, int physical, int index, char *line, int size)
{
	line[0] = 0;
	const int64_t code = TrackerNodeCode(hub, physical, index);
	const enum APHubCheckState state = TrackerCheckState(code);
	if (state == AP_CHECK_IN)
	{
		const char *gate = TrackerModeGate(physical, code);
		if (gate) { snprintf(line, size, "%s", gate); }
	}
	if (state != AP_CHECK_OUT) { return; }
	const ctr_content_pad *pad = physical >= 0 ? ap_content_plan_pad(physical) : NULL;
	const AP_WinLogicEnv env = StakesEnv();
	const char *racers[AP_RACER_MAX];
	memcpy(racers, s_checkRacers, sizeof(s_checkRacers));
	for (int i = 0; i < env.custom_racers + env.custom_rivals; ++i) { racers[AP_CUSTOM_RACER_FIRST + i] = ap_content_plan_custom_racers(&(int){0})[i].name; }
	AP_TrackerLogicReason(&ctr_win_logic, &env, (long)code, racers, pad ? pad->letter_items : NULL, line, size);
}

static int TrackerRoute(int64_t code, int node, int route, char *line, int size);

int APHub_HitRoute(int hub, int physical, int index, int route, char *line, int size)
{
	const int64_t code = TrackerNodeCode(hub, physical, index);
	return TrackerRoute(APHub_Family(code) == AP_HUB_HIT ? code : 0, APHub_Node(hub, physical), route, line, size);
}

int APHub_CheckRoute(int hub, int physical, int index, int route, char *line, int size)
{
	const int64_t code = TrackerNodeCode(hub, physical, index);
	return TrackerRoute(APHub_Family(code) == AP_HUB_LOCAL ? code : 0, APHub_Node(hub, physical), route, line, size);
}

int APHub_Route(int page, int index, int route, char *line, int size, enum APHubCheckState *state)
{
	line[0] = 0;
	*state = AP_CHECK_ABSENT;
	if (!APHub_Live()) { return 0; }
	int64_t code = 0;
	if (page == AP_ROUTES_HINTS)
	{
		APNetHint hint;
		if (ap_net_hint(index, &hint) && hint.local_check) { code = hint.location; }
	}
	else if (page == AP_ROUTES_WEAPONS && (unsigned)index < 2 * AP_ITEMSANITY_WEAPON_COUNT)
	{
		code = AP_ItemsanityLocationCode(0, 0) + index;
	}
	else { code = APHub_WumpaCode(index); }
	*state = TrackerCheckState(code);
	return TrackerRoute(code, -1, route, line, size);
}

// Start with the entrance that opened the target list and cycle every
// route, including additional legs of the same cup, in room order.
static int TrackerRouteIndex(const ctr_tracker_route *routes, int count, int node, int route)
{
	int index = (route % count + count) % count;
	if (node < 0) { return index; }
	for (int first = 0; first < count; ++first)
	{
		if (routes[first].node == node) { return (first + index) % count; }
	}
	return index;
}

// "N. SANITY BEACH / TURBO TRACK / CUP NAME, LEG 2"
static int TrackerRoute(int64_t code, int node, int route, char *line, int size)
{
	line[0] = 0;
	int count = 0;
	const ctr_tracker_route *routes = code > 0 ? ap_content_plan_routes(code, &count) : NULL;
	if (!routes || count <= 0) { return 0; }
	const ctr_tracker_route *r = &routes[TrackerRouteIndex(routes, count, node, route)];
	// On the page of a hidden pad the other ways to a check would name the pad's track.
	if (HostHiddenNode(r->node) || HostHiddenLeg(r->node, r->leg) || (node >= 0 && APHidden_Check(node, code)))
	{
		snprintf(line, size, "HIDDEN");
		return count;
	}
	const bool garage = r->node >= AP_CONTENT_GARAGE_CUP_PAD;
	const ctr_content_pad *pad = garage ? NULL : ap_content_plan_pad(r->node);
	const int boss = r->node - AP_CONTENT_GARAGE_CUP_PAD;
	const int level = pad ? pad->hub : boss == 4 ? GEM_STONE_VALLEY : N_SANITY_BEACH + boss;
	if (level < GEM_STONE_VALLEY || level > CITADEL_CITY || (!garage && !pad)) { return 0; }
	int used = snprintf(line, size, "%s / %s", LANG_GetString(GAME_LEVEL_METADATA[level].name_LNG),
	                    APHub_Entrance(garage ? AP_HUB_GARAGE : r->node));
	if (pad && pad->cup && used >= 0 && used < size)
	{
		const char *title = pad->room_title[0] ? pad->room_title : pad->display_name;
		if (r->leg) { snprintf(line + used, size - used, " / %s, LEG %d", title, r->leg); }
		else { snprintf(line + used, size - used, " / %s", title); }
	}
	return count;
}

int APHub_ItemRow(int index, char *label, int labelSize, char *value, int valueSize, enum APHubCheckState *state)
{
	static const char *const names[AP_ITEM_INDEX_COUNT] = {
		"TROPHY", "SAPPHIRE RELIC", "GOLD RELIC", "PLATINUM RELIC",
		"RED TOKEN", "GREEN TOKEN", "BLUE TOKEN", "YELLOW TOKEN", "PURPLE TOKEN",
		"RED GEM", "GREEN GEM", "BLUE GEM", "YELLOW GEM", "PURPLE GEM", "KEY",
	};
	static const char *const chains[] = {"BOOST", "TOP SPEED", "ACCELERATION", "TURNING"};
	static const char *const ranks[] = {"VERY LOW", "LOW", "MEDIUM", "HIGH", "VERY HIGH"};
	*state = AP_CHECK_ABSENT;
	int count = AP_ITEM_INDEX_COUNT;
	if (index < 0) { index = INT_MAX; }
	if (index < count)
	{
		const int owned = APHub_ItemCount(index);
		snprintf(label, labelSize, "%s", names[index]);
		snprintf(value, valueSize, "%d", owned);
		if (owned) { *state = AP_CHECK_DONE; }
	}
	for (int i = 0; i < (int)len(chains); ++i)
	{
		bool perRacer;
		const int rank = ArchipelagoKart_Received(i - 1, &perRacer);
		if (rank < 0) { continue; }
		if (index == count)
		{
			snprintf(label, labelSize, "%s%s", chains[i], perRacer ? " (THIS RACER)" : "");
			snprintf(value, valueSize, "%s", i ? ranks[rank < 4 ? rank : 4] : ArchipelagoKart_BoostName(rank));
			if (rank) { *state = AP_CHECK_DONE; }
		}
		++count;
	}
	for (int i = 0; i < 2; ++i)
	{
		char name[48], text[48];
		bool held;
		if (!ArchipelagoKart_TreeRow(i, name, sizeof(name), text, sizeof(text), &held)) { continue; }
		if (index == count)
		{
			snprintf(label, labelSize, "%s", name);
			snprintf(value, valueSize, "%s", text);
			if (held) { *state = AP_CHECK_DONE; }
		}
		++count;
	}
	if (ctr_cfg.relic_boxes.levels > 0)
	{
		if (index == count)
		{
			snprintf(label, labelSize, "TIME CRATE UPGRADES");
			snprintf(value, valueSize, "%d/%d", ctr_cfg.relic_boxes.received, ctr_cfg.relic_boxes.levels);
			if (ctr_cfg.relic_boxes.received >= ctr_cfg.relic_boxes.levels) { *state = AP_CHECK_DONE; }
		}
		++count;
	}
	return count;
}

int APHub_WeaponRow(int index, char *label, int ls, char *value, int vs, enum APHubCheckState *state)
{
	static const char *const weapons[AP_ITEMSANITY_WEAPON_COUNT] = {
		"TURBO", "BOMB", "MISSILE", "TNT/NITRO", "BEAKER", "SHIELD BUBBLE", "MASK", "CLOCK", "WARPBALL", "BOMB X3", "MISSILE X3",
	};
	const int count = APHub_Live() && s_ap.weapons.enabled ? 2 * AP_ITEMSANITY_WEAPON_COUNT : 0;
	if ((unsigned)index >= (unsigned)count) { return count; }
	static const char *const words[] = {"OUT OF LOGIC", "IN LOGIC", "UNKNOWN", "DONE", "NO CHECK"};
	*state = TrackerCheckState(AP_ItemsanityLocationCode(0, 0) + index);
	snprintf(label, ls, "USE %s%s%s", weapons[index / 2], index & 1 ? " JUICED" : "", s_ap.weapons.owned[index / 2] ? "" : " (NOT OWNED)");
	snprintf(value, vs, "%s", words[*state]);
	return count;
}

// Only advertise a revisit when both the pad and an unfinished check are available.
static bool TrackerRevisit(int id, const ctr_content_pad *pad)
{
	if (!ap_content_mode_open(pad, AP_CONTENT_MODE_CTR, s_ap.counts, HostChecked)) { return false; }
	int required;
	const int ready = HostLettersReady(pad, &required);
	bool useful = ready >= required && TrackerCheckState(pad->ctr_location) == AP_CHECK_IN;
	for (int k = 0; k < 3; ++k)
	{
		if (HostLetterAvailable(pad, k) && TrackerCheckState(pad->letter_locations[k]) == AP_CHECK_IN) { useful = true; }
	}
	if (!useful) { return false; }
	struct AdventurePadView view = {0};
	HostView(pad->hub, id, &view);
	return view.enterable && HostCanLoad(id);
}

int APHub_Guide(struct APHubGuide *guide, enum APGuideKind kind, bool filtered)
{
	if (!APHub_Live()) { guide->valid = false; return 0; }
	const unsigned generation = AP_PadRedrawGen();
	const uint64_t epoch = ap_content_plan_epoch();
	if (guide->valid && guide->kind == kind && guide->filtered == filtered &&
	    guide->generation == generation && guide->epoch == epoch) { return guide->count; }
	*guide = (struct APHubGuide){.valid = true, .kind = kind, .filtered = filtered, .generation = generation, .epoch = epoch};
	if (kind == AP_GUIDE_RIVALS)
	{
		_Static_assert(AP_CUSTOM_RACER_MAX <= len(guide->ids), "Rival list must fit every room");
		for (int i = 0; i < ctr_cfg.custom_rival_count && guide->count < (int)len(guide->ids); ++i)
		{
			const int racer = AP_CUSTOM_RACER_FIRST + ctr_cfg.custom_racer_count + i;
			const struct ctr_custom_racer *custom = ArchipelagoKart_Custom(racer);
			if (!custom || custom->surprise) { continue; }
			guide->ids[guide->count++] = racer;
			guide->joined += ArchipelagoKart_RivalJoined(racer);
		}
		return guide->count;
	}
	for (int id = 0; id <= 104; ++id)
	{
		const ctr_content_pad *pad = ap_content_plan_pad(id);
		if (!pad || !pad->occupied || pad->cup || pad->crystal) { continue; }
		const int mode = kind == AP_GUIDE_LETTERS ? AP_CONTENT_MODE_CTR : AP_CONTENT_MODE_RELIC;
		if (ap_content_mode_slot(pad, mode) < 0 || (filtered && !TrackerRevisit(id, pad))) { continue; }
		guide->ids[guide->count++] = id;
	}
	return guide->count;
}

static const char *TrackerHitStatus(int racer)
{
	const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
	if (!hit || !hit->enabled) { return ""; }
	const int custom = racer - AP_CUSTOM_RACER_FIRST;
	long code;
	if ((unsigned)racer < CTR_CFG_HIT_CHARACTER_COUNT) { code = hit->locations[racer]; }
	else if (custom >= 0 && custom < ctr_cfg.custom_racer_count + ctr_cfg.custom_rival_count)
	{
		code = ctr_cfg.custom_racer_item[custom];
	}
	else { return ""; }
	static const char *const words[] = {"HIT: OUT OF LOGIC", "HIT: IN LOGIC", "HIT: UNKNOWN", "HIT: DONE", ""};
	return words[TrackerCheckState(code)];
}

static void TrackerRivalRow(int id, int index, char *label, int ls, char *value, int vs, char *detail, int ds)
{
	const bool joined = ArchipelagoKart_RivalJoined(id);
	const bool visible = joined && HostCustomReady(id - AP_CUSTOM_RACER_FIRST);
	if (visible) { snprintf(label, ls, "%s", ArchipelagoKart_RacerName(id)); }
	else { snprintf(label, ls, "RIVAL %d", index + 1); }
	snprintf(value, vs, "%s", joined ? "JOINED" : "LOCKED");
	if (ds > 0)
	{
		const char *hit = visible ? TrackerHitStatus(id) : "";
		snprintf(detail, ds, "%s%sRACE OPPONENTS ONLY", hit, *hit ? "   " : "");
	}
}

bool APHub_GuideRow(const struct APHubGuide *guide, int index, char *label, int ls, char *value, int vs, char *detail, int ds)
{
	if (!APHub_Live() || !guide->valid || (unsigned)index >= (unsigned)guide->count) { return false; }
	const int id = guide->ids[index];
	if (guide->kind == AP_GUIDE_RIVALS)
	{
		TrackerRivalRow(id, index, label, ls, value, vs, detail, ds);
		return true;
	}
	const ctr_content_pad *pad = ap_content_plan_pad(id);
	if (!pad) { return false; }
	const char *entrance = APHub_Where(id);
	const bool hidden = HostHiddenNode(id);
	snprintf(label, ls, "%s", hidden ? entrance : pad->room_title[0] ? pad->room_title : pad->display_name);
	if (guide->kind == AP_GUIDE_LETTERS)
	{
		char glyph[3];
		const char *cells[3];
		const bool won = pad->ctr_location > 0 && HostChecked(pad->ctr_location);
		for (int i = 0; i < 3; ++i)
		{
			glyph[i] = hidden ? "123"[i] : ap_content_letter_glyph(pad, i);
			const int64_t code = pad->letter_locations[i];
			const int mode = ap_content_plan_checks()->lettersanity;
			const int state = code > 0 ? (HostChecked(code) ? 2 : 1) : 0;
			const AP_TrackerLetterCell cell = AP_TrackerLetterCellPure(mode, state, HostLetterAvailable(pad, i));
			if (mode && !cell.letter) { cells[i] = "-"; }
			else if (cell.tick || (!state && won)) { cells[i] = "OK"; }
			else { cells[i] = cell.locked ? "WAIT" : "GET"; }
		}
		snprintf(value, vs, "%c %s %c %s %c %s", glyph[0], cells[0], glyph[1], cells[1], glyph[2], cells[2]);
		snprintf(detail, ds, "TOKEN %s   %s", APHub_TokenStatus(pad), entrance);
	}
	else
	{
		char times[3][16];
		const char *tiers[4];
		for (int k = 0; k < 4; ++k)
		{
			const int64_t code = k == 3 ? pad->perfect_location : pad->relic_locations[k];
			tiers[k] = code <= 0 ? "-" : HostChecked(code) ? "+" : "?";
			if (k == 3) { continue; }
			const int ticks = ap_xroute_relic_target(&s_io, pad, k);
			if (hidden || ticks <= 0) { strcpy(times[k], "-"); }
			else { snprintf(times[k], sizeof(times[k]), "%d:%02d.%02d", ticks / 57600, ticks / 960 % 60, (ticks % 960) * 100 / 960); }
		}
		snprintf(value, vs, "S%s G%s P%s ALL%s", tiers[0], tiers[1], tiers[2], tiers[3]);
		snprintf(detail, ds, "S %s  G %s  P %s   ALL = PERFECT   %s", times[0], times[1], times[2], entrance);
	}
	return true;
}

void APHub_RacerDetail(int racer, char *line, int size)
{
	int used = snprintf(line, size, "%s", TrackerHitStatus(racer));
	for (int pad = 0, listed = 0; pad <= 104 && used >= 0 && used < size; ++pad)
	{
		const ctr_content_pad *p = ap_content_plan_pad(pad);
		if (!p || !p->occupied || p->racer_lock != racer) { continue; }
		used += snprintf(line + used, size - used, "%s%s", listed++ ? ", " : used ? "  NEEDED AT " : "NEEDED AT ",
		                 HostHiddenNode(pad) ? APHub_Where(pad) : p->room_title[0] ? p->room_title : p->display_name);
	}
}
