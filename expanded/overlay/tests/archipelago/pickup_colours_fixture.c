#include <game/MAIN/SceneModel.h>

// The colour of every crate, fruit and letter check on a few tracks, before and
// after the room's items. The handler compares each with the item in it.
static const char *s_colourMoment;
static int s_colourPad, s_colourLevel;

static void colour_say(int64_t code, struct Instance *inst)
{
	const int tint = ArchipelagoSanity_Tint(inst);
	struct SceneModel sample;
	SceneModel_CopyInstance(&sample, inst);
	REQUIRE(SceneModel_PickupTint(inst, false) == tint);
	REQUIRE(SceneModel_PickupTint(&sample.instance, true) == tint);
	if (code > 0) { printf("@%s\t%lld\t%d\n", s_colourMoment, (long long)code, tint); }
	else { REQUIRE(!tint); }
}

static void colour_pickups(void)
{
	const ctr_content_sanity *row = ap_content_plan_sanity(ap_content_plan_pad(s_colourPad)->track_id);
	int index = 0;
	pickups_place(row);
	for (int f = 0; f < 3; f++)
	{
		for (int i = 0; i < row->counts[f]; i++, index++) { colour_say(row->locations[f][i], &placedPickups[index]); }
	}
	s_colourLevel = game.levelID;
}

static void colour_letters(void)
{
	const ctr_content_pad *plan = ap_content_plan_pad(s_colourPad);
	for (int i = 0; i < 3; i++)
	{
		struct Model model = {.id = STATIC_C + i};
		struct Thread thread = {.funcThCollide = (void *)RB_CtrLetter_ThCollide};
		struct Instance letter = {.model = &model, .thread = &thread};
		colour_say(plan->letter_locations[i], &letter);
	}
}

static void colour_races(const char *moment, int races)
{
	struct APHubRow row;
	s_colourMoment = moment;
	for (s_colourPad = 0; s_colourPad < 105 && races; ++s_colourPad)
	{
		const ctr_content_pad *plan = ap_content_plan_pad(s_colourPad);
		if (!plan || !APHub_Row(1, s_colourPad, 0, &row) || !race_pad(s_colourPad, colour_pickups)) { continue; }
		--races;
		int entry = 0;
		while (APHub_Row(1, s_colourPad, entry, &row) && row.mode != AP_CONTENT_MODE_CTR) { ++entry; }
		if (row.mode != AP_CONTENT_MODE_CTR || !row.launch) { continue; }
		challenge_at(AP_CONTENT_MODE_CTR, false, s_colourLevel, s_colourPad);
		colour_letters();
		return_to(N_SANITY_BEACH, s_colourPad, s_colourLevel);
	}
	REQUIRE(!races);
	puts(moment);
}

static void run_pickup_colours(void)
{
	wait_live();
	for (int i = 0; i < 100; ++i) { poll(); }
	colour_races("bare", 1);
	for (int i = 0; i < 2500 && APHub_ItemCount(14) < 20; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	colour_races("given", 2);
}
