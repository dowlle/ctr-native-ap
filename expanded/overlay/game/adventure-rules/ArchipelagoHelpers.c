// Included by ArchipelagoSession.c. Runs the native client's race helpers in this
// room's races and hands them their items.
#include "ArchipelagoHelpers.h"
#include <ap_blue_fire.h>
#include <ap_tizi.h>
#include <ap_tizi_madness.h>
#include <ap_turbogrant.h>

void APHelpers_LevelInstances(struct InstDef *defs, int count) { AP_TiziLevelInstances(defs, count); }

void APHelpers_WeaponBoxHit(struct Driver *driver, struct Instance *crate)
{
	if (AP_CapabilityRoomStatsRace()) { AP_TiziOnWeaponBoxHit(driver, crate); }
}

int APHelpers_Roll(struct Driver *driver, int rolled)
{
	return AP_CapabilityRoomStatsRace() ? AP_TiziFilterRoll(driver, rolled) : rolled;
}

void AP_FlameHostSwap(RECT *where, u32 *to, u32 *from)
{
	u32 now[8];
	CTR_STATIC_ASSERT(sizeof(now) == 16 * sizeof(u16));
	StoreImage(where, now);
	if (!memcmp(now, from, sizeof(now))) { LoadImage(where, to); }
}

// The server resends every item on each connect.
static void HostHelpersReplay(void)
{
	AP_TiziReset();
	AP_TurboGrantReset();
}

static void HostHelpersReceive(long long item)
{
	switch (item - AP_ITEM_BASE)
	{
	case AP_TIZI_ITEM_INDEX: AP_TiziReceiveHelper(); break;
	case AP_TIZI_MASK_ITEM_INDEX: AP_TiziReceiveMask(); break;
	case AP_TURBOGRANT_ITEM_INDEX: AP_TurboGrantReceive(); break;
	case AP_TURBOGRANT_TURBO_ITEM_INDEX: AP_TurboGrantReceiveTurboWeapon(); break;
	default: break;
	}
}

static void HostHelpersFrame(void)
{
	struct GameTracker *game = GAME_TRACKER;
	if (!game) { return; }
	AP_BlueFireTick(game);
	if (!AP_CapabilityRoomStatsRace()) { return; }
	AP_TiziTick(game);
	AP_TurboGrantTick(game);
	AP_TiziMadnessTick(game);
}
