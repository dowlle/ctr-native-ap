#ifndef AP_BOSS_SCHEDULE_H
#define AP_BOSS_SCHEDULE_H
// A composed boss schedule as the engine's weapon table, for the native client
// and the Expanded host. Include after the engine headers; the includer
// provides AP_AppendLog.
#include <stdio.h>
#include <string.h>
#include "ap_boss_adapter.h"
#include "ap_boss_venue.h"
#include "ap_oxide_weapon_schedule.h"

// J03 decision 8: a refused schedule is one inert row. The boss keeps its
// timers and throws nothing that race.
static struct MetaDataBOSS *AP_BossInertSchedule(struct MetaDataBOSS *dst, int rows)
{
	memset(dst, 0, sizeof *dst * (size_t)rows);
	dst[0].throwFlag = BOSS_WEAPON_NORMAL;
	dst[0].weaponType = BOSS_WEAPON_NONE;
	dst[0].weaponCooldown = 0x0f;
	return dst;
}

// Copy composed segments into a MetaDataBOSS table (row n stays zero, the
// retail terminator), with the checkpoints in `cps`.
static void AP_BossFillKit(struct MetaDataBOSS *dst, const AP_BossKitSegment *seg, int n, const unsigned char *cps)
{
	int i;
	for (i = 0; i < n; i++)
	{
		dst[i].trackCheckpoint = cps[i];
		dst[i].throwFlag = seg[i].throwFlag;
		dst[i].weaponType = seg[i].weapon;
		dst[i].pathChangeDisabled = seg[i].pathDisabled;
		dst[i].weaponCooldown = seg[i].cooldown;
		dst[i].juiceFlag = seg[i].juice;
	}
}

// Decision 8: a composed five-segment schedule recorded for `certified`
// restart points, raced on `loaded`. Same count: the recorded checkpoints.
// Different count: the proportional remap (ap_boss_adapter.h), kept only when
// it still rises strictly from 0 inside the loaded track. Returns 1 and fills
// `dst`, or 0.
static int AP_BossFitKit(struct MetaDataBOSS *dst, const AP_BossKitSegment *seg, int certified, int loaded,
                         const char *what)
{
	unsigned char cps[AP_BOSS_VENUE_SEGMENTS], mapped[AP_BOSS_VENUE_SEGMENTS];
	AP_BossKitSegment copy[AP_BOSS_VENUE_SEGMENTS];
	int i;
	char msg[192];

	for (i = 0; i < AP_BOSS_VENUE_SEGMENTS; i++)
		cps[i] = seg[i].checkpoint;
	if (loaded == certified)
	{
		if (AP_BossKitScheduleProblem(seg, AP_BOSS_VENUE_SEGMENTS, loaded))
			return 0;
		AP_BossFillKit(dst, seg, AP_BOSS_VENUE_SEGMENTS, cps);
		return 1;
	}
	if (!AP_BossAdapterRemap(cps, AP_BOSS_VENUE_SEGMENTS, certified, loaded, mapped))
		return 0;
	for (i = 0; i < AP_BOSS_VENUE_SEGMENTS; i++)
	{
		copy[i] = seg[i];
		copy[i].checkpoint = mapped[i];
	}
	if (AP_BossKitScheduleProblem(copy, AP_BOSS_VENUE_SEGMENTS, loaded))
		return 0;
	AP_BossFillKit(dst, seg, AP_BOSS_VENUE_SEGMENTS, mapped);
	snprintf(msg, sizeof msg, "[AP BOSS] checkpoint fallback: %s recorded for %d restart points, remapped to %d\n",
	         what, certified, loaded);
	AP_AppendLog(msg);
	return 1;
}

// N. Oxide's 13 segments on a track with `points` restart points. `remap` maps
// them as the inherited Cortex Vortex table does, else they stay as recorded.
static void AP_BossFitFinal(struct MetaDataBOSS *dst, const AP_BossKitSegment *seg, int points, int remap)
{
	unsigned char cps[AP_BOSS_FINAL_SEGMENTS];
	int i;

	if (points < 2 || AP_BossFinalKitProblem(seg, AP_BOSS_FINAL_SEGMENTS))
	{
		AP_AppendLog("[AP BOSS] final record schedule refused at race init\n");
		AP_BossInertSchedule(dst, AP_BOSS_FINAL_SEGMENTS + 1);
		return;
	}
	for (i = 0; i < AP_BOSS_FINAL_SEGMENTS; i++)
	{
		int cp = seg[i].checkpoint;
		cps[i] = (unsigned char)(remap ? AP_OxideWeaponCheckpoint(cp, points - 1) : cp);
		// Decision 8: a remap that reorders segments or starts outside the
		// loaded track throws nothing (review round 1). Two neighbouring
		// rows on one checkpoint are allowed, as the retail Cortex Vortex
		// Oxide remap already does: the boss just passes through one.
		if ((int)cps[i] >= points || (i > 0 && cps[i] < cps[i - 1]))
		{
			AP_AppendLog("[AP BOSS] final record does not fit the loaded track: no attacks\n");
			AP_BossInertSchedule(dst, AP_BOSS_FINAL_SEGMENTS + 1);
			return;
		}
	}
	memset(dst, 0, sizeof *dst * (AP_BOSS_FINAL_SEGMENTS + 1));
	AP_BossFillKit(dst, seg, AP_BOSS_FINAL_SEGMENTS, cps);
}

// "Kit: TNT, potion": the families in the order the schedule first uses them.
static inline void AP_BossKitText(const AP_BossKitSegment *seg, char *out, int cap)
{
	// J03: every family a composed kit can carry, one name per family.
	static const struct
	{
		int weapon;
		int family;
	} kCodes[] = {{0x01, 0}, {0x02, 1}, {0x03, 2}, {0x64, 2}, {0x04, 3}, {0x66, 3}, {0x00, 4},
	              {0x06, 5}, {0x07, 6}, {0x08, 7}, {0x09, 8}, {0x0c, 9}};
	static const char *const names[10] = {"bomb", "missile", "TNT",   "potion",   "turbo",
	                                      "shield", "mask",   "clock", "warp orb", "invisibility"};
	int seen[10] = {0};
	int i, k, used, any = 0;

	used = snprintf(out, (size_t)cap, "Kit:");
	for (i = 0; i < AP_BOSS_VENUE_SEGMENTS && used > 0 && used < cap; i++)
	{
		int w = seg[i].weapon;
		int f = -1;
		for (k = 0; k < (int)(sizeof kCodes / sizeof kCodes[0]); k++)
			if (kCodes[k].weapon == w)
				f = kCodes[k].family;
		if (f < 0 || seen[f])
			continue;
		used += snprintf(out + used, (size_t)(cap - used), "%s %s", any ? "," : "", names[f]);
		seen[f] = 1;
		any = 1;
	}
}

#endif
