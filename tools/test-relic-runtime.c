// cc -m32 -DCTR_NATIVE -DCTR_AP -DCTR_INTERNAL -DCTR_CUSTOM_TRACKS -DBUILD=926 -I . -I include
//    -ffunction-sections -fdata-sections -Wl,--gc-sections
//    -o /tmp/test-relic-runtime tools/test-relic-runtime.c
// Reuse the production crate collision, fill and disc fixtures. With local
// CTR_TEST_FILL_ASSETS this runs every pickup against the real donor models.
#define CTR_TEST_RELIC_RUNTIME
#include "test-track-fill.c"
#include "../ap/ap_relic_runtime.c"

ctr_seed_config ctr_cfg;
static int exits, notices;
void AP_FeedNoticeLine(const char *text) { assert(text && *text); notices++; }
void UI_RaceEnd_ExitToMap(void) { exits++; }

static struct InstDef defs[3];
static void attempt(int filled)
{
	static const ctr_content_fill_crate crates[] = {
		{{1000, 0, 0}, 1, {0}}, {{2000, 0, 0}, 2, {0}}, {{3000, 0, 0}, 3, {0}},
	};
	AP_RelicRuntimeReset();
	memset(&driver, 0, sizeof driver);
	memset(instances, 0, sizeof instances);
	memset(crate_objects, 0, sizeof crate_objects);
	memset(&tracker, 0, sizeof tracker);
	thread_count = born = 0;
	driver.instSelf = &kart;
	kart.thread = &kart_thread;
	kart_thread.object = &driver;
	tracker.drivers[0] = &driver;
	tracker.levelID = 3;
	tracker.numPlyrCurrGame = 1;
	tracker.gameMode1 = RELIC_RACE | ADVENTURE_MODE;
	tracker.level1 = &level;
	tracker.elapsedTimeMS = 32;
	level.numInstances = filled ? 0 : 3;
	level.ptrInstDefs = defs;
	context.mode = AP_CONTENT_MODE_RELIC;
	context.physicalPad = 3;
	context.seedEpoch = 1;
	strcpy(context.trackID, "custom/fixture");
	context.levSha256[0] = package.lev_sha256[0] = 'a';
	context.vrmSha256[0] = package.vrm_sha256[0] = 'v';
	package.fill_crate_count = filled ? 3 : 0;
	package.fill_crates = crates;
	AP_RelicRuntimeRegisterHud(&tracker);
	assert(!!tracker.modelPtr[STATIC_TIME_CRATE_01] == !!(apRelicSettings.mode || apRelicSettings.levels));
	if (filled)
	{
		tracker.JitPools.instance.free.count = 3;
		AP_TrackFillSpawn(&tracker);
		assert(born == 3);
	}
	else
	{
		for (int i = 0; i < 3; ++i)
		{
			instances[i].instDef = &defs[i];
			defs[i].ptrInstance = &instances[i];
			instances[i].model = defs[i].model = apFillCrateModels[i];
			instances[i].scale.x = 0x1000;
		}
		tracker.timeCratesInLEV = 3;
	}
	AP_RelicRuntimeStart(&tracker);
}

static void pickup(int i, int filled)
{
	if (filled)
	{
		driver.posPrev.x = driver.posCurr.x = (i+1) * 1000 * 256;
		AP_RelicRuntimeTick(&tracker);
	}
	else
	{
		struct ScratchpadStruct collision = {0};
		collision.Input1.modelID = DYNAMIC_PLAYER;
		RB_CrateTime_LInC(&instances[i], &kart_thread, &collision);
	}
}

int main(void)
{
	sdata_static.gGT = &tracker;
	sdata_static.ptrBigfile1 = &bigfile;
	sdata_static.Loading.stage = LOAD_IDLE;
	ctr_relic_config *cfg = &ctr_cfg.relic_boxes;
	assert(AP_RelicRuntimePrepare() && !asset_reads);
	cfg->mode = CTR_RELIC_STATIC;
	assert(!AP_RelicRuntimePrepare());
	asset_dir = getenv("CTR_TEST_FILL_ASSETS");
	if (asset_dir)
	{
		assert(!AP_TrackFillPrepare());
		assert(AP_TrackFillPrepare());
		check_relic_pages();
	}
	else
	{
		// The production CI runner has no disc. Stand in only for the verified
		// model pointers and keep the real runtime, collision and timers.
		models[0].id = STATIC_TIME_CRATE_01;
		models[1].id = STATIC_TIME_CRATE_02;
		models[2].id = STATIC_TIME_CRATE_03;
		for (int i = 0; i < 3; i++) apFillCrateModels[i] = &models[i];
		for (int i = 0; i < 21; i++)
			for (int j = 0; j < 2; j++) apRelicVariants[i][j].model.id = STATIC_TIME_CRATE_01;
		apRelicArtReady = apFillAssetState = 1;
	}

	for (int v = -10; v <= 10; v++)
	{
		memset(cfg->weights, 0, sizeof cfg->weights);
		cfg->weights[v + 10] = 1;
		assert(AP_RelicRuntimePrepare());
		for (int filled = 0; filled <= 1; filled++)
		{
			attempt(filled);
			assert(AP_RelicRuntimeActive());
			tracker.frozenTimeRemaining = 96;
			tracker.elapsedEventTime = driver.timeElapsedInRace = 320;
			for (int i = 0; i < 3; i++)
			{
				assert(instances[i].model == AP_RelicArtModel(v, 0));
				pickup(i, filled);
				pickup(i, filled);
				assert(driver.numTimeCrates == i + 1 && instances[i].scale.x == 0);
				assert(tracker.timeCrateTypeSmashed == v && driver.PickupTimeboxHUD.cooldown == 10);
			}
			assert(driver.numTimeCrates == tracker.timeCratesInLEV);
			assert(tracker.elapsedEventTime == 320 + (v < 0 ? -v * 2880 : 0));
			assert(driver.timeElapsedInRace == tracker.elapsedEventTime);
			assert(tracker.frozenTimeRemaining == 96 + (v > 0 ? v * 2880 : 0));
		}
		char text[8];
		int color = AP_RelicPickupLabel(text, sizeof text, v);
		assert(color == (v < 0 ? RED : v > 0 ? PERIWINKLE : GRAY));
		assert(atoi(text) == -v && text[0] == (v < 0 ? '+' : v > 0 ? '-' : '0'));
	}
	puts("PASS: 21 values on placed and generated crates, signed HUD, frozen penalties, perfect counters");
	char balance[24];
	assert(!AP_RelicFreezeLabel(balance, sizeof balance, 0));
	assert(AP_RelicFreezeLabel(balance, sizeof balance, 1) && !strcmp(balance, "FREEZE 0.1"));
	assert(AP_RelicFreezeLabel(balance, sizeof balance, 960) && !strcmp(balance, "FREEZE 1.0"));
	assert(AP_RelicFreezeLabel(balance, sizeof balance, 96001) && !strcmp(balance, "FREEZE 100.1"));

	// A custom layout can contain only PU_TIME aliases. The normal level
	// initializer has neither counted nor enabled these instances.
	struct Model aliases[3] = {0};
	attempt(0);
	AP_RelicRuntimeReset();
	tracker.timeCratesInLEV = 0;
	for (int i = 0; i < 3; i++)
	{
		aliases[i].id = PU_TIME_CRATE_1 + i;
		instances[i].model = defs[i].model = &aliases[i];
	}
	AP_RelicRuntimeStart(&tracker);
	assert(AP_RelicRuntimeActive() && tracker.timeCratesInLEV == 3);
	for (int i = 0; i < 3; i++)
	{
		assert(instances[i].flags & DRAW_COLLISION_MASK);
		pickup(i, 0);
	}
	assert(driver.numTimeCrates == 3 && tracker.frozenTimeRemaining == 30 * 960);

	cfg->mode = CTR_RELIC_CYCLING;
	cfg->interval_ms = 500;
	cfg->behavior = CTR_RELIC_SIMULTANEOUS_SHARED;
	cfg->weights[0] = 1;
	assert(AP_RelicRuntimePrepare());
	attempt(0);
	const struct AP_RelicRun initial = apRelicRun;
	tracker.gameMode1 |= PAUSE_ALL;
	AP_RelicRuntimeTick(&tracker);
	tracker.gameMode1 &= ~PAUSE_ALL;
	tracker.trafficLightsTimer = 1;
	AP_RelicRuntimeTick(&tracker);
	assert(!apRelicRun.elapsed);
	tracker.trafficLightsTimer = 0;
	tracker.frozenTimeRemaining = 9600;
	int changed = 0, warned = 0;
	for (int i = 0; i < 120; ++i)
	{
		int before = apRelicRun.boxes[0].cycle.value;
		MainFrame_AdvanceRaceClock(&tracker);
		AP_RelicRuntimeTick(&tracker);
		ctr_relic_cycle *c = &apRelicRun.boxes[0].cycle;
		changed += c->value != before;
		warned += c->warning;
		assert(instances[1].model == AP_RelicArtModel(c->value, c->warning));
		assert(instances[1].model == instances[0].model);
		assert(!tracker.elapsedEventTime);
	}
	assert(changed && warned);
	struct AP_RelicLiveBox probe = apRelicRun.boxes[0];
	probe.cycle.value = 9;
	probe.cycle.next = 10;
	probe.cycle.warning = 1;
	int savedRank = apRelicRun.rank;
	apRelicRun.rank = 3;
	AP_RelicShow(&probe);
	assert(probe.inst->model == AP_RelicArtModel(10, 0));
	apRelicRun.rank = savedRank;
	AP_RelicShow(&apRelicRun.boxes[0]);
	unsigned id = AP_RelicQuickSaveId();
	AP_RelicQuickSaved(id);
	assert(id && AP_RelicQuickCanRestore(id));
	AP_RelicRuntimeTick(&tracker);
	AP_RelicQuickRestore();
	assert(apRelicRun.elapsed == 120 * 32);
	attempt(0);
	assert(!AP_RelicQuickCanRestore(id) && !memcmp(&initial, &apRelicRun, sizeof initial));
	puts("PASS: timing, warnings, shared rolls, reset, deterministic retry and quick-state scope");

	memset(cfg->weights, 0, sizeof cfg->weights);
	assert(AP_RelicRuntimePrepare());
	attempt(0);
	assert(AP_RelicRuntimeFailed() && !AP_RelicRuntimeActive());
	AP_RelicRuntimeTick(&tracker);
	AP_RelicRuntimeTick(&tracker);
	assert(exits == 1 && notices == 1);
	cfg->mode = CTR_RELIC_OFF;
	assert(AP_RelicRuntimePrepare());
	attempt(0);
	assert(!AP_RelicRuntimeFailed() && !AP_RelicRuntimeActive());
	pickup(1, 0);
	assert(driver.numTimeCrates == 1 && tracker.frozenTimeRemaining == 1920);
	puts("PASS: fail closed on empty mix, unmodified vanilla collision");
	for (int v = -10; v <= 10; ++v)
	for (int level = 0; level <= 5; ++level) {
		int sum = 0;
		for (int q = 0; q < 4; ++q) {
			int r = ctr_relic_reward(v, q, level);
			assert(r >= v && r <= 10);
			if (level) assert(r >= ctr_relic_reward(v, q, level-1));
			sum += r - v;
		}
		const int expected[] = {0, 1, 2, 4, 5, 6};
		if (v <= 8) assert(sum == expected[level]);
	}
	cfg->levels = 5;
	cfg->upgrade_seed = 4332;
	for (int mode = 0; mode <= 2; ++mode) {
		cfg->mode = mode;
		cfg->weights[9] = 1;
		cfg->received = 0;
		assert(AP_RelicRuntimePrepare());
		attempt(0);
		int q = apRelicRun.boxes[0].quarter;
		cfg->received = 5;
		pickup(0, 0);
		assert(tracker.timeCrateTypeSmashed == (mode ? -1 : 1));
		for (int level = 0; level <= 5; ++level) {
			cfg->received = level;
			attempt(0);
			assert(apRelicRun.boxes[0].quarter == q);
			int v = ctr_relic_reward(mode ? -1 : 1, q, level);
			assert(instances[0].model == AP_RelicArtModel(v, 0));
			pickup(0, 0);
			assert(tracker.timeCrateTypeSmashed == v);
		}
	}
	puts("PASS: progressive vanilla, static, cycling, penalties, retry and rank latch");
	return 0;
}
