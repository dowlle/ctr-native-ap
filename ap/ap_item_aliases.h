#ifndef AP_ITEM_ALIASES_H
#define AP_ITEM_ALIASES_H
#ifdef CTR_AP

// Native display aliases for long CTR item names (issue #324).
//
// The transient feed, the race-end ceremony and the podium-rung line all clamp
// the item portion of a notification to 31 visible characters. 41 CTR item
// names exceed that -- every one of them a per-character Progressive Boost or
// Progressive Stats item -- so the racer or capability was getting cut off
// before "FROM", "TO" or the rung reason was appended.
//
// DISPLAY ONLY. This header never touches the canonical Archipelago name, the
// item id, the datapackage, logic or the wire protocol -- it only offers a
// shorter native string a caller may choose to draw instead. Keyed by item id
// (idx = id - AP_ITEM_BASE), the same frozen-id discipline as ap_trap_items.h:
// renaming an item in the apworld does not move its id, and this resolves by id.
//
// Computed, not tabulated: the alias families are systematic (a racer
// qualifier plus a capability suffix, or a letter plus a track name), so the
// same two small lookup tables serve all 64 per-character capability items and
// all letter items instead of hand-writing over a hundred literal rows,
// which is where a copy/paste slip would hide.

#include "ap_cortex_track.h" // AP_CortexLetterItemIndexPure (before ap_items.h: it pulls ap_seedcfg.h, whose
                             // CTR_CFG_LETTER_TRACK_COUNT ap_items.h then defers to)
#include "ap_capability.h" // AP_CAPABILITY_*, AP_CAP_CHAIN_*, AP_CAP_ROSTER_COUNT
#include "ap_boost_tree.h"  // AP_SLIDE_ITEM_*, AP_FIRE_ITEM_*, and the racers' own item numbers
#include "ap_items.h"      // AP_ITEM_BASE, AP_WUMPA_PROGRESSIVE_ITEM_INDEX,
                            // CTR_LETTER_ITEM_FIRST_INDEX, CTR_CFG_LETTER_*
#include "ap_lettersanity.h" // AP_LetterItemIndexToIdentityPure

#include <stdio.h> // snprintf
#include <string.h>

// Racer qualifiers, indexed by WIRE roster slot -- the SAME order as
// ap_capability.c's AP_CAP_ROSTER_CHARACTER (Crash, Coco, Polar, Pura, Cortex,
// Tropy, Roo, Papu, Joe, Pinstripe, Dingodile, Tiny, N. Gin, Fake Crash, Oxide,
// Penta), not an engine character id. Approved wording, issue #324.
static const char *const AP_ALIAS_RACER[AP_CAP_ROSTER_COUNT] = {
	"CRASH", "COCO", "POLAR", "PURA", "CORTEX", "N. TROPY",
	"ROO", "PAPU", "JOE", "PINSTRIPE", "DINGODILE", "TINY",
	"N. GIN", "FAKE CRASH", "OXIDE", "PENTA",
};

// Capability suffix by chain (AP_CAP_CHAIN_BOOST..AP_CAP_CHAIN_TURNING).
// Approved wording, issue #324.
static const char *const AP_ALIAS_CAPABILITY[AP_CAP_CHAIN_COUNT] = {
	"BOOST+", "SPEED+", "ACCEL+", "TURN+",
};
#define AP_ALIAS_SLIDE "SLIDE+"
#define AP_ALIAS_FIRE "BLUE FIRE+"
#define AP_ALIAS_COMBINED "PROGRESSIVE"

// 16 track display names, LevelID-indexed 0..15 -- the same order as
// ap_author.c's s_levelNames / AP_TrophyName's globalBit table, spelled the
// way the pause/ceremony surfaces already spell them (AP_TrophyName).
static const char *const AP_ALIAS_TRACK[16] = {
	"DINGO CANYON",   "DRAGON MINES",   "BLIZZARD BLUFF", "CRASH COVE",
	"TIGER TEMPLE",   "PAPU'S PYRAMID", "ROO'S TUBES",    "HOT AIR SKYWAY",
	"SEWER SPEEDWAY", "MYSTERY CAVES",  "CORTEX CASTLE",  "N. GIN LABS",
	"POLAR PASS",     "OXIDE STATION",  "COCO PARK",      "TINY ARENA",
};

// Letter-slot -> display char, matching ap_hooks.c's AP_LetterUnavailableTouched
// `names[CTR_CFG_LETTER_COUNT] = {'C', 'T', 'R'}` table exactly.
static const char AP_ALIAS_LETTER_CHAR[CTR_CFG_LETTER_COUNT] = {'C', 'T', 'R'};

// Racer short name for a HUD line, keyed by ENGINE character id (issue #362).
//
// DISPLAY ONLY, same discipline as AP_ItemDisplayAlias above -- this never
// touches the engine's own name_LNG_short table, which other, non-AP screens
// still read as-is. It only gives an AP-aware caller the same spelling the
// transient feed and ceremony already use (AP_ALIAS_RACER), instead of the
// engine's short name, which mismatches it for several racers (PENGUIN vs
// PENTA, KOMODO.J vs JOE, N. OXIDE vs OXIDE, DINGO vs DINGODILE, P.STRIPE vs
// PINSTRIPE, N.CORTEX vs CORTEX, F. CRASH vs FAKE CRASH).
//
// Returns NULL for an id AP_CapabilityRosterCharacter's inverse cannot find
// (a modded character or an out-of-range id); the caller keeps its existing
// engine-name fallback in that case.
static inline const char *AP_ItemAliasRacerShortName(int characterID)
{
	int slot;

	for (slot = 0; slot < AP_CAP_ROSTER_COUNT; slot++)
	{
		if (AP_CapabilityRosterCharacter(slot) == characterID)
			return AP_ALIAS_RACER[slot];
	}
	return NULL;
}

// Resolve a raw AP item id to its native display alias (issue #324).
//
// Returns 1 and fills `out` (NUL-terminated, truncated to `cap`) when `item_id`
// is a known aliased CTR identity: a shared-global or per-character
// Progressive capability item, Progressive Starting Wumpa, or a Lettersanity
// letter (retail, Slide Coliseum, Turbo Track, Cortex Vortex). Returns 0 for everything else -- character unlocks, ordinary CTR
// items, traps, an id this build does not recognise, or a cross-game item --
// in which case the caller must keep its existing name-based display path.
static inline int AP_ItemDisplayAlias(long long item_id, char *out, int cap)
{
	long long idx;

	if (!out || cap <= 0)
		return 0;

	idx = item_id - AP_ITEM_BASE;
	if (idx < 0)
		return 0; // below native's item space entirely (e.g. a cross-game id)

	// Powerslide and Blue Fire upgrades: one shared item each, then one for every
	// original racer. The combined items follow the same roster order.
	{
		const long long slide = item_id - AP_SLIDE_ITEM_SHARED, fire = item_id - AP_FIRE_ITEM_SHARED;
		const long long combined = item_id - AP_COMBINED_RACER_ITEM_FIRST;
		if (slide == 0 || fire == 0)
		{
			snprintf(out, (size_t)cap, "%s", fire ? AP_ALIAS_SLIDE : AP_ALIAS_FIRE);
			return 1;
		}
		if ((slide > 0 && slide <= AP_CAP_ROSTER_COUNT) || (fire > 0 && fire <= AP_CAP_ROSTER_COUNT))
		{
			const int isFire = fire > 0;
			snprintf(out, (size_t)cap, "%s %s", AP_ALIAS_RACER[(isFire ? fire : slide) - 1], isFire ? AP_ALIAS_FIRE : AP_ALIAS_SLIDE);
			return 1;
		}
		if (combined >= 0 && combined < AP_COMBINED_RACER_ITEM_COUNT)
		{
			snprintf(out, (size_t)cap, "%s " AP_ALIAS_COMBINED, AP_ALIAS_RACER[combined]);
			return 1;
		}
	}

	if (idx >= AP_CAPABILITY_ITEM_FIRST_INDEX &&
	    idx < AP_CAPABILITY_ITEM_FIRST_INDEX + AP_CAPABILITY_ITEM_COUNT)
	{
		int chain = (int)(idx - AP_CAPABILITY_ITEM_FIRST_INDEX);
		snprintf(out, (size_t)cap, "%s", AP_ALIAS_CAPABILITY[chain]);
		return 1;
	}

	if (idx >= AP_CAPABILITY_PC_ITEM_FIRST_INDEX &&
	    idx < AP_CAPABILITY_PC_ITEM_FIRST_INDEX + AP_CAPABILITY_PC_ITEM_COUNT)
	{
		int block = (int)(idx - AP_CAPABILITY_PC_ITEM_FIRST_INDEX);
		int slot  = block / AP_CAP_CHAIN_COUNT;   // racer-first: slot before chain
		int chain = block % AP_CAP_CHAIN_COUNT;
		snprintf(out, (size_t)cap, "%s %s", AP_ALIAS_RACER[slot], AP_ALIAS_CAPABILITY[chain]);
		return 1;
	}

	if (idx == AP_WUMPA_PROGRESSIVE_ITEM_INDEX)
	{
		snprintf(out, (size_t)cap, "START WUMPA+");
		return 1;
	}

	// Retail (139..186) and trial (194..199) letters share one identity helper, the
	// same one the receive path uses, so a letter family cannot get a short name in
	// one place and a long canonical name in another.
	if (idx >= 0 && idx < 0x10000)
	{
		int level, letter;
		if (AP_LetterItemIndexToIdentityPure((int)idx, &level, &letter))
		{
			const char *track;
			if (level >= 0 && level < 16)
				track = AP_ALIAS_TRACK[level];
			else if (level == 16)
				track = "SLIDE COLISEUM";
			else if (level == 17)
				track = "TURBO TRACK";
			else
				return 0; // fail closed on an unknown track
			snprintf(out, (size_t)cap, "%c: %s", AP_ALIAS_LETTER_CHAR[letter], track);
			return 1;
		}
	}

	// Cortex Vortex letters (schema 15, idx 200..202), spelled as the tracker and
	// pause surfaces spell the track.
	{
		int cvLetter = AP_CortexLetterItemIndexPure(idx);
		if (cvLetter >= 0)
		{
			snprintf(out, (size_t)cap, "%c: CORTEX VORTEX", AP_ALIAS_LETTER_CHAR[cvLetter]);
			return 1;
		}
	}

	// Custom-track letters are not aliased by number: only their name knows the
	// track. AP_ItemDisplayAliasNamed shortens them.

	return 0; // character unlocks (123..138), ordinary items, traps, unknown ids
}

// "Letter C (Toasty Terrace)" is "C: Toasty Terrace", like the retail letters. A
// glyph can be any letter or digit. Returns 0 for a name of another shape.
static inline int AP_ItemAliasLetterName(const char *name, char *out, int cap)
{
	static const char start[] = "Letter ";
	const size_t prefix = sizeof start - 1, length = strlen(name);
	char glyph, track[96];
	if (length < prefix + 5 || strncmp(name, start, prefix) || strncmp(name + prefix + 1, " (", 2) || name[length - 1] != ')') return 0;
	glyph = name[prefix];
	if (length - prefix - 4 >= sizeof track) return 0;
	memcpy(track, name + prefix + 3, length - prefix - 4); // a copy, `out` may be the name itself
	track[length - prefix - 4] = '\0';
	snprintf(out, (size_t)cap, "%c: %s", glyph, track);
	return 1;
}

// The same, and also for the letters of custom tracks and the upgrades of a
// room's custom racers. Call it for a CTR player's item only. Racers' numbers
// do not name the racer, so that part comes from the item's own name:
// "Progressive Blue Fire (Emperor Velo XVII)" is "Emperor Velo XVII BLUE FIRE+".
// A name that does not look like its number keeps its text.
static inline int AP_ItemDisplayAliasNamed(long long item_id, const char *name, char *out, int cap)
{
	static const struct { const char *start, *alias; } kinds[] = {
		{"", 0}, {"Progressive ", AP_ALIAS_COMBINED}, {"Progressive Boost (", "BOOST+"},
		{"Progressive Powerslide (", AP_ALIAS_SLIDE}, {"Progressive Blue Fire (", AP_ALIAS_FIRE},
		{"Progressive Top Speed (", "SPEED+"}, {"Progressive Acceleration (", "ACCEL+"}, {"Progressive Turning (", "TURN+"},
	};
	const long long custom = item_id - AP_CUSTOM_RACER_ITEM_BASE;
	if (AP_ItemDisplayAlias(item_id, out, cap)) return 1;
	if (!out || cap <= 0 || !name) return 0;
	if (item_id >= AP_ITEM_BASE && AP_ItemAliasLetterName(name, out, cap)) return 1;
	if (custom < 0 || custom >= (long long)AP_CUSTOM_RACER_BLOCKS * AP_CUSTOM_RACER_ITEM_STRIDE) return 0;
	{
		const int kind = (int)(custom % AP_CUSTOM_RACER_ITEM_STRIDE);
		size_t start, length;
		char racer[96];
		if (kind < AP_CUSTOM_RACER_ITEM_COMBINED || kind >= (int)(sizeof kinds / sizeof kinds[0])) return 0;
		start = strlen(kinds[kind].start);
		if (strncmp(name, kinds[kind].start, start)) return 0;
		length = strlen(name + start);
		if (kind != AP_CUSTOM_RACER_ITEM_COMBINED && (!length || name[start + --length] != ')')) return 0;
		if (!length || length >= sizeof racer) return 0;
		memcpy(racer, name + start, length); // a copy, `out` may be the name itself
		racer[length] = '\0';
		snprintf(out, (size_t)cap, "%s %s", racer, kinds[kind].alias);
		return 1;
	}
}

// The message about a combined racer item, "POLAR GETS SUPER PAD FIRE". What the
// copy brought stays: "GETS" goes first, then words of the gain, then "N. ", then
// letters of the racer. Returns 0 for any other text. '#' stands for a digit.
static inline int AP_ItemAliasFitGain(char *text, int room)
{
	static const char *const gains[][3] = {
		{" GETS SUPER PAD FIRE", " SUPER FIRE", " SUP. FIRE"}, {" GETS ALL PAD FIRE", " ALL FIRE", " ALL FIRE"},
		{" GETS SLIDE BOOST #", " SLIDE BOOST #", " SLIDE #"}, {" GETS BLUE FIRE", " BLUE FIRE", " FIRE"},
		{" GETS BOOST", " BOOST", " BOOST"}, {" GETS USF", " USF", " USF"}, {" UNLOCKED", " UNLOCKED", " UNLOCKED"},
	};
	const int length = (int)strlen(text);
	const char digit = length ? text[length - 1] : '\0';
	const int numbered = digit >= '0' && digit <= '9';
	int i;
	for (i = 0; i < (int)(sizeof gains / sizeof gains[0]); i++)
	{
		int racer = length - (int)strlen(gains[i][0]), size, form = 1;
		if (racer <= 0 || strncmp(text + racer, gains[i][0], strlen(gains[i][0]) - numbered) ||
		    (gains[i][0][strlen(gains[i][0]) - 1] == '#') != numbered) continue;
		if (racer + (int)strlen(gains[i][1]) > room) form = 2;
		size = (int)strlen(gains[i][form]);
		if (racer + size > room && racer > 3 && !strncmp(text, "N. ", 3))
		{
			racer -= 3;
			memmove(text, text + 3, (size_t)racer);
		}
		if (racer + size > room)
		{
			racer = room - size;
			if (racer < 2) return 1;
			text[racer - 1] = '.';
		}
		memcpy(text + racer, gains[i][form], (size_t)size + 1);
		if (numbered) text[racer + size - 1] = digit;
		return 1;
	}
	return 0;
}

// Make a racer's upgrade fit `room` glyphs without losing which upgrade it is.
// Blue Fire gives up its first word, then the racer loses letters:
// "DINGODILE BLUE FIRE+" is "DINGODI. FIRE+" in 14. A combined item keeps "PROG+".
// A numbered custom track keeps its number, "C: TRACK 12". Other text stays as it is.
static inline void AP_ItemAliasFit(char *text, int room)
{
	static const struct { const char *kind, *fit; } kinds[] = {
		{" BOOST+", " BOOST+"}, {" " AP_ALIAS_SLIDE, " " AP_ALIAS_SLIDE}, {" " AP_ALIAS_FIRE, " FIRE+"}, {" SPEED+", " SPEED+"},
		{" ACCEL+", " ACCEL+"}, {" TURN+", " TURN+"}, {" " AP_ALIAS_COMBINED, " PROG+"},
	};
	static const char numbered[] = ": CUSTOM TRACK ";
	const int length = (int)strlen(text);
	int i;
	if (length <= room || AP_ItemAliasFitGain(text, room)) return;
	if (!strncmp(text + 1, numbered, sizeof numbered - 1))
	{
		memmove(text + 3, text + 10, (size_t)length - 9); // without "CUSTOM "
		return;
	}
	for (i = 0; i < (int)(sizeof kinds / sizeof kinds[0]); i++)
	{
		const char *kind = kinds[i].fit;
		int racer = length - (int)strlen(kinds[i].kind);
		if (racer <= 0 || strcmp(text + racer, kinds[i].kind)) continue;
		if (racer + (int)strlen(kind) > room)
		{
			racer = room - (int)strlen(kind);
			if (racer < 2) return;
			text[racer - 1] = '.';
		}
		memcpy(text + racer, kind, strlen(kind) + 1);
		return;
	}
}

#endif // CTR_AP
#endif // AP_ITEM_ALIASES_H
