#pragma once
#if defined(CTR_AP_LAP_UPLOAD)
#include <ap_navrec.h>
#endif

#include <common.h>
#include <ap_fxmarker_logic.h>
#include <ap_net.h>
#include <ap_progression_ids.h>
#include <ap_reserve_top_up.h>
#include <ap_seedcfg.h>
#include <limits.h>

// Hosted adaptation of CTR AP's ap_reserve_top_up.c. Receipts replay on
// reconnect, while the spent count belongs to this room, team and slot.
struct ArchipelagoReserve
{
	AP_FxMarker spent;
	long long lastIndex;
	int received;
	bool countdown;
};

static inline void APReserve_Replay(struct ArchipelagoReserve *r)
{
	// Preserve a same-session grant whose Set reply raced a disconnect.
	const long long floor = AP_FxMarkerMax(r->spent.value, r->spent.held);
	AP_FxMarkerReset(&r->spent, 0);
	r->spent.held = floor;
	r->received = 0;
	r->lastIndex = -1;
}

static inline void APReserve_Receive(struct ArchipelagoReserve *r, long long item, long long index)
{
	if (item != AP_ITEM_BASE + AP_RESERVE_TOP_UP_ITEM_INDEX || index <= r->lastIndex) { return; }
	r->lastIndex = index;
	if (r->received < INT_MAX) { r->received++; }
}

static inline bool APReserve_Driving(struct ArchipelagoReserve *r, const struct GameTracker *game)
{
	if (!game || game->numPlyrCurrGame != 1 || !(game->gameMode1 & ADVENTURE_MODE) ||
	    (game->gameMode1 & (END_OF_RACE | LOADING | MAIN_MENU | ADVENTURE_ARENA | ARCADE_MODE |
	                        TIME_TRIAL | BATTLE_MODE | CRYSTAL_CHALLENGE)) ||
	    sdata->Loading.stage != LOAD_IDLE || !LOAD_IsOpen_RacingOrBattle())
	{
		r->countdown = false;
		return false;
	}
	if (game->trafficLightsTimer >= 1)
	{
		r->countdown = true;
		return false;
	}
	return r->countdown && !(game->gameMode1 & (START_OF_RACE | GAME_CUTSCENE | PAUSE_ALL));
}

static inline void APReserve_Frame(struct ArchipelagoReserve *r, struct GameTracker *game, bool ready)
{
	const bool driving = APReserve_Driving(r, game);
	if (!ready || !ctr_cfg_active() || !ctr_cfg.reserve_top_up || !r->received) { return; }

	long long value = 0;
	const int store = ap_net_fx_store(AP_NET_FX_RESERVE_SPENT, &value, NULL);
	if (store == AP_FXM_STORE_PENDING) { return; }
	bool write = false;
	if (AP_FxMarkerResolve(&r->spent, store, value, 0, 0))
	{
		write = AP_FxMarkerFinishResolve(&r->spent) != 0;
	}
	else if (store == AP_FXM_STORE_VALID) { AP_FxMarkerServerValue(&r->spent, value); }

	struct Driver *local = driving ? game->drivers[0] : NULL;
	if (r->spent.value < r->received && local && !(local->actionsFlagSet & (ACTION_BOT | ACTION_RACE_FINISHED)) &&
	    local->reserves > 0)
	{
		// Native grants one copy per frame. Preserve its signed Saffi wrap
		// without touching the current fire tier or the Boost grant clamp.
		const int sum = local->reserves + AP_RESERVE_TOP_UP_AMOUNT;
		local->reserves = (s16)(sum > INT16_MAX ? sum - (UINT16_MAX + 1) : sum);
#if defined(CTR_AP_LAP_UPLOAD)
		AP_NavRec_NoteBoostGrant(AP_NAVREC_GRANT_RESERVES);
#endif
		write = AP_FxMarkerIncrement(&r->spent) != 0;
	}
	if (write)
	{
		ap_net_fx_store_write(AP_NET_FX_RESERVE_SPENT, r->spent.value, AP_FxMarkerWriteOp(&r->spent, store));
	}
}
