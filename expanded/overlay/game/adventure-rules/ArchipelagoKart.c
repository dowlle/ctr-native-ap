#include <common.h>
#include "AdventureSession.h"
#include "ArchipelagoKart.h"
#include "ArchipelagoRoster.h"
#include "ArchipelagoSession.h"
#include <game/custom-characters/character_adventure.h>
#include <game/custom-characters/character_skins.h>
#include <game/Vehicle/VehPhysForce.h>
#include <game/Vehicle/VehCommon.h>
#include <platform/archipelago_card.h>
#include <ap_capability.h>
#include <ap_item_aliases.h>
#include <ap_race_stats_logic.h>
#include <ap_charstatrow.h>
#include <ap_stat_ladder.h>
#include <ap_stat_select_logic.h>
#include <ap_editstat_rank_logic.h>
#include <ap_net.h>
#include <ap_progression_ids.h>
#include <ap_retro_fueled_logic.h>
#include <ap_content_plan.h>
#include <ap_seedcfg.h>
#include <ap_traps.h>
#include <ap_turbogrant_logic.h>
#include <string.h>

enum
{
	AP_KART_NONE = -1,
	AP_KART_STATS_PROGRESSIVE = 1,
	AP_KART_STATS_EDITABLE = 2,
	AP_KART_OWNER_PER_RACER = 2,
	AP_KART_RETAIL_CLASSES = CUSTOM_MAX,
};

// Racer items arrive in the AP world's roster order, not by character ID.
// Same mapping as AP_CAP_ROSTER_CHARACTER, whose source is not linked here.
CTR_STATIC_ASSERT(AP_CARD_RACERS == AP_RACER_MAX);
static const u8 s_roster[] = {
	CRASH_BANDICOOT, COCO_BANDICOOT, POLAR, PURA, NEO_CORTEX, N_TROPY, RIPPER_ROO, PAPU_PAPU,
	KOMODO_JOE, PINSTRIPE, DINGODILE, TINY_TIGER, N_GIN, FAKE_CRASH, NITROS_OXIDE, PENTA_PENGUIN,
};
CTR_STATIC_ASSERT(len(s_roster) == AP_CHARACTER_ITEM_COUNT);
CTR_STATIC_ASSERT(AP_CHARACTER_ITEM_COUNT == NITROS_OXIDE + 1);
CTR_STATIC_ASSERT(AP_CHARACTER_ITEM_COUNT == AP_ROSTER_RETAIL);

static struct
{
	// Received items. The transport admits one room until the slot is closed.
	bool unlocked[AP_RACER_MAX];
	int boostMode, statsMode;
	bool blueFire;
	AP_BoostTree tree;
	// Shared row 0, then engine racer ID + 1. The slides stay on this machine.
	struct
	{
		int received[AP_CAP_CHAIN_COUNT];
		int slideItems, fireItems;
		int selected[AP_CAP_CHAIN_COUNT];
		int slides;
	} limits[1 + AP_RACER_MAX];
	unsigned limitRevision;
	// Copied at binding so a dropped connection cannot change the kart mid-race.
	unsigned long long room;
	int starter, forcedClass, statSource;
	bool classPerRacer, needsUnlock, pentaMax;
	int edits[AP_NET_STATS_MAX];
	unsigned editRevision;
	int racer;
	int lender; // the player's own racer while a locked pad seats another, or none
	struct APRoster roster;
	const struct ctr_custom_racer *customs;
	struct APRosterParent parents[AP_CUSTOM_RACER_MAX];
	const ctr_content_skin *skins; // filler items of the room
	int skinCount;
	bool skinHeld[AP_SKIN_MAX];
	// Local to the AP session. Never send a skin or its base to the server.
	char looks[AP_RACER_MAX][NATIVE_CHARACTER_TEXT_BYTES];
	// Server copy of the choice.
	bool live;
	unsigned revision;
	int stored;  // last racer the server reported, or none
	int unsaved; // our own write until the server echoes it, or none
	int constants; // the trap and ranks in the driver's constants, KartConstants
} s_kart;

static bool ValidRacer(int racer)
{
	return racer >= 0 && racer < s_kart.roster.count;
}

static const struct ctr_custom_racer *CustomRacer(int racer)
{
	return ValidRacer(racer) && racer >= AP_ROSTER_RETAIL ? &s_kart.customs[racer - AP_ROSTER_RETAIL] : NULL;
}

const struct ctr_custom_racer *ArchipelagoKart_Custom(int racer)
{
	const int custom = racer - AP_CUSTOM_RACER_FIRST;
	return s_kart.customs && custom >= 0 && custom < ctr_cfg.custom_racer_count + ctr_cfg.custom_rival_count ? &s_kart.customs[custom] : NULL;
}

const char *ArchipelagoKart_CustomName(const char *identity)
{
	for (int i = AP_CUSTOM_RACER_FIRST; identity[0] && ArchipelagoKart_Custom(i); ++i)
	{
		if (!strcmp(ArchipelagoKart_Custom(i)->id, identity)) { return ArchipelagoKart_Custom(i)->name; }
	}
	return NULL;
}

int ArchipelagoKart_EngineRacer(int racer)
{
	const struct ctr_custom_racer *custom = ArchipelagoKart_Custom(racer);
	return custom ? custom->base : racer;
}

// Each stat package holds a shared row, then one row for each racer.
static int KartStatValues(void)
{
	return (1 + s_kart.roster.count) * AP_CAP_CHAIN_COUNT;
}

void ArchipelagoKart_Reset(void)
{
	memset(&s_kart, 0, sizeof(s_kart));
}

// What the items give a racer, before the player lowers anything.
static AP_BoostState KartOwnedBoost(int racer)
{
	const int own = 1 + racer;
	const AP_BoostTree *tree = &s_kart.tree;
	return AP_BoostTreeState(tree, s_kart.boostMode, s_kart.blueFire,
	                         s_kart.limits[s_kart.boostMode == AP_CAP_MODE_PER_CHARACTER ? own : 0].received[AP_CAP_CHAIN_BOOST],
	                         s_kart.limits[tree->slides == AP_BT_PER_RACER ? own : 0].slideItems,
	                         s_kart.limits[tree->fire_tree == AP_BT_PER_RACER ? own : 0].fireItems);
}

// The first copy unlocks, every later one is a Boost rank.
static void ReceiveCombined(int racer)
{
	if (racer != ctr_cfg.starting_character && !s_kart.unlocked[racer]) { s_kart.unlocked[racer] = true; }
	else { s_kart.limits[1 + racer].received[AP_CAP_CHAIN_BOOST]++; }
}

// What the newest copy of a combined item did, for the message about it.
bool ArchipelagoKart_CombinedText(long long item, char *text, int size)
{
	const long long slot = item - AP_COMBINED_RACER_ITEM_FIRST;
	int racer = slot >= 0 && slot < AP_COMBINED_RACER_ITEM_COUNT ? s_roster[slot] : AP_KART_NONE;
	for (int i = 0; i < ctr_cfg.custom_racer_count; ++i)
	{
		if (item == ctr_cfg.custom_racer_item[i] + AP_CUSTOM_RACER_ITEM_COMBINED) { racer = AP_CUSTOM_RACER_FIRST + i; }
	}
	// The same short names as the other upgrades, so what it brought still fits the line.
	const char *name = racer < 0 ? NULL : racer < AP_CUSTOM_RACER_FIRST ? AP_ALIAS_RACER[slot] : ArchipelagoKart_RacerName(racer);
	if (!name) { return false; }
	int *copies = &s_kart.limits[1 + racer].received[AP_CAP_CHAIN_BOOST];
	const AP_BoostState now = KartOwnedBoost(racer);
	const bool first = *copies == 0;
	*copies -= !first;
	const AP_BoostState before = KartOwnedBoost(racer);
	*copies += !first;
	if (first) { snprintf(text, size, "%s UNLOCKED", name); }
	else if (now.slides > before.slides && now.level == before.level) { snprintf(text, size, "%s GETS SLIDE BOOST %d", name, now.slides); }
	else { snprintf(text, size, "%s GETS %s", name, AP_BoostTierName(&s_kart.tree, AP_BoostStateTier(now))); }
	return true;
}

void ArchipelagoKart_Receive(long long item)
{
	if (item < AP_ITEM_BASE) { return; }
	if (item >= AP_SKIN_ITEM_FIRST && item < AP_SKIN_ITEM_FIRST + AP_SKIN_MAX) { s_kart.skinHeld[item - AP_SKIN_ITEM_FIRST] = true; return; }
	const long long slot = item - AP_ITEM_BASE - AP_CHARACTER_ITEM_FIRST_INDEX;
	const long long combined = item - AP_COMBINED_RACER_ITEM_FIRST;
	if (slot >= 0 && slot < AP_CHARACTER_ITEM_COUNT)
	{
		s_kart.unlocked[s_roster[slot]] = true;
	}
	if (combined >= 0 && combined < AP_COMBINED_RACER_ITEM_COUNT) { ReceiveCombined(s_roster[combined]); return; }
	for (int i = 0; i < ctr_cfg.custom_racer_count + ctr_cfg.custom_rival_count; ++i)
	{
		const long long offset = item - ctr_cfg.custom_racer_item[i];
		if (offset < 0 || offset >= AP_CUSTOM_RACER_ITEM_STRIDE) { continue; }
		int *received = s_kart.limits[1 + AP_ROSTER_RETAIL + i].received;
		if (offset == AP_CUSTOM_RACER_ITEM_UNLOCK || offset == AP_CUSTOM_RACER_ITEM_RIVAL) { s_kart.unlocked[AP_ROSTER_RETAIL + i] = true; }
		else if (offset == AP_CUSTOM_RACER_ITEM_COMBINED) { ReceiveCombined(AP_ROSTER_RETAIL + i); }
		else if (offset == AP_CUSTOM_RACER_ITEM_BOOST) { received[AP_CAP_CHAIN_BOOST]++; }
		else if (offset == AP_CUSTOM_RACER_ITEM_SLIDES) { s_kart.limits[1 + AP_ROSTER_RETAIL + i].slideItems++; }
		else if (offset == AP_CUSTOM_RACER_ITEM_FIRE) { s_kart.limits[1 + AP_ROSTER_RETAIL + i].fireItems++; }
		else if (offset >= AP_CUSTOM_RACER_ITEM_STATS && offset < AP_CUSTOM_RACER_ITEM_STATS + AP_CS_UI_ROWS)
		{
			received[AP_CAP_CHAIN_TOP_SPEED + offset - AP_CUSTOM_RACER_ITEM_STATS]++;
		}
		return;
	}
	// A shared line, then one per racer in roster order.
	const long long slides = item - AP_SLIDE_ITEM_SHARED, fire = item - AP_FIRE_ITEM_SHARED;
	if (slides >= 0 && slides <= AP_CHARACTER_ITEM_COUNT) { s_kart.limits[slides ? 1 + s_roster[slides - 1] : 0].slideItems++; return; }
	if (fire >= 0 && fire <= AP_CHARACTER_ITEM_COUNT) { s_kart.limits[fire ? 1 + s_roster[fire - 1] : 0].fireItems++; return; }
	const long long block = item - AP_ITEM_BASE - AP_CAPABILITY_PC_ITEM_FIRST_INDEX;
	const long long shared = item - AP_ITEM_BASE - AP_CAPABILITY_ITEM_FIRST_INDEX;
	if (shared >= 0 && shared < AP_CAPABILITY_ITEM_COUNT) { s_kart.limits[0].received[shared]++; }
	else if (block >= 0 && block < AP_CAPABILITY_PC_ITEM_COUNT)
	{
		s_kart.limits[1 + s_roster[block / AP_CAP_CHAIN_COUNT]].received[block % AP_CAP_CHAIN_COUNT]++;
	}
}

static void Bind(unsigned long long room)
{
	CustomCharacter_PrepareLibrary();
	int customs;
	s_kart.customs = ap_content_plan_custom_racers(&customs);
	s_kart.skins = ap_content_plan_skins(&s_kart.skinCount);
	customs = ctr_cfg.custom_racer_count; // the rivals-only ones are no choice of the player
	for (int i = 0; i < customs; ++i)
	{
		snprintf(s_kart.parents[i].identity, sizeof(s_kart.parents[i].identity), "%s", s_kart.customs[i].id);
		s_kart.parents[i].fallback = s_kart.customs[i].base;
	}
	// The plan has refused duplicates. An ID that is a retail name is the generator's error.
	if (!APRoster_Bind(&s_kart.roster, s_kart.parents, (size_t)customs, CustomCharacter_GetBaseID))
	{
		APRoster_Bind(&s_kart.roster, NULL, 0, CustomCharacter_GetBaseID);
	}
	memset(s_kart.looks, 0, sizeof(s_kart.looks));
	s_kart.room = room;
	s_kart.starter = ctr_cfg.starting_character;
	s_kart.forcedClass = ctr_cfg.starting_stat_class;
	s_kart.statSource = ctr_cfg.stat_source;
	s_kart.classPerRacer = ctr_cfg.stat_owner == AP_KART_OWNER_PER_RACER;
	s_kart.needsUnlock = ctr_cfg.character_unlocks != 0;
	s_kart.pentaMax = ctr_cfg.penta_stats == 1;
	s_kart.boostMode = ctr_cfg.boost_mode;
	s_kart.statsMode = ctr_cfg.stats_mode;
	s_kart.blueFire = ctr_cfg.boost_blue_fire != 0;
	s_kart.tree = ctr_cfg.boost_tree;
	for (int i = 0; i < (int)len(s_kart.limits); ++i)
	{
		memset(s_kart.limits[i].received, 0, sizeof(s_kart.limits[i].received));
		for (int chain = 0; chain < AP_CAP_CHAIN_COUNT; ++chain) { s_kart.limits[i].selected[chain] = AP_SS_FOLLOW; }
		s_kart.limits[i].slides = AP_SS_FOLLOW;
		s_kart.limits[i].slideItems = s_kart.limits[i].fireItems = 0;
	}
	s_kart.limitRevision = 0;
	memset(s_kart.edits, 0, sizeof(s_kart.edits));
	s_kart.racer = s_kart.starter;
	s_kart.lender = AP_KART_NONE;
	s_kart.live = false;
	s_kart.stored = AP_KART_NONE;
	s_kart.unsaved = AP_KART_NONE;
}

static void KartConstants(void);

// The player's own limits live with the room, in the native client's package:
// one row for shared items, then the racers in item order, four chains each.
static bool KartStoresLimits(void)
{
	return s_kart.boostMode != AP_CAP_MODE_OFF || s_kart.statsMode != AP_CAP_MODE_OFF;
}

static int *KartWireLimit(int index)
{
	const int row = index / AP_CAP_CHAIN_COUNT;
	return &s_kart.limits[!row ? 0 : row <= AP_ROSTER_RETAIL ? 1 + s_roster[row - 1] : row].selected[index % AP_CAP_CHAIN_COUNT];
}
CTR_STATIC_ASSERT(AP_NET_STATSELECT_COUNT == (1 + AP_CHARACTER_ITEM_COUNT) * AP_CAP_CHAIN_COUNT);

static void KartRestoreLimits(void)
{
	int stored[AP_NET_STATS_MAX];
	const unsigned revision = ap_net_statselect_revision();
	if (revision == s_kart.limitRevision || !ap_net_statselect_known(stored, KartStatValues())) { return; }
	s_kart.limitRevision = revision;
	for (int i = 0; i < KartStatValues(); ++i) { *KartWireLimit(i) = stored[i]; }
}

static void KartStoreLimits(void)
{
	int stored[AP_NET_STATS_MAX];
	for (int i = 0; i < KartStatValues(); ++i) { stored[i] = *KartWireLimit(i); }
	ap_net_statselect_set(stored, KartStatValues());
}

void ArchipelagoKart_Frame(void)
{
	if (!AdventureSession_HasPadHost())
	{
		ArchipelagoKart_Reset();
		return;
	}
	KartConstants();
	const unsigned long long room = ArchipelagoSession_Room();
	if (!room)
	{
		s_kart.live = false;
		return;
	}
	if (s_kart.room != room) { Bind(room); }
	if (!s_kart.live)
	{
		// Each connection needs its own subscription. The call may seed the
		// starting racer locally, which is not a choice stored by the player.
		s_kart.live = true;
		if (ArchipelagoKart_Rule() == AP_KART_CHOICE) { ap_net_editstats_subscribe(); }
		if (KartStoresLimits()) { ap_net_statselect_subscribe(); }
		ap_net_character_subscribe(s_kart.starter);
		s_kart.revision = ap_net_character_revision();
		// The connection may have dropped before the last choice was stored.
		if (s_kart.unsaved != AP_KART_NONE) { ap_net_character_set(s_kart.unsaved); }
	}
	if (ArchipelagoKart_Rule() == AP_KART_CHOICE && s_kart.editRevision != ap_net_editstats_revision() &&
	    ap_net_editstats_known(s_kart.edits, KartStatValues()))
	{
		s_kart.editRevision = ap_net_editstats_revision();
		s_kart.constants = -1;
		KartConstants();
	}
	if (KartStoresLimits()) { KartRestoreLimits(); }
	const unsigned revision = ap_net_character_revision();
	int stored;
	if (revision == s_kart.revision || !ap_net_character_known(&stored)) { return; }
	s_kart.revision = revision;
	// Until our own write comes back, an older reply must not undo it.
	if (s_kart.unsaved != AP_KART_NONE && stored != s_kart.unsaved) { return; }
	s_kart.unsaved = AP_KART_NONE;
	s_kart.stored = stored;
}

enum ArchipelagoRacerState ArchipelagoKart_RacerState(int racer)
{
	if (!s_kart.room || !ValidRacer(racer)) { return AP_RACER_INVALID; }
	if (racer == s_kart.starter) { return AP_RACER_AVAILABLE; }
	if (AP_RacerOutsideTeam(ctr_cfg.racer_team, racer)) { return AP_RACER_OUTSIDE; }
	if (s_kart.needsUnlock && !s_kart.unlocked[racer]) { return AP_RACER_LOCKED; }
	if (racer < AP_CUSTOM_RACER_FIRST && ctr_cfg.surprise_racers & (1u << racer)) { return AP_RACER_LOCKED; }
	return AP_RACER_AVAILABLE;
}

bool ArchipelagoKart_RivalJoined(int racer)
{
	const int rival = racer - AP_CUSTOM_RACER_FIRST - ctr_cfg.custom_racer_count;
	// Teammates never race against each other.
	if (rival < 0) { return !ctr_cfg.racer_team && racer >= AP_CUSTOM_RACER_FIRST && ArchipelagoKart_RacerState(racer) == AP_RACER_AVAILABLE; }
	return s_kart.room && rival < ctr_cfg.custom_rival_count && s_kart.unlocked[racer];
}

const char *ArchipelagoKart_RacerName(int racer)
{
	const struct ctr_custom_racer *custom = ArchipelagoKart_Custom(racer);
	return custom ? custom->name : ValidRacer(racer) ? LANG_GetString(GAME_CHARACTER_METADATA[racer].name_LNG_long) : NULL;
}

// The room names its racers. Installed models never add or reorder one.
int ArchipelagoKart_RosterCount(void)
{
	return s_kart.roster.count;
}

int ArchipelagoKart_TeamStarter(void)
{
	return s_kart.room && ctr_cfg.racer_team ? s_kart.starter : -1;
}

// A skin the room hands out stays away until its item arrives.
static bool KartSkinLocked(const char *identity)
{
	for (int i = 0; i < s_kart.skinCount; ++i)
	{
		if (!strcmp(s_kart.skins[i].id, identity)) { return !s_kart.skinHeld[i]; }
	}
	return false;
}

// Use Expanded's own family membership and library ordering. A standalone
// character (including a skin with a missing parent) never joins this list.
static int KartLooks(int racer, int *equipped)
{
	const enum ArchipelagoRacerState state = ArchipelagoKart_RacerState(racer);
	if (state == AP_RACER_INVALID) { return 0; }
	if (state != AP_RACER_AVAILABLE) { return 1; }
	int count = 1;
	const struct ctr_custom_racer *own = CustomRacer(racer);
	const int active = CustomCharacter_ActiveCount();
	for (int i = 0; i < active; ++i)
	{
		const struct NativeCharacterMetadata *entry = CustomCharacter_AvailableEntry(i);
		int retail;
		const struct NativeCharacterMetadata *custom;
		if (!NativeCharacterLibrary_SkinParent(entry, &retail, &custom) ||
		    (own ? !custom || strcmp(custom->identity, own->id) : custom || retail != racer) || KartSkinLocked(entry->identity)) { continue; }
		if (equipped && !strcmp(entry->identity, s_kart.looks[racer])) { *equipped = count; }
		count++;
	}
	return count;
}

int ArchipelagoKart_LookCount(int racer)
{
	return KartLooks(racer, NULL);
}

int ArchipelagoKart_LookIndex(int racer)
{
	int index = 0;
	if (ValidRacer(racer) && s_kart.looks[racer][0]) { KartLooks(racer, &index); }
	return index;
}

const char *ArchipelagoKart_Look(int racer, int index, struct CharacterReference *out)
{
	if (out) { *out = (struct CharacterReference){.baseID = -1}; }
	const enum ArchipelagoRacerState state = ArchipelagoKart_RacerState(racer);
	if (state == AP_RACER_INVALID || index < 0) { return NULL; }
	if (index == 0)
	{
		struct APRosterChoice own;
		if (out && APRoster_Resolve(&s_kart.roster, racer, NULL, &own))
		{
			// The caller keeps the reference, so the name comes from the library.
			const struct NativeCharacterMetadata *art = own.identity[0] ? NativeCharacterLibrary_Find(own.identity) : NULL;
			*out = (struct CharacterReference){.baseID = own.baseID, .identity = art ? art->identity : NULL};
		}
		return ArchipelagoKart_RacerName(racer);
	}
	if (state != AP_RACER_AVAILABLE) { return NULL; }
	const struct ctr_custom_racer *own = CustomRacer(racer);
	const struct NativeCharacterMetadata *parent = own ? CustomCharacter_FindPlayable(own->id) : NULL;
	if (own && !parent) { return NULL; }
	const int family = own ? CustomCharacter_CustomFamily(parent) : racer;
	const struct NativeCharacterMetadata *entry;
	for (int i = 0; (entry = CustomCharacter_FamilySkin(family, i)) && (KartSkinLocked(entry->identity) || --index); ++i) {}
	struct APRosterChoice choice;
	if (!entry || !APRoster_Resolve(&s_kart.roster, racer, entry->identity, &choice) || choice.art != AP_ROSTER_SKIN)
	{
		return NULL;
	}
	if (out) { *out = (struct CharacterReference){.baseID = choice.baseID, .identity = entry->identity}; }
	return entry->name;
}

int ArchipelagoKart_Racer(void)
{
	return s_kart.room ? s_kart.racer : AP_KART_NONE;
}

int ArchipelagoKart_ResumeRacer(int saved)
{
	if (!s_kart.room) { return AP_KART_NONE; }
	s_kart.racer = ArchipelagoKart_RacerState(saved) == AP_RACER_AVAILABLE ? saved : s_kart.starter;
	s_kart.lender = AP_KART_NONE;
	return s_kart.racer;
}

int ArchipelagoKart_PendingRacer(void)
{
	return s_kart.live && s_kart.stored != s_kart.racer &&
	               ArchipelagoKart_RacerState(s_kart.stored) == AP_RACER_AVAILABLE
	           ? s_kart.stored : AP_KART_NONE;
}

enum ArchipelagoKartRule ArchipelagoKart_Rule(void)
{
	switch (s_kart.statSource)
	{
	case AP_KART_STATS_PROGRESSIVE:
		return s_kart.statsMode == AP_CAP_MODE_SHARED_GLOBAL || s_kart.statsMode == AP_CAP_MODE_PER_CHARACTER ? AP_KART_RANKS : AP_KART_FIXED;
	case AP_KART_STATS_EDITABLE: return AP_KART_CHOICE;
	default: return AP_KART_FIXED;
	}
}


int ArchipelagoKart_Class(int racer)
{
	if (!s_kart.room || !ValidRacer(racer)) { return AP_KART_NONE; }
	const struct ctr_custom_racer *custom = CustomRacer(racer);
	const int own = custom ? custom->klass : GAME_CHARACTER_METADATA[racer].engineID;
	switch (ArchipelagoKart_Rule())
	{
	case AP_KART_CHOICE: return own;
	case AP_KART_FIXED:
		if (ctr_cfg.team_class[racer]) { return ctr_cfg.team_class[racer] - 1; }
		if (racer == PENTA_PENGUIN && s_kart.pentaMax) { return CUSTOM_MAX; }
		// The option counts from one, in enum EngineClass order.
		if (racer == s_kart.starter && s_kart.forcedClass >= 1 && s_kart.forcedClass <= AP_KART_RETAIL_CLASSES)
		{
			return s_kart.forcedClass - 1;
		}
		return own;
	case AP_KART_RANKS: return own;
	}
	return own;
}

// Both the menu and the driver use AP's four retail anchors.
// Expanded's extra CUSTOM_MAX column never participates in this ladder.
static int StatOffset(int row)
{
	static const int offsets[] = {SPEED_CLASS_STAT_OFFSET, ACCEL_CLASS_STAT_OFFSET, TURN_RATE_OFFSET};
	return offsets[row];
}

static int StatValue(int racer, int row, const struct MetaPhys *meta, int base, int direction, int *rank)
{
	int values[AP_EDITRANK_COUNT];
	for (int i = 0; i < AP_EDITRANK_COUNT; ++i) { values[i] = AP_StatLadderValue(meta->value, i); }
	int index = AP_CharStatRow_ToStat(row) + (s_kart.classPerRacer ? 4 * (1 + racer) : 0);
	int stored = s_kart.edits[index];
	int current = base;
	if (ArchipelagoKart_Rule() == AP_KART_CHOICE)
	{
		current = s_kart.classPerRacer ? AP_EditRank_Snap(values, base + stored) : AP_EditRank_GlobalValue(values, stored, base);
		if (direction)
		{
			current = AP_EditRank_Step(values, current, direction);
			s_kart.edits[index] = s_kart.classPerRacer ? current - base : AP_EditRank_GlobalStore(values, current);
			s_kart.constants = -1;
			ap_net_editstats_set(s_kart.edits, KartStatValues());
		}
	}
	*rank = AP_EditRank_Nearest(values, current);
	return current;
}

static int KartLimitStep(int *selection, int ceiling, int direction)
{
	if (direction)
	{
		if (!s_kart.live || ArchipelagoSession_Room() != s_kart.room || !ap_net_doors_ready()) { return -1; }
		const int next = AP_StatSel_Step(*selection, ceiling, direction);
		if (next == *selection) { return -1; }
		*selection = next;
	}
	return AP_StatSel_Applied(*selection, ceiling);
}

// The rank a racer has on one chain, from their start and from the items.
static int KartOwnedRank(int racer, int chain)
{
	if (chain == AP_CAP_CHAIN_BOOST) { return AP_BoostStateTier(KartOwnedBoost(racer)); }
	const int owned = s_kart.limits[s_kart.statsMode == AP_CAP_MODE_PER_CHARACTER ? 1 + racer : 0].received[chain] +
	                  ctr_cfg.start_rank[racer][chain - AP_CAP_CHAIN_TOP_SPEED];
	return owned < AP_CAP_STAT_COPIES ? owned : AP_CAP_STAT_COPIES;
}

// The rank a racer drives on one chain: what the items unlock, or less when the
// player chose so. An upgrade lifts a kart that was at its limit.
static int KartRankFor(int racer, int chain, int direction)
{
	const int mode = chain == AP_CAP_CHAIN_BOOST ? s_kart.boostMode : s_kart.statsMode;
	const int row = mode == AP_CAP_MODE_PER_CHARACTER ? 1 + racer : 0;
	const int rank = KartLimitStep(&s_kart.limits[row].selected[chain], KartOwnedRank(racer, chain), direction);
	if (direction && rank >= 0) { KartStoreLimits(); }
	return rank;
}

int ArchipelagoKart_Received(int row, bool *perRacer)
{
	const bool boost = row < 0;
	const int mode = boost ? s_kart.boostMode : s_kart.statsMode;
	*perRacer = mode == AP_CAP_MODE_PER_CHARACTER;
	if (!s_kart.room || mode == AP_CAP_MODE_OFF || !ValidRacer(s_kart.racer)) { return -1; }
	return KartOwnedRank(s_kart.racer, boost ? AP_CAP_CHAIN_BOOST : AP_CAP_CHAIN_TOP_SPEED + row);
}

const char *ArchipelagoKart_BoostName(int tier)
{
	return AP_BoostTierName(&s_kart.tree, tier);
}

int ArchipelagoKart_ReportTier(int tier)
{
	return tier < AP_BR_FIRE ? tier : AP_BoostTierEveryPad(&s_kart.tree, tier) ? AP_BR_FIRE : AP_BR_USF;
}

bool ArchipelagoKart_TreeRow(int row, char *label, int labelSize, char *value, int valueSize, bool *held)
{
	const AP_BoostTree *tree = &s_kart.tree;
	const bool slides = row == 0;
	const int mode = slides ? tree->slides : tree->fire_tree;
	if (!s_kart.room || !ValidRacer(s_kart.racer) || mode == 0) { return false; }
	const bool perRacer = mode == AP_BT_PER_RACER || (mode == AP_BT_WITH_BOOST && s_kart.boostMode == AP_CAP_MODE_PER_CHARACTER);
	const AP_BoostState state = KartOwnedBoost(s_kart.racer);
	const int used = slides ? state.slides : state.stage;
	const int most = slides ? AP_BoostTreeSlides(tree) : AP_BoostTreeStages(tree, s_kart.blueFire);
	int owned = slides ? s_kart.limits[perRacer ? 1 + s_kart.racer : 0].slideItems : s_kart.limits[perRacer ? 1 + s_kart.racer : 0].fireItems;
	if (mode == AP_BT_WITH_BOOST) { owned = used; }
	if (owned > most) { owned = most; }
	*held = owned > 0;
	snprintf(label, labelSize, "%s%s", slides ? "SLIDE BOOSTS" : "BLUE FIRE", perRacer ? " (THIS RACER)" : "");
	// Items that came before the Boost they work with wait for it.
	if (owned > used) { snprintf(value, valueSize, "%d, NEEDS %s", owned, slides ? "BOOST" : "USF"); }
	else if (slides) { snprintf(value, valueSize, "%d OF %d", owned, most); }
	else { snprintf(value, valueSize, "%s", owned ? AP_BoostTierName(tree, AP_BR_USF + owned) : "NONE"); }
	return true;
}

static int KartStatFor(int racer, int row, int direction)
{
	if (!s_kart.room || !ValidRacer(racer) || row < 0 || row >= AP_CS_UI_ROWS) { return -1; }
	// The rows are drawn in chain order: top speed, acceleration, turning.
	if (ArchipelagoKart_Rule() == AP_KART_RANKS) { return KartRankFor(racer, AP_CAP_CHAIN_TOP_SPEED + row, direction); }
	if (direction && (ArchipelagoKart_Rule() != AP_KART_CHOICE || !s_kart.live ||
	    ArchipelagoSession_Room() != s_kart.room || !ap_net_doors_ready())) { return -1; }
	for (int i = 0; i < (int)len(data.metaPhys); ++i)
	{
		const struct MetaPhys *meta = &data.metaPhys[i];
		if (meta->offset != StatOffset(row)) { continue; }
		int rank;
		StatValue(racer, row, meta, meta->value[ArchipelagoKart_Class(racer)], direction, &rank);
		return rank;
	}
	return -1;
}

int ArchipelagoKart_Stat(int row, int direction)
{
	const int rank = KartStatFor(s_kart.racer, row, direction);
	// Refresh the current driver without reloading the race or resetting fire.
	if (direction && rank >= 0) { KartConstants(); }
	return rank;
}

static int KartBoostFor(int racer, int direction)
{
	if (!s_kart.room || !ValidRacer(racer)) { return -1; }
	if (s_kart.boostMode != AP_CAP_MODE_OFF) { return KartRankFor(racer, AP_CAP_CHAIN_BOOST, direction); }
	// Vanilla grants through USF, and the player's limit stays on this machine.
	return KartLimitStep(&s_kart.limits[s_kart.classPerRacer ? 1 + racer : 0].selected[AP_CAP_CHAIN_BOOST], AP_CAP_BOOST_USF, direction);
}

int ArchipelagoKart_Boost(int direction)
{
	return KartBoostFor(s_kart.racer, direction);
}

static int KartSlidesFor(int racer, int boost, int direction)
{
	if (boost < 0 || (direction && boost == AP_CAP_BOOST_NONE)) { return -1; }
	if (boost == AP_CAP_BOOST_NONE) { return 0; }
	const int row = s_kart.classPerRacer ? 1 + racer : 0;
	return KartLimitStep(&s_kart.limits[row].slides, KartOwnedBoost(racer).slides, direction);
}

int ArchipelagoKart_SlideTurbo(int direction)
{
	return KartSlidesFor(s_kart.racer, ArchipelagoKart_Boost(0), direction);
}

void ArchipelagoKart_Preview(int racer, struct ArchipelagoKartPreview *preview)
{
	preview->boost = KartBoostFor(racer, 0);
	preview->slides = KartSlidesFor(racer, preview->boost, 0);
	for (int row = 0; row < (int)len(preview->ranks); ++row)
	{
		preview->ranks[row] = KartStatFor(racer, row, 0);
	}
}

static bool KartLocalDriver(const struct Driver *driver)
{
	return s_kart.room && driver && driver == GAME_TRACKER->drivers[0] &&
	       AP_RaceStats_RoomApplies(GAME_TRACKER->gameMode1, GAME_TRACKER->numPlyrCurrGame) && AdventureSession_HasPadHost();
}

int ArchipelagoKart_SlideLimit(const struct Driver *driver)
{
	if (!KartLocalDriver(driver)) { return AP_KART_RETAIL_SLIDES; }
	const int limit = ArchipelagoKart_SlideTurbo(0);
	return limit < 0 ? 0 : limit;
}

static bool KartBlueFire(const struct Driver *driver)
{
	return KartLocalDriver(driver) && AP_TrapWeakenBoostTier(ArchipelagoKart_Boost(0)) >= AP_CAP_BOOST_BLUEFIRE;
}

bool ArchipelagoKart_KeepsFireCap(const struct Driver *driver)
{
	return AP_RetroFueledShouldKeepFireCap(KartBlueFire(driver), driver->fireSpeedCap, driver->const_SacredFireSpeed);
}

bool ArchipelagoKart_KeepsReserves(const struct Driver *driver, unsigned held)
{
	return AP_RetroFueledShouldKeepReserves(KartBlueFire(driver), (held & BTN_DOWN) != 0, driver->jump_LandingBoost);
}

bool ArchipelagoKart_UTurn(const struct Driver *driver, unsigned held, bool square, bool cross)
{
	return AP_RetroFueledShouldSuppressForcedCross(KartBlueFire(driver), square, (held & BTN_DOWN) != 0, driver->jump_LandingBoost, cross);
}

// Match native AP_CapabilityFireGrant.
bool ArchipelagoKart_FireGrant(const struct Driver *driver, int *reserves, unsigned type, int *fireLevel)
{
	if (!KartLocalDriver(driver)) { return true; }
	const int boost = AP_TrapWeakenBoostTier(ArchipelagoKart_Boost(0));
	const bool pad = (type & TURBO_PAD) && !(type & SUPER_ENGINE);
	if (boost <= AP_CAP_BOOST_NONE && !pad) { return false; }
	if (boost < AP_CAP_BOOST_USF)
	{
		if (*fireLevel > VEH_PHYS_FORCE_TURBO_PAD_FIRE_LEVEL) { *fireLevel = VEH_PHYS_FORCE_TURBO_PAD_FIRE_LEVEL; }
		if (pad && (driver->stepFlagSet & COLL_STEP_TRIGGER_SUPER_TURBO_PAD))
		{
			*reserves = VEH_PHYS_FORCE_TURBO_PAD_RESERVES;
		}
	}
	// Until every pad gives Blue Fire, a normal one only keeps it going.
	const bool fire = AP_BoostTierEveryPad(&s_kart.tree, boost) ||
	                  (boost >= AP_CAP_BOOST_BLUEFIRE && ((driver->stepFlagSet & COLL_STEP_TRIGGER_SUPER_TURBO_PAD) ||
	                                                      (driver->reserves > 0 && driver->fireSpeedCap > driver->const_SacredFireSpeed)));
	if (AP_RetroFueledShouldRewritePad(fire, type, TURBO_PAD, SUPER_ENGINE))
	{
		*reserves = AP_RETRO_FUELED_PAD_RESERVES;
		*fireLevel = AP_RETRO_FUELED_FIRE_LEVEL;
	}
	if (s_kart.boostMode != AP_CAP_MODE_OFF)
	{
		*reserves = AP_TurboGrantClampReserves(driver->reserves, driver->turbo_outsideTimer, *reserves, type);
	}
	return true;
}

// The six stats behind the three chains, as the native client's AP_CAP_STAT_ROWS.
static int KartStatChain(const struct MetaPhys *meta)
{
	switch (meta->offset)
	{
	case SPEED_CLASS_STAT_OFFSET:
	case ACCEL_SPEED_CLASS_STAT_OFFSET: return AP_CAP_CHAIN_TOP_SPEED;
	case ACCEL_CLASS_STAT_OFFSET: return AP_CAP_CHAIN_ACCEL;
	case TURN_RATE_OFFSET:
	case DRIFT_TURN_BASE_OFFSET:
	case TURN_INPUT_DELAY_OFFSET: return AP_CAP_CHAIN_TURNING;
	default: return AP_KART_NONE;
	}
}

// Weakened Kart: speed, acceleration and turning each drop one rank.
static int WeakerValue(const struct MetaPhys *meta, int value)
{
	if (KartStatChain(meta) < 0) { return value; }
	int values[AP_EDITRANK_COUNT];
	for (int rank = 0; rank < AP_EDITRANK_COUNT; ++rank) { values[rank] = AP_StatLadderValue(meta->value, rank); }
	const int rank = AP_EditRank_Nearest(values, value);
	return rank > 0 ? values[rank - 1] : value;
}

int ArchipelagoKart_Physics(int player, const struct MetaPhys *meta, int base)
{
	if (ArchipelagoKart_DriverClass(player) < 0) { return base; }
	const bool weakened = AP_TrapWeakenedActive(GAME_TRACKER->drivers[0]);
	const int chain = KartStatChain(meta);
	if (ArchipelagoKart_Rule() == AP_KART_RANKS && chain >= 0)
	{
		const int rank = KartRankFor(s_kart.racer, chain, 0);
		return AP_StatLadderValue(meta->value, weakened && rank > 0 ? rank - 1 : rank);
	}
	if (ArchipelagoKart_Rule() != AP_KART_CHOICE) { return weakened ? WeakerValue(meta, base) : base; }
	for (int row = 0; row < AP_CS_UI_ROWS; ++row)
	{
		if (meta->offset != StatOffset(row)) { continue; }
		int rank;
		int value = StatValue(s_kart.racer, row, meta, base, 0, &rank);
		if (weakened) { value = WeakerValue(meta, value); }
		int cap = row == 0 ? 0x6400 : row == 1 ? 32767 : 60;
		return value < 0 ? 0 : value > cap ? cap : value;
	}
	return weakened ? WeakerValue(meta, base) : base;
}

// Constants are normally written once, when the kart is made. A trap, an
// upgrade or a new limit writes them again, also in the middle of a race.
static void KartConstants(void)
{
	struct Driver *driver = GAME_TRACKER ? GAME_TRACKER->drivers[0] : NULL;
	const int class = ArchipelagoKart_DriverClass(0);
	int wanted = driver && AP_TrapWeakenedActive(driver);
	if (driver && class >= 0 && ArchipelagoKart_Rule() == AP_KART_RANKS)
	{
		wanted += 2; // a new kart always gets its ranks, also when they are 0
		for (int chain = AP_CAP_CHAIN_TOP_SPEED; chain < AP_CAP_CHAIN_COUNT; ++chain)
		{
			wanted = wanted * AP_CAP_STAT_RANK_COUNT + KartRankFor(s_kart.racer, chain, 0);
		}
	}
	if (wanted == s_kart.constants) { return; }
	// A kart that was made before the loading ended still needs the new values.
	if (driver && class >= 0 && sdata->Loading.stage != LOAD_IDLE) { return; }
	s_kart.constants = wanted;
	if (driver && class >= 0) { VehBirth_SetConstsForClass(driver, class); }
}

// Same idle test as the AP client's hub picker, except that a pause menu may be
// open: the caller's selector lives there. A racer change reloads the hub, which
// would discard a neighbour hub still loading in the background.
static bool HubIdle(void)
{
	const struct GameTracker *gGT = GAME_TRACKER;
	const struct Driver *driver = gGT->drivers[0];
	if ((gGT->gameMode1 & (ADVENTURE_MODE | ADVENTURE_ARENA)) != (ADVENTURE_MODE | ADVENTURE_ARENA) ||
	    (gGT->gameMode1 & (LOADING | GAME_CUTSCENE)) != 0 || gGT->levelID < GEM_STONE_VALLEY || gGT->levelID > CITADEL_CITY ||
	    sdata->Loading.stage != LOAD_IDLE || driver == NULL)
	{
		return false;
	}
	if (sdata->queueLength != 0 || sdata->queueReady == 0 || sdata->load_inProgress != 0 || gGT->bool_AdvHub_NeedToSwapLEV != 0 ||
	    (driver->stepFlagSet & (COLL_STEP_TRIGGER_HUB_LEVEL_ID_MASK | COLL_STEP_TRIGGER_HUB_SWAP_NOW_MASK)) != 0)
	{
		return false;
	}
	// A portal that holds the kart is about to enter its race with this racer.
	return driver->kartState != KS_WARP_PAD && (gGT->gameMode2 & (GAME_MODE2_VEH_FREEZE_MASK | SPAWN_AT_BOSS)) == 0 &&
	       sdata->AkuAkuHintState == 0;
}

enum ArchipelagoKartResult ArchipelagoKart_Check(int racer)
{
	// Ask the session too: it may have dropped or closed since our last frame.
	if (!s_kart.live || ArchipelagoSession_Room() != s_kart.room) { return AP_KART_OFFLINE; }
	if (GAME_TRACKER->numPlyrCurrGame != 1 || sdata->advMultiplayer.numPlayers > ADV_MULTIPLAYER_DEFAULT_PLAYERS)
	{
		return AP_KART_COOP;
	}
	if (ArchipelagoKart_RacerState(racer) != AP_RACER_AVAILABLE) { return AP_KART_BAD_RACER; }
	if (!HubIdle()) { return AP_KART_BUSY; }
	return racer == s_kart.racer ? AP_KART_UNCHANGED : AP_KART_RELOAD;
}

static void StoreRacer(int racer)
{
	s_kart.stored = racer;
	s_kart.unsaved = racer;
	ap_net_character_set(racer);
	// The server owns the choice. The profile copy only feeds the slot list and
	// the next resume, so a failed local write does not undo it.
	APCard_RememberRacer(sdata->advProfileIndex, s_kart.room, racer, ArchipelagoKart_EngineRacer(racer));
}

enum ArchipelagoKartResult ArchipelagoKart_Apply(int racer)
{
	return ArchipelagoKart_ApplyLook(racer, ArchipelagoKart_LookIndex(racer));
}

// Expanded's loader needs the model's real MPK base. Keep the parent
// for AP rules, profile and engine, even on a cross-base skin.
static void SeatRacer(int racer, const struct CharacterReference *look, const struct NativeCharacterMetadata *entry)
{
	s_kart.racer = racer;
	data.characterIDs[0] = (s16)look->baseID;
	CustomCharacter_Select(0, entry);
	if (entry) { sdata->customCharacters[0].engine = ArchipelagoKart_Class(racer); }
}

static void SeatOwnLook(int racer)
{
	struct CharacterReference look;
	if (!ArchipelagoKart_Look(racer, ArchipelagoKart_LookIndex(racer), &look)) { return; }
	SeatRacer(racer, &look, CustomCharacter_FindPlayable(look.identity));
}

void ArchipelagoKart_Seat(void)
{
	SeatOwnLook(s_kart.racer);
	CustomCharacter_CaptureAdventure();
}

// The player's choice, the profile and the server keep their racer meanwhile.
void ArchipelagoKart_Lend(int racer)
{
	if (racer == s_kart.racer || ArchipelagoKart_RacerState(racer) != AP_RACER_AVAILABLE) { return; }
	if (s_kart.lender == AP_KART_NONE) { s_kart.lender = s_kart.racer; }
	SeatOwnLook(racer);
}

void ArchipelagoKart_Return(void)
{
	if (!s_kart.room || s_kart.lender == AP_KART_NONE) { return; }
	const int own = s_kart.lender;
	s_kart.lender = AP_KART_NONE;
	SeatOwnLook(own);
}

enum ArchipelagoKartResult ArchipelagoKart_ApplyLook(int racer, int index)
{
	const enum ArchipelagoKartResult result = ArchipelagoKart_Check(racer);
	if (result != AP_KART_RELOAD && result != AP_KART_UNCHANGED) { return result; }
	struct CharacterReference look;
	if (!ArchipelagoKart_Look(racer, index, &look)) { return AP_KART_BAD_RACER; }
	const struct NativeCharacterMetadata *entry = CustomCharacter_FindPlayable(look.identity);
	if (index && !entry) { return AP_KART_BAD_RACER; }
	const char *identity = index ? entry->identity : ""; // a racer's own art is no skin
	// Keeping the current racer also answers a different one stored elsewhere.
	if (racer != s_kart.racer || (s_kart.stored != AP_KART_NONE && s_kart.stored != racer)) { StoreRacer(racer); }
	if (result == AP_KART_UNCHANGED && !strcmp(s_kart.looks[racer], identity)) { return result; }

	strcpy(s_kart.looks[racer], identity);
	SeatRacer(racer, &look, entry);
	CustomCharacter_CaptureAdventure();
	sdata->advProgress.characterID = (s16)ArchipelagoKart_EngineRacer(racer);
	return AP_KART_RELOAD;
}

int ArchipelagoKart_DriverClass(int player)
{
	if (player != 0 || !s_kart.room || !AdventureSession_HasPadHost() ||
	    !AP_RaceStats_RoomApplies(GAME_TRACKER->gameMode1, GAME_TRACKER->numPlyrCurrGame))
	{
		return AP_KART_NONE;
	}
	return ArchipelagoKart_Class(s_kart.racer);
}
