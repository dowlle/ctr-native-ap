// Included by ArchipelagoSession.c. Names the running race's crate and fruit
// checks for the native client's rules, and answers its logic question.
#include "ArchipelagoSanity.h"
#include <ap_trap_display_logic.h>
#include <ap_pad_logic_look.h>
#include <ap_sanity_colour.h>
#include <platform/graphics/native_tint.h>

const ctr_content_sanity *AP_SanityHostRoute(const struct GameTracker *g)
{
	static struct { const ctr_content_sanity *row; uint64_t epoch; int level; } last;
	if (!s_ap.attached || !g || !(g->gameMode1 & ADVENTURE_MODE) || g->numPlyrCurrGame != 1 || g->boolDemoMode) { return NULL; }
	if (g->gameMode1 & END_OF_RACE)
	{
		// The result ends the route, while the crates stay in view behind it.
		return last.level == g->levelID && last.epoch == ap_content_plan_epoch() ? last.row : NULL;
	}
	const ap_xroute *route = s_ap.cup.armed ? &s_ap.cup.route : &s_ap.attempt;
	const ctr_content_sanity *row = APWeapons_LiveRoute(g) ? ap_xroute_sanity(route) : NULL;
	last.row = row;
	last.epoch = ap_content_plan_epoch();
	last.level = g->levelID;
	return row;
}

int AP_SanityHostSend(long code)
{
	if (ap_net_location_checked(code)) { return 0; }
	HostPickup(code);
	return 1;
}

int AP_SanityHostNumbers(void) { return s_ap.options.pickupNumbers; }
bool ArchipelagoSession_BoxNumbers(void) { return s_ap.options.boxNumbers; }

int AP_LocationLogicState(long long code)
{
	const AP_WinLogicEnv env = StakesEnv();
	return AP_PadLogicStateOf(&ctr_win_logic, &env, (long)code);
}

unsigned AP_PadRedrawGen(void)
{
	static struct { uint64_t epoch; unsigned locations, bosses, items; } seen;
	static unsigned generation;
	const uint64_t epoch = ap_content_plan_epoch();
	const unsigned locations = ap_net_locations_revision(), bosses = ap_net_boss_won_bits(), items = s_stakes.revision;
	if (!generation || seen.epoch != epoch || seen.locations != locations || seen.bosses != bosses || seen.items != items)
	{
		seen.epoch = epoch;
		seen.locations = locations;
		seen.bosses = bosses;
		seen.items = items;
		if (!++generation) { ++generation; }
	}
	return generation;
}

// The colour of the item in a pickup, or `plain` while the room or the scouts keep it unknown.
static int PickupTint(int64_t code, int plain)
{
	static const u8 tints[] = {
		[AP_ITEM_CLASS_PROGRESSION] = NATIVE_TINT_PROGRESSION, [AP_ITEM_CLASS_USEFUL] = NATIVE_TINT_USEFUL,
		[AP_ITEM_CLASS_TRAP] = NATIVE_TINT_TRAP, [AP_ITEM_CLASS_FILLER] = NATIVE_TINT_FILLER,
	};
	const int when = ap_content_plan_reveal_pickups();
	unsigned flags = 0;
	if (when == AP_REVEAL_NEVER || (when == AP_REVEAL_AFTER_UNLOCK && !s_ap.pickupColors) ||
	    !ap_net_scout_known(code, NULL, NULL, &flags)) { return plain; }
	return tints[AP_ItemFlagsClass(AP_TrapDisplayFlags(ctr_cfg.trap_display, ctr_cfg.trap_display_salt, code, flags))];
}

// A letter on the track. The same models are drawn in the race display, without its thread.
static int LetterTint(const struct Instance *inst)
{
	const int slot = inst && inst->model ? inst->model->id - STATIC_C : -1;
	if (slot < 0 || slot > 2 || ap_content_plan_reveal_pickups() == AP_REVEAL_NEVER || !inst->thread ||
	    inst->thread->funcThCollide != (void *)RB_CtrLetter_ThCollide || !ArchipelagoSession_LetterAvailable(inst->model->id))
	{
		return NATIVE_TINT_NONE;
	}
	const int64_t code = ap_content_plan_pad(s_ap.attempt.physical)->letter_locations[slot];
	return code <= 0 || HostChecked(code) || AP_LocationLogicState(code) == AP_PAD_LOGIC_OUT ? NATIVE_TINT_NONE : PickupTint(code, NATIVE_TINT_NONE);
}

int ArchipelagoSanity_Tint(struct Instance *inst)
{
	switch (NativeSanityDecodeTag(AP_SanityRecolourTag(inst)))
	{
	case NATIVE_TINT_GREEN_TAG: return PickupTint(AP_SanityCode(inst), NATIVE_TINT_GREEN);
	case NATIVE_TINT_RED_TAG: return NATIVE_TINT_RED;
	default: return LetterTint(inst);
	}
}
