#ifndef AP_TRACKER_REQUIREMENTS_H
#define AP_TRACKER_REQUIREMENTS_H

#include "ap_content_modes.h"
#include "ap_tizi.h"
#include "ap_win_logic.h"

static inline void AP_TrackerRequirementProgress(unsigned mask, int owned, int need,
                                                  int distinct, char *out, size_t size)
{
	char requirement[64];
	ap_content_requirement_text(mask, need, requirement, sizeof requirement);
	snprintf(out, size, "%d OF %s%s", owned, requirement, distinct ? ", DIFFERENT COLOURS" : "");
}

// Find one blocker using the same evaluator as the tracker verdict. For an
// OR, a failed leaf describes one possible route, not a universal requirement.
// Prefer a concrete requirement over a disconnected (FALSE) route.
typedef struct
{
	const AP_WinLogicNode *leaf;
	int alternative;
} AP_TrackerLogicBlocker;

static inline AP_TrackerLogicBlocker AP_TrackerFindBlocker(const AP_WinLogic *wl,
	const AP_WinLogicEnv *env, int root, int depth)
{
	AP_TrackerLogicBlocker none = {0};
	if (root < 0 || root >= wl->node_count || depth > 2 * AP_WL_MAX_DEPTH + 2 ||
	    AP_WinLogicEval(wl, env, root, depth))
		return none;
	const AP_WinLogicNode *node = &wl->nodes[root];
	switch (node->tag)
	{
	case AP_WL_T_FALSE:
		return none;
	case AP_WL_T_ALL:
	case AP_WL_T_ANY:
		for (int i = 0; i < node->b; ++i)
		{
			AP_TrackerLogicBlocker blocker = AP_TrackerFindBlocker(wl, env,
				wl->kids[node->a + i], depth + 1);
			if (!blocker.leaf) continue;
			blocker.alternative |= node->tag == AP_WL_T_ANY;
			return blocker;
		}
		return none;
	case AP_WL_T_REF:
	{
		const AP_WinLogicCheck *check = &wl->checks[node->b];
		AP_TrackerLogicBlocker blocker = AP_TrackerFindBlocker(wl, env,
			wl->region_root[check->region], depth + 1);
		return blocker.leaf ? blocker : AP_TrackerFindBlocker(wl, env, check->rule, depth + 1);
	}
	default:
	{
		AP_TrackerLogicBlocker blocker = {node, 0};
		return blocker;
	}
	}
}

static inline unsigned AP_TrackerReqMask(int type, int colour)
{
	switch (type)
	{
	case 1: return 1u;
	case 2: return 1u << 14;
	case 3: return 1u << (4 + colour);
	case 4: return 1u << (colour < 0 ? 1 : 1 + colour);
	case 5: return 1u << (9 + colour);
	case 6: return 0x01f0u;
	case 7: return 0x000eu;
	case 8: return 0x3e00u;
	default: return 0;
	}
}

static inline void AP_TrackerCapabilityText(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
	const AP_WinLogicNode *leaf, const char *const racers[16], char *out, size_t size)
{
	static const char *const upgrades[] = {
		"STAT", "TOP SPEED", "ACCELERATION", "SPEED AND ACCEL", "TURNING",
		"SPEED AND TURNING", "ACCEL AND TURNING", "SPEED, ACCEL AND TURNING"
	};
	int boost = (int)leaf->a, racer = (int)leaf->b;
	int stats = leaf->tag == AP_WL_T_STATCAP ? (int)leaf->c : 0;
	if (racer >= 0 && !AP_WinLogicDriveable(wl, env, racer))
		snprintf(out, size, "UNLOCK %s", racers[racer]);
	else if (stats && AP_WinLogicCap(wl, env, boost, racer))
	{
		unsigned missing = 7u;
		if (racer >= 0 || (stats & 3) == 1)
			missing ^= AP_WinLogicStatUpgrades(wl, env, racer >= 0 ? racer : 0, stats);
		else
		{
			int fewest = 4;
			for (int c = 0; c < 16; ++c)
			{
				if (!AP_WinLogicCap(wl, env, boost, c)) continue;
				unsigned need = 7u ^ AP_WinLogicStatUpgrades(wl, env, c, stats);
				int axes = (need & 1u) + ((need >> 1) & 1u) + ((need >> 2) & 1u);
				if (axes >= fewest) continue;
				fewest = axes;
				missing = need;
				racer = c;
			}
		}
		const char *upgrade = missing == 1 || missing == 2 || missing == 4 ? "UPGRADE" : "UPGRADES";
		if (racer >= 0)
			snprintf(out, size, "%s NEEDS %s %s", racers[racer], upgrades[missing], upgrade);
		else
			snprintf(out, size, "NEEDS %s %s", upgrades[missing], upgrade);
	}
	else if (racer >= 0)
		snprintf(out, size, "%s NEEDS %d BOOST%s", racers[racer], boost, boost == 1 ? "" : "S");
	else if (env->boost_mode == 2)
		snprintf(out, size, "NEEDS A DRIVEABLE RACER WITH %d BOOST%s", boost, boost == 1 ? "" : "S");
	else
		snprintf(out, size, "NEEDS %d BOOST%s", boost, boost == 1 ? "" : "S");
}

static inline void AP_TrackerItemGateText(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
	const AP_WinLogicNode *leaf, const char *const racers[16], const int64_t *letters,
	char *out, size_t size)
{
	unsigned mask = 0;
	if (leaf->c == 1)
	{
		if (wl->ids[leaf->b] == 35010000L + AP_TIZI_MASK_ITEM_INDEX)
		{
			snprintf(out, size, "NEEDS MASK");
			return;
		}
		for (int racer = 0; racer < 16; ++racer)
			if (wl->ids[leaf->b] == AP_WL_UNLOCK_ITEM[racer])
			{
				snprintf(out, size, "UNLOCK %s", racers[racer]);
				return;
			}
	}
	if (letters && leaf->c > 0 && leaf->c <= 3)
	{
		int matches = 0;
		for (long i = 0; i < leaf->c; ++i)
			for (int j = 0; j < 3; ++j)
				if (letters[j] > 0 && wl->ids[leaf->b + i] == letters[j])
				{
					++matches;
					break;
				}
		if (matches == leaf->c)
		{
			snprintf(out, size, "%ld OF %ld CTR LETTER ITEM%s", AP_WinLogicItemsOwned(wl, env, leaf),
				leaf->a, leaf->a == 1 ? "" : "S");
			return;
		}
	}
	for (long i = 0; i < leaf->c; ++i)
	{
		long id = wl->ids[leaf->b + i];
		if (id < 35010000L || id > 35010014L)
		{
			// Arbitrary ids can include check-family items. Keep their names
			// private and never look up the contents of the check.
			snprintf(out, size, "NEEDS MORE REQUIRED ITEMS");
			return;
		}
		mask |= 1u << (id - 35010000L);
	}
	AP_TrackerRequirementProgress(mask, (int)AP_WinLogicItemsOwned(wl, env, leaf),
		(int)leaf->a, leaf->tag == AP_WL_T_ITEMS_DISTINCT, out, size);
}

static inline void AP_TrackerLogicReason(const AP_WinLogic *wl, const AP_WinLogicEnv *env,
	long code, const char *const racers[16], const int64_t *letters, char *out, size_t size)
{
	out[0] = '\0';
	if (wl->state != AP_WL_VALID || env->unreliable) return;
	int index = AP_WinLogicFindCheck(wl, code);
	if (index < 0 || AP_WinLogicInLogic(wl, env, index, 0)) return;
	const AP_WinLogicCheck *check = &wl->checks[index];
	AP_TrackerLogicBlocker blocker = AP_TrackerFindBlocker(wl, env, wl->region_root[check->region], 0);
	if (!blocker.leaf) blocker = AP_TrackerFindBlocker(wl, env, check->rule, 0);
	const AP_WinLogicNode *leaf = blocker.leaf;
	char reason[128];
	switch (leaf ? leaf->tag : AP_WL_T_FALSE)
	{
	case AP_WL_T_CAP:
	case AP_WL_T_STATCAP:
		AP_TrackerCapabilityText(wl, env, leaf, racers, reason, sizeof reason);
		break;
	case AP_WL_T_REQ:
	{
		int owned = (int)AP_WinLogicReqOwned(wl, env, (int)leaf->a, (int)leaf->c);
		AP_TrackerRequirementProgress(AP_TrackerReqMask((int)leaf->a, (int)leaf->c),
			owned, (int)leaf->b, 0, reason, sizeof reason);
		break;
	}
	case AP_WL_T_TOKENS_NO_PURPLE:
		snprintf(reason, sizeof reason, "NEEDS %ld CTR TOKENS, EXCLUDING PURPLE", leaf->a);
		break;
	case AP_WL_T_BOSSES:
		snprintf(reason, sizeof reason, "NEEDS %ld BOSS WIN%s", leaf->a, leaf->a == 1 ? "" : "S");
		break;
	case AP_WL_T_ITEMS_SUM:
	case AP_WL_T_ITEMS_DISTINCT:
		AP_TrackerItemGateText(wl, env, leaf, racers, letters, reason, sizeof reason);
		break;
	case AP_WL_T_FAMILIES:
		snprintf(reason, sizeof reason, "NEEDS %ld USEFUL WEAPON TYPES", leaf->a);
		break;
	default:
		snprintf(reason, sizeof reason, "NO ROUTE IN LOGIC");
		break;
	}
	snprintf(out, size, "%s%s", blocker.alternative ? "ONE ROUTE: " : "", reason);
}

#endif
