#ifndef AP_TRAP_DISPLAY_LOGIC_H
#define AP_TRAP_DISPLAY_LOGIC_H

// Trap Display (ruled 2026-11-06, decision D4 A): how a location holding a trap
// looks before it is collected. ctr_options.trap_display is absent for `shown`,
// 1 for `as_progression` and 2 for `mixed`; `mixed` also carries
// ctr_options.trap_display_salt. Freestanding, so tools/test-trap-display.c
// pins the same mapping the box colour, pad glow and Wumpa Shop sites use.
//
// Only the scouted flags a display reads are mapped. Hints, the feed after a
// check and the AP server keep the real flags.

#include <string.h>
#include "ap_item_flags.h"

#define AP_TRAP_DISPLAY_SHOWN 0
#define AP_TRAP_DISPLAY_AS_PROGRESSION 1
#define AP_TRAP_DISPLAY_MIXED 2

// `mixed`: does this location's trap look like progression (1) or filler (0)?
// A fixed hash of the seed's salt and the location id, so every look at one
// location in one room agrees.
static inline unsigned long long AP_TrapDisplayHash(unsigned salt, long long location)
{
	unsigned long long x = (unsigned long long)location ^ ((unsigned long long)salt << 32);
	x += 0x9e3779b97f4a7c15ull;
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ull;
	x = (x ^ (x >> 27)) * 0x94d049bb133111ebull;
	return x ^ (x >> 31);
}

static inline int AP_TrapDisplayMixedLooksProgression(unsigned salt, long long location)
{
	return (int)(AP_TrapDisplayHash(salt, location) & 1u);
}

// The flags a display should resolve for one scouted location. An item that is
// also progression or useful already shows as that, so only a plain trap moves.
static inline unsigned AP_TrapDisplayFlags(int mode, unsigned salt, long long location,
                                           unsigned flags)
{
	if ((flags & AP_ITEM_FLAG_TRAP) == 0 ||
	    (flags & (AP_ITEM_FLAG_PROGRESSION | AP_ITEM_FLAG_USEFUL)) != 0)
		return flags;
	switch (mode)
	{
	case AP_TRAP_DISPLAY_AS_PROGRESSION:
		return (flags & ~AP_ITEM_FLAG_TRAP) | AP_ITEM_FLAG_PROGRESSION;
	case AP_TRAP_DISPLAY_MIXED:
		return AP_TrapDisplayMixedLooksProgression(salt, location)
		           ? ((flags & ~AP_ITEM_FLAG_TRAP) | AP_ITEM_FLAG_PROGRESSION)
		           : (flags & ~AP_ITEM_FLAG_TRAP);
	default:
		return flags;
	}
}

// A pre-collection name must agree with the disguised colour. Keep the real
// scout and item id intact for hints, receipt messages and collected rewards.
// NULL means the caller should use the item's ordinary name and aliases.
static inline const char *AP_TrapDisplayName(int mode, unsigned salt, long long location,
                                            unsigned flags, int collected)
{
	unsigned display = AP_TrapDisplayFlags(mode, salt, location, flags);
	if (collected || display == flags)
		return 0;
	return (display & AP_ITEM_FLAG_PROGRESSION) ? "PROGRESSION ITEM" : "FILLER ITEM";
}

// Wumpa Shop disguise (ruled 2026-11-10, GR-03 / A4-50): in the shop a
// disguised trap picks PROGRESSION ITEM or FILLER ITEM per location from the
// same salt hash `mixed` uses, in either disguise mode, so the label no
// longer tracks the mode. Boxes and pad glow keep the mode's own mapping.
// `as_progression` carries no salt envelope, so its split comes from the
// location id alone and is still fixed per slot within one seed.
static inline unsigned AP_TrapDisplayShopFlags(int mode, unsigned salt, long long location,
                                               unsigned flags)
{
	if ((flags & AP_ITEM_FLAG_TRAP) == 0 ||
	    (flags & (AP_ITEM_FLAG_PROGRESSION | AP_ITEM_FLAG_USEFUL)) != 0)
		return flags;
	if (mode != AP_TRAP_DISPLAY_AS_PROGRESSION && mode != AP_TRAP_DISPLAY_MIXED)
		return flags;
	return AP_TrapDisplayMixedLooksProgression(salt, location)
	           ? ((flags & ~AP_ITEM_FLAG_TRAP) | AP_ITEM_FLAG_PROGRESSION)
	           : (flags & ~AP_ITEM_FLAG_TRAP);
}

// The shop's pre-collection name for the same display flags, so name and
// colour always come from one mapping. NULL as in AP_TrapDisplayName.
static inline const char *AP_TrapDisplayShopName(int mode, unsigned salt, long long location,
                                                 unsigned flags, int collected)
{
	unsigned display = AP_TrapDisplayShopFlags(mode, salt, location, flags);
	if (collected || display == flags)
		return 0;
	return (display & AP_ITEM_FLAG_PROGRESSION) ? "PROGRESSION ITEM" : "FILLER ITEM";
}

enum
{
	AP_SHOP_TRAPS_OFF,
	AP_SHOP_TRAPS_GENERIC,
	AP_SHOP_TRAPS_MISSPELLED,
	AP_SHOP_TRAPS_FAKE_NAMES
};

// Dex suggested the first five names. Keep the names and possible typos
// clear of real CTR items, character names and track names.
#define AP_SHOP_TRAP_NAME_CAP 25
static const char ap_shop_trap_names[][AP_SHOP_TRAP_NAME_CAP] = {
	"POTION", "PINK CTR TOKEN", "BRONZE RELIC", "SILVER RELIC",
	"N.SANELY PERFECT RELIC", "WUMPA TROPHY", "DIAMOND RELIC", "ONYX RELIC",
	"RUBY RELIC", "PEARL RELIC", "AMBER RELIC", "CRYSTAL KEY",
	"BONUS TRACK KEY", "GARAGE MASTER KEY", "PLATINUM KEY", "PIT STOP KEY",
	"RAINBOW CTR TOKEN", "ORANGE CTR TOKEN", "SILVER CTR TOKEN", "CYAN CTR TOKEN",
	"CRYSTAL CTR TOKEN", "WUMPA GEM", "RAINBOW GEM", "CHECKERED GEM",
	"BOOST EMBLEM", "DRIFT EMBLEM", "TURBO BADGE", "PIT PASS",
	"RACING MEDAL", "TIME TRIAL MEDAL", "MASK FRAGMENT", "OXIDE TROPHY"
};

static inline char AP_ShopTrapAdjacentKey(char letter)
{
	static const char *const rows[] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
	for (size_t row = 0; row < sizeof rows / sizeof rows[0]; row++)
	{
		const char *key = strchr(rows[row], letter);
		if (key)
			return key[1] ? key[1] : key[-1];
	}
	return letter;
}

static inline void AP_ShopTrapFakeName(unsigned long long hash, int misspelled,
                                       char out[AP_SHOP_TRAP_NAME_CAP])
{
	const char *name = ap_shop_trap_names[hash % (sizeof ap_shop_trap_names / sizeof ap_shop_trap_names[0])];
	size_t length = strlen(name);
	size_t start = ((hash >> 32) & 0xffffu) % length;
	strcpy(out, name);
	if (!misspelled)
		return;

	// Use an adjacent pair so dropping a letter never leaves an empty word.
	// Each entry in the curated list contains such a pair.
	for (size_t offset = 0; offset < length; offset++)
	{
		size_t i = (start + offset) % length;
		if (name[i] >= 'A' && name[i] <= 'Z' && name[i + 1] >= 'A' &&
		    name[i + 1] <= 'Z' && name[i] != name[i + 1])
		{
			switch ((hash >> 48) & 3u)
			{
			case 0:
				out[i] = name[i + 1];
				out[i + 1] = name[i];
				break;
			case 1:
				strcpy(out + i, name + i + 1);
				break;
			case 2:
				if (length + 1 < AP_SHOP_TRAP_NAME_CAP)
				{
					strcpy(out + i + 1, name + i);
					break;
				}
				// A full-width entry can still take a replacement.
				/* fall through */
			default:
				out[i] = AP_ShopTrapAdjacentKey(name[i]);
				break;
			}
			return;
		}
	}
}

// Build the unsold row's name and flags together. The scout cache retains
// the real item and owner for purchase, receipt and sold rows.
static inline unsigned AP_ShopTrapDisplay(int shopMode, unsigned shopSalt, int trapMode,
                                           unsigned trapSalt, long long location, unsigned flags,
                                           int sold, char name[AP_SHOP_TRAP_NAME_CAP])
{
	unsigned display = flags;
	name[0] = '\0';
	if (sold || !(flags & AP_ITEM_FLAG_TRAP))
		return display;
	switch (shopMode)
	{
	case AP_SHOP_TRAPS_GENERIC:
		display &= ~(AP_ITEM_FLAG_TRAP | AP_ITEM_FLAG_USEFUL | AP_ITEM_FLAG_PROGRESSION);
		if (AP_TrapDisplayMixedLooksProgression(shopSalt, location))
			display |= AP_ITEM_FLAG_PROGRESSION;
		break;
	case AP_SHOP_TRAPS_MISSPELLED:
	case AP_SHOP_TRAPS_FAKE_NAMES:
		AP_ShopTrapFakeName(AP_TrapDisplayHash(shopSalt, location),
		                    shopMode == AP_SHOP_TRAPS_MISSPELLED, name);
		return (flags & ~(AP_ITEM_FLAG_TRAP | AP_ITEM_FLAG_USEFUL)) | AP_ITEM_FLAG_PROGRESSION;
	default:
		display = AP_TrapDisplayShopFlags(trapMode, trapSalt, location, flags);
		break;
	}
	if (display != flags)
		strcpy(name, display & AP_ITEM_FLAG_PROGRESSION ? "PROGRESSION ITEM" : "FILLER ITEM");
	return display;
}

#endif // AP_TRAP_DISPLAY_LOGIC_H
