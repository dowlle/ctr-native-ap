// Drawn hub gates, garages with a price of their own, larger race grids and
// pinned tracks, in rooms the generator made. The server hands out one kind of
// item at a time, so each gate is seen shut and open.

static int gates_owned(unsigned mask)
{
	int owned = 0;
	for (int item = 0; item < 15; ++item) { owned += mask & (1u << item) ? APHub_ItemCount(item) : 0; }
	return owned;
}

// Exercise Expanded's actual opening models, including the second digit.
static void gates_models(const struct AdventureUnlockProgress *row)
{
	struct AHRequirements shown;
	const Vec3 origin = {0};
	const int live = s_live;
	AH_Requirements_ShowOpening(&shown, NULL, &origin, 0, row, 1);
	REQUIRE(shown.count == (row->owned < row->needed));
	if (shown.count)
	{
		struct Instance **parts = shown.parts[0];
		const int model = row->counter == ADV_COUNTER_GEMS ? STATIC_GEM :
		                  row->counter == ADV_COUNTER_TOKENS ? STATIC_TOKEN : STATIC_RELIC;
		REQUIRE(parts[AH_REQUIREMENT_ITEM] && parts[AH_REQUIREMENT_ITEM]->model->id == model);
		REQUIRE(parts[AH_REQUIREMENT_X] && parts[AH_REQUIREMENT_X]->model->id == STATIC_BIGX);
		REQUIRE(shown.amounts[0] == row->needed && parts[AH_REQUIREMENT_ONES]);
		REQUIRE(parts[AH_REQUIREMENT_ONES]->model->id == AH_Requirements_DigitModel(row->needed % 10));
		REQUIRE((parts[AH_REQUIREMENT_TENS] != NULL) == (row->needed >= 10));
		if (row->needed >= 10) { REQUIRE(parts[AH_REQUIREMENT_TENS]->model->id == AH_Requirements_DigitModel(row->needed / 10)); }
		AH_Requirements_TickItems(&shown, true);
		AH_Requirements_Destroy(&shown);
	}
	REQUIRE(s_live == live);
}

// The gate behind each of Expanded's five doors.
static const int s_doorGate[ADV_RULES_DOOR_COUNT] = {
	[ADV_DOOR_BEACH_TO_GEMSTONE_VALLEY] = 0, [ADV_DOOR_GEMSTONE_VALLEY_TO_CUPS] = 3,
	[ADV_DOOR_BEACH_TO_GLACIER_PARK] = 1, [ADV_DOOR_LOST_RUINS_TO_GLACIER_PARK] = 1,
	[ADV_DOOR_GLACIER_PARK_TO_CITADEL_CITY] = 2,
};

// Returns the gates that are paid for.
static unsigned gates_look(void)
{
	static const int usual[4] = {1, 2, 3, 2};
	const AP_HubGates *drawn = ap_content_plan_hub_gates();
	unsigned open = 0;
	for (int i = 0; i < 4; ++i)
	{
		const unsigned mask = drawn->present ? drawn->gate[i].mask : 1u << 14;
		if (gates_owned(mask) >= (drawn->present ? drawn->gate[i].count : usual[i])) { open |= 1u << i; }
	}
	for (int door = 0; door < ADV_RULES_DOOR_COUNT; ++door)
	{
		const int gate = s_doorGate[door];
		const unsigned mask = drawn->present ? drawn->gate[gate].mask : 1u << 14;
		const bool paid = open & (1u << gate);
		struct AdventureUnlockProgress rows[ADV_RULES_MAX_CLAUSES] = {0};
		REQUIRE(AdventureSession_ShownDoorRequirements(door, rows) == 1);
		REQUIRE(rows[0].family == ((mask & (mask - 1)) != 0));
		if (rows[0].family)
		{
			REQUIRE(rows[0].counter == (mask & 14u ? ADV_COUNTER_RELICS : mask & 0x1f0u ? ADV_COUNTER_TOKENS : ADV_COUNTER_GEMS));
			gates_models(rows);
		}
		REQUIRE(rows[0].owned == gates_owned(mask) && (rows[0].owned >= rows[0].needed) == paid);
		REQUIRE((rows[0].counter == ADV_COUNTER_KEYS) == (mask == 1u << 14));
		REQUIRE(AdventureSession_DoorRequirementMet(door) == paid);
		AdventureSession_OpenDoor(door);
		REQUIRE(AdventureSession_DoorOpen(door) == paid);
	}
	const bool hubs[5] = {open & 1, true, open & 1, open & 2, (open & 6) == 6};
	for (int hub = 0; hub < 5; ++hub)
	{
		char price[32];
		REQUIRE(APHub_CanTravel(hub, price, sizeof(price)) == hubs[hub]);
		if (!hubs[hub]) { REQUIRE(atoi(price) > 0 && strchr(price, ' ')); }
		int pads[AP_HUB_NODES];
		const int count = APHub_Nodes(hub, pads);
		for (int i = 0; i < count; ++i)
		{
			struct APHubRow row;
			if (!hub && pads[i] == AP_HUB_GARAGE && !drawn->present) { continue; }
			REQUIRE(APHub_Row(hub, pads[i], 0, &row));
			const bool way = pads[i] >= 100 && pads[i] < 105 ? (open & 9) == 9 : hubs[hub];
			REQUIRE(!strstr(row.reason, drawn->present ? "GATE " : "HUB KEYS") == way);
			REQUIRE(way || !row.launch);
		}
	}
	return open;
}

static void gates_garages(bool all)
{
	for (int garage = 0; garage < 4; ++garage)
	{
		const ctr_req *price = &ctr_cfg.boss_req[garage];
		struct AdventureUnlockProgress rows[ADV_RULES_MAX_CLAUSES];
		const bool one = price->type >= 1 && price->type <= 8;
		REQUIRE(AdventureSession_ShownBossRequirements(N_SANITY_BEACH + garage, rows) == one);
		if (one) { REQUIRE(rows[0].needed == price->count && (rows[0].counter == ADV_COUNTER_TROPHIES) == (price->type == 1)); }
		if (price->type >= 6 && price->type <= 8)
		{
			const unsigned masks[] = {0x1f0u, 14u, 0x3e00u};
			const int counters[] = {ADV_COUNTER_TOKENS, ADV_COUNTER_RELICS, ADV_COUNTER_GEMS};
			REQUIRE(rows[0].family && rows[0].counter == counters[price->type - 6]);
			REQUIRE(rows[0].owned == gates_owned(masks[price->type - 6]));
			gates_models(rows);
		}
		struct AdventureGarageView view;
		AdventureSession_Garage(N_SANITY_BEACH + garage, &view);
		REQUIRE(view.available && view.enterable == all);
	}
}

static void run_gates(void)
{
	wait_live();
	unsigned open = gates_look();
	REQUIRE(!open);
	gates_garages(false);
	int moments = 0;
	for (int item = 0; item < 15; ++item)
	{
		printf("item%d\n", item);
		for (int i = 0; i < 2500 && APHub_ItemCount(item) < 20; ++i) { poll(); }
		REQUIRE(APHub_ItemCount(item) >= 20);
		for (int i = 0; i < 20; ++i) { poll(); }
		const unsigned now = gates_look();
		REQUIRE((now & open) == open);
		moments += now != open;
		open = now;
	}
	REQUIRE(open == 15);
	gates_garages(true);
	unsigned hubs = 0;
	for (int pad = 0; pad < 105; ++pad)
	{
		const ctr_content_pad *plan = ap_content_plan_pad(pad);
		if (plan && !(hubs & (1u << (plan->hub - GEM_STONE_VALLEY))) && race_pad(pad, NULL)) { hubs |= 1u << (plan->hub - GEM_STONE_VALLEY); }
	}
	printf("gates %d %d\n", moments, __builtin_popcount(hubs));
}

static int s_gridMost;

static void meet_grid(void)
{
	unsigned bases = 0;
	int customs = 0;
	for (int i = 0; i < s_karts; ++i)
	{
		REQUIRE(!(bases & 1u << data.characterIDs[i]));
		bases |= 1u << data.characterIDs[i];
		customs += i && seat_racer(i) >= VELO;
	}
	REQUIRE(customs <= (s_karts - 1) / 2);
	if (s_karts > s_gridMost) { s_gridMost = s_karts; }
	if (!ap_seedcfg_hit_encounters()) { return; }
	const int last = s_karts - 1, racer = seat_racer(last);
	const long check = racer < VELO ? 35025000 + racer : ctr_cfg.custom_racer_item[racer - VELO];
	if (ap_net_location_checked(check)) { return; }
	game.drivers[last] = &drivers[1]; // this harness has two karts, so one takes the last seat
	drivers[1].driverID = last;
	REQUIRE(ArchipelagoSession_Hit(&drivers[1], 2, &drivers[0], 0));
	wait_for((int)check);
	game.drivers[last] = last == 1 ? &drivers[1] : NULL;
	drivers[1].driverID = 1;
}

static void run_grid(void)
{
	wait_live();
	tiger_art();
	puts("ready");
	for (int i = 0; i < 2500 && (APHub_ItemCount(14) < 20 || !ap_net_location_checked(35011104)); ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	int raced = 0, large = 0, full = 0;
	for (int pad = 0; pad < 105; ++pad)
	{
		const ctr_content_pad *plan = ap_content_plan_pad(pad);
		if (!plan || !race_pad(pad, meet_grid)) { continue; }
		++raced;
		large += plan->karts > 0;
		full += plan->karts > 0 && s_karts == plan->karts;
	}
	REQUIRE(raced >= 8 && large >= 6 && full >= large / 2);
	printf("grid %d %d %d %d\n", raced, large, full, s_gridMost);
}

static void run_pinned(void)
{
	wait_live();
	puts("ready");
	for (int i = 0; i < 2500 && APHub_ItemCount(14) < 20; ++i) { poll(); }
	for (int i = 0; i < 50; ++i) { poll(); }
	REQUIRE(ap_content_plan_pad(6)->package_index >= 0 && ap_content_plan_pad(12)->cortex && ap_content_plan_pad(10)->retail_id == CRASH_COVE);
	REQUIRE(race_pad(6, NULL) && race_pad(12, NULL) && race_pad(10, NULL));
	puts("pinned");
}
