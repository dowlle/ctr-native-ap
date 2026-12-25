// Exercise the real atlas, extension allocator, spawn and contact rules.
// The room, JIT pools and GPU transfers are test doubles.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/RenderBucket/RenderVertex.h>
#include <platform/native_renderer_types.h>
#include <game/adventure-rules/ArchipelagoBoxes.c>
#include <game/231/chaos/RB_ChaosVacuum.c>

struct sData sdata_static;
static struct GameTracker game;
static struct Level level;
static struct Driver racer;
static struct Instance kart, projectile, shards, pool[BOX_LIMIT];
static bool used[BOX_LIMIT], checked[BOX_LIMIT], ghost, reject, full;
static int count, deaths, hits, sent, sounds, uploads;
static FILE *disc;
static int discReads;
static bool reportedWood;
static bool vacuumActive, hardCrates;
static struct Instance *replaced;
bool Chaos_IsGhost(const struct Driver *driver) { return false; }
bool Chaos_IsActiveForDriver(ChaosEffectId effect, const struct Driver *driver)
{
	return effect == CHAOS_EFFECT_VACUUM_CLEANER ? vacuumActive : effect == CHAOS_EFFECT_UNBREAKABLE && hardCrates;
}

void AP_LogLine(const char *msg) { reportedWood = strstr(msg, "Retail wood and Wumpa") != NULL; }
CdlLOC *CdIntToPos(int position, CdlLOC *base)
{
	CTR_TEST_CHECK_EQ(position, 0, "BIGFILE base");
	*base = (CdlLOC){0};
	return base;
}
int NativeCD_ReadSectorsAt(const CdlLOC *base, unsigned int offset, unsigned int sectors, void *data)
{
	(void)base;
	++discReads;
	return disc && !fseek(disc, (long)offset * LOAD_CD_DATA_SECTOR_SIZE, SEEK_SET) &&
	       fread(data, LOAD_CD_DATA_SECTOR_SIZE, sectors, disc) == sectors;
}

static unsigned attempt = 1;
static bool offline;
unsigned ArchipelagoSession_BoxAttempt(void) { return attempt; }
const char *ArchipelagoSession_RaceNotice(void) { return offline ? "AP RECONNECTING" : NULL; }
int ArchipelagoSession_BoxCount(void) { return offline ? 0 : count; }
bool ArchipelagoSession_Box(int i, struct APBoxSpot *spot)
{
	if (i < 0 || i >= count || checked[i]) { return false; }
	*spot = (struct APBoxSpot){.code = 12345678910LL + i, .number = i + 1, .x = 400 * i,
	                           .color = i % AP_BOX_COLOUR_COUNT, .ghost = ghost, .crate = i ? NULL : replaced};
	return true;
}
bool ArchipelagoSession_BreakBox(int i, long long code)
{
	++hits;
	if (reject || checked[i] || code != 12345678910LL + i) { return false; }
	checked[i] = true;
	++sent;
	return true;
}
static void IgnoreUpload(int x, int y, int w, int h, const uint16_t *pixels)
{
	(void)x; (void)y; (void)w; (void)h; (void)pixels;
}
int LoadImage(RECT16 *rect, void *pixels)
{
	++uploads;
	CTR_TEST_CHECK(rect->y >= NATIVE_VRAM_EXTENSION_BANK_Y, "the AP atlas never overwrites PS1 assets");
	CTR_TEST_CHECK(rect->w == 64 && rect->h <= 256, "direct-colour tiles fit allocated page");
	CTR_TEST_CHECK(pixels == s_boxPages[uploads - 1], "the extension allocator uploads both source pages");
	return 0;
}
struct Instance *INSTANCE_Birth3D(struct Model *model, const char *name, struct Thread *th)
{
	(void)name; (void)th;
	if (full) { return NULL; }
	for (int i = 0; i < BOX_LIMIT; ++i)
	{
		if (used[i]) { continue; }
		used[i] = true;
		pool[i] = (struct Instance){.model = model, .flags = DRAW_COLLISION_MASK};
		return &pool[i];
	}
	return NULL;
}
void INSTANCE_Death(struct Instance *inst)
{
	int i = (int)(inst - pool);
	CTR_TEST_CHECK(i >= 0 && i < BOX_LIMIT && used[i], "only retire live pool entries");
	used[i] = false;
	++deaths;
}
void ConvertRotToMatrix(MATRIX *m, const SVec3 *rot) { (void)m; (void)rot; }
void RB_CrateAny_ThTick_Explode(struct Thread *t) { (void)t; }
struct Instance *INSTANCE_BirthWithThread(s32 id, const char *name, s32 size, s32 bucket, void *fn, s32 bytes, struct Thread *parent)
{
	(void)name; (void)size; (void)bucket; (void)fn; (void)bytes; (void)parent;
	CTR_TEST_CHECK_EQ(id, STATIC_CRATE_EXPLOSION, "retail shatter only");
	return &shards;
}
void PlaySound3D(u32 id, struct Instance *inst)
{
	CTR_TEST_CHECK(id == HOWL_SFX_TIME_CRATE_BREAK && inst == &shards, "one sound per shatter");
	++sounds;
}

static void TestReplacedCrate(void)
{
	static struct Instance crate = {.flags = DRAW_COLLISION_MASK | DRAW_TRANSPARENT};
	replaced = &crate;
	count = 1;
	memset(checked, 0, sizeof checked);
	ArchipelagoBoxes_Reset();
	memset(used, 0, sizeof used);
	uploads = 0;
	ghost = reject = full = false;
	game.gameMode1 = game.gameMode2 = 0;
	kart.matrix.t[0] = 9000;
	ArchipelagoBoxes_Frame();
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(s_boxes[0].inst && crate.flags == DRAW_TRANSPARENT, "a standing box keeps its crate away");
	kart.matrix.t[0] = 0;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(checked[0] && crate.flags == (DRAW_COLLISION_MASK | DRAW_TRANSPARENT), "breaking it returns the crate");
	replaced = NULL;
}

static void TestMesh(void)
{
	int malformed = 0;
	for (int i = 0; i < AP_BOX_FRAMED_NUM_VERTS; ++i)
	{
		const u8 *p = &s_boxFrame.vertices[3 * i];
		const RenderBucketVertex v = {p[0], p[1], p[2], 0};
		const struct RenderBucketPackedVertex packed = RenderVertex_Pack(&s_boxFrame.frame, &v);
		int xyz[] = {(s16)packed.xy, (s16)(packed.xy >> 16), (s16)packed.z};
		int outside = 0;
		for (int axis = 0; axis < 3; ++axis)
		{
			if (abs(xyz[axis]) == 384) { ++outside; }
			else if (abs(xyz[axis]) != 256) { ++malformed; }
		}
		if (outside != 1 && outside != 3) { ++malformed; }
	}
	CTR_TEST_CHECK_EQ(malformed, 0, "all 180 vertices decode to square corners or inner frame corners");
}

static void TestChallengeContacts(void)
{
	// Five earlier checks are already in the room journal.
	const int before = sent;
	count = 7;
	game.gameMode1 = ADVENTURE_MODE;
	game.gameMode2 = TOKEN_RACE;
	racer.heldItemID = HELD_ITEM_NONE;
	racer.PickupLetterHUD.numCollected = 2;
	kart.matrix.t[0] = 5 * 400;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(sent == before + 1 && checked[5] && !checked[6], "CTR contact checks only the touched AP spot");
	CTR_TEST_CHECK(racer.PickupLetterHUD.numCollected == 2 && racer.heldItemID == HELD_ITEM_NONE &&
	               !racer.numHeldItems && !racer.itemRollTimer, "CTR contact grants no letter or weapon");

	game.gameMode2 = 0;
	game.gameMode1 = ADVENTURE_MODE | RELIC_RACE;
	game.timeCratesInLEV = 24;
	game.frozenTimeRemaining = 111;
	game.timeCrateTypeSmashed = 2;
	racer.timeElapsedInRace = 6789;
	racer.numTimeCrates = 23;
	projectile.matrix.t[0] = 6 * 400;
	CTR_TEST_CHECK(!ArchipelagoBoxes_Weapon(&projectile, &racer, 2000, 0, 0), "Relic ignores a lingering projectile");
	ArchipelagoBoxes_Blast(&projectile, &racer, 250);
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(sent == before + 1 && !checked[6], "no blast pickup or repeated CTR spot in Relic");
	kart.matrix.t[0] = projectile.matrix.t[0];
	ArchipelagoBoxes_Frame();
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(sent == before + 2 && checked[6], "Relic contact checks the remaining AP spot once");
	CTR_TEST_CHECK(game.timeCratesInLEV == 24 && racer.numTimeCrates == 23 && game.frozenTimeRemaining == 111 &&
	               game.timeCrateTypeSmashed == 2 && racer.timeElapsedInRace == 6789,
	               "AP contact leaves the perfect bonus, time crates and clock untouched");
	CTR_TEST_CHECK(racer.heldItemID == HELD_ITEM_NONE && !racer.numHeldItems && !racer.itemRollTimer,
	               "Relic contact grants no weapon");
}

static void TestDiscTiles(void)
{
	int size = 0;
	u8 *file = BoxReadFile(LVI_LEV, &size);
	AP_BoxEdgeRect wood, face;
	if (!BoxFindTile(file, size, PU_RANDOM_CRATE, &wood) || !BoxFindTile(file, size, PU_FRUIT_CRATE, &face))
		CtrTest_Bail("missing retail crate layouts");
	CTR_TEST_CHECK(!BoxFindTile(file, size / 2, PU_RANDOM_CRATE, &wood), "reject truncated LEV");
	free(file);
	file = BoxReadFile(LVI_VRAM, &size);
	u8 slats[64 * 64 * 4], border[16 * 16 * 4];
	if (!file || !AP_BoxEdge_Decode4bpp(file, size, &wood, border, 16) ||
	    !AP_BoxEdge_Decode4bpp(file, size, &face, slats, 64)) { CtrTest_Bail("unreadable retail textures"); }
	free(file);
	AP_BoxColour_Recolour(0, border, 16, 16, 16);
	AP_BoxColour_Recolour(0, slats, 64, 64, 64);
	int bad = 0, logo = 0;
	for (int y = 0; y < 64; ++y)
	for (int x = 0; x < 64; ++x)
	{
		const bool mark = s_apBoxLogoMask[y * 8 + x / 8] & (1 << (x & 7));
		const u8 *p = mark ? &s_apBoxTextureAtlas[(y * AP_BOX_TEXTURE_ATLAS_W + AP_BOX_TEXTURE_FACE_X + x) * 4]
		                   : &slats[(y * 64 + x) * 4];
		if (mark) { ++logo; }
		const u16 pixel = p[3] ? 0x8000 | (p[0] / 8) | (p[1] / 8 * 32) | (p[2] / 8 * 1024) : 0;
		if (s_boxPages[0][y * 64 + x] != pixel) { ++bad; }
		if (x < 16 && y < 16)
		{
			p = &border[(y * 16 + x) * 4];
			const u16 woodPixel = p[3] ? 0x8000 | (p[0] / 8) | (p[1] / 8 * 32) | (p[2] / 8 * 1024) : 0;
			if (s_boxPages[1][(64 + y) * 64 + x] != woodPixel) { ++bad; }
		}
	}
	CTR_TEST_CHECK_EQ(logo, 2662, "native logo mask coverage");
	CTR_TEST_CHECK_EQ(bad, 0, "all 4,352 border, Wumpa and AP logo pixels match at PSX precision");
}

int main(int argc, char **argv)
{
	if (argc == 2)
	{
		disc = fopen(argv[1], "rb");
		sdata->ptrBigfile1 = malloc(LOAD_BIGFILE_HEADER_ALLOC_BYTES);
		if (!disc || !sdata->ptrBigfile1 || fread(sdata->ptrBigfile1, LOAD_BIGFILE_HEADER_ALLOC_BYTES, 1, disc) != 1)
			CtrTest_Bail("cannot open the local BIGFILE.BIG");
	}
	// Fragment the extension to exercise independent page relocation.
	struct NativeVramExtensionPlace spare, occupied;
	const struct NativeVramExtensionImages one = {.pageCount = 1};
	CTR_TEST_CHECK(NativeVramExtension_Place(&spare, &one, IgnoreUpload) &&
	               NativeVramExtension_Place(&occupied, &one, IgnoreUpload), "reserve a page for other custom content");
	NativeVramExtension_Free(&spare);
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.level1 = &level;
	game.numPlyrCurrGame = 1;
	game.drivers[0] = &racer;
	racer.instSelf = &kart;
	game.modelPtr[STATIC_CRATE_EXPLOSION] = &s_boxModels[0].model;
	count = 5;
	full = true;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK_EQ(hits, 0, "an invisible box cannot break");
	full = false;
	ghost = true;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK_EQ(uploads, 2, "two direct-colour pages uploaded once");
	CTR_TEST_CHECK_EQ(discReads, disc ? 2 : 0, "read the source pair only once");
	CTR_TEST_CHECK(reportedWood == (disc != NULL), "report disc and fallback art accurately");
	TestMesh();
	if (disc) { TestDiscTiles(); }
	CTR_TEST_CHECK_EQ(pool[0].matrix.t[1], 54, "floor anchor lift");
	CTR_TEST_CHECK(pool[0].flags & GHOST_DRAW_TRANSPARENT, "locked routes use transparent boxes");
	for (int c = 0; c < AP_BOX_COLOUR_COUNT; ++c)
	{
		struct TextureLayout *t = pool[c].model->headers->ptrTexLayout[0];
		CTR_TEST_CHECK(t->tpage & NATIVE_VRAM_EXTENSION_PAGE_BIT, "the layout addresses extension pixels");
		CTR_TEST_CHECK(GetTPageFormat(t->tpage) == TF_16_BIT && GetTPageBase(t->tpage) == (c < 4 ? 32 : 34),
		               "face uses its assigned non-contiguous direct colour page");
		struct TextureLayout *border = pool[c].model->headers->ptrTexLayout[2];
		CTR_TEST_CHECK(GetTPageBase(border->tpage) == 34 && border->v0 == 64 + c * 16, "wood below fifth face");
	}
	ArchipelagoBoxes_Blast(&projectile, &racer, 2000);
	CTR_TEST_CHECK(!ArchipelagoBoxes_Weapon(&projectile, &racer, -300, 0, 0), "projectiles pass through ghosts");
	CTR_TEST_CHECK_EQ(hits, 0, "ghost display is inert");
	ghost = false;
	racer.actionsFlagSet = ACTION_BOT;
	ArchipelagoBoxes_Frame();
	ArchipelagoBoxes_Blast(&projectile, &racer, 2000);
	racer.actionsFlagSet = 0;
	game.gameMode1 = PAUSE_ALL;
	ArchipelagoBoxes_Frame();
	game.gameMode1 = 0;
	CTR_TEST_CHECK_EQ(hits, 0, "bot and paused contacts ignored");
	reject = true;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(used[0] && hits == 1 && !sounds, "failed dispatch keeps the visible box");
	reject = false;
	ArchipelagoBoxes_Frame();
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(sent == 1 && sounds == 1 && !used[0], "one accepted contact shatters exactly once");

	struct Driver opponent = {0};
	projectile.matrix.t[0] = 600;
	CTR_TEST_CHECK(!ArchipelagoBoxes_Weapon(&projectile, &opponent, 200, 0, 0), "opponent weapons ignored");
	CTR_TEST_CHECK(ArchipelagoBoxes_Weapon(&projectile, &racer, 200, 0, 0), "fast projectile sweeps the crossing");
	projectile.matrix.t[0] = 1000;
	sdata->Loading.stage = LOAD_REQUESTED;
	ArchipelagoBoxes_Blast(&projectile, &racer, 250);
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK_EQ(sent, 2, "no mid-load contacts");
	sdata->Loading.stage = LOAD_IDLE;
	ArchipelagoBoxes_Blast(&projectile, &racer, 250);
	CTR_TEST_CHECK(sent == 4 && sounds == 4 && used[4], "blast breaks both near boxes only");
	offline = true;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(used[4] && !used[0] && s_boxes[4].spot.ghost && (pool[4].flags & GHOST_DRAW_TRANSPARENT),
	               "a disconnect ghosts only standing markers");
	ArchipelagoBoxes_Blast(&projectile, &racer, 2000);
	CTR_TEST_CHECK(sent == 4 && deaths == 4, "offline markers cannot dispatch checks");
	offline = false;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(used[4] && !s_boxes[4].spot.ghost && !(pool[4].flags & GHOST_DRAW_TRANSPARENT),
	               "live authorization restores the existing instance");
	offline = true;
	++attempt;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK_EQ(deaths, 5, "offline markers never cross attempts");
	offline = false;
	count = BOX_LIMIT;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(s_boxes[BOX_LIMIT - 1].inst && !s_boxes[0].inst, "restore only unchecked slots up to fifty");
	ArchipelagoBoxes_Reset();
	CTR_TEST_CHECK(deaths == 5 && !s_boxPlace.pageCount && !s_boxCount, "pool teardown forgets handles and frees VRAM");
	ArchipelagoBoxes_Blast(&projectile, &racer, 2000);
	CTR_TEST_CHECK_EQ(sent, 4, "expired handles never send");

	// Simulate other extended assets owning the last available page.
	NativeVramExtension_Free(&occupied);
	memset(used, 0, sizeof used);
	struct NativeVramExtensionPlace busy;
	const struct NativeVramExtensionImages images = {.pageCount = NATIVE_VRAM_EXTENSION_PAGE_LIMIT};
	CTR_TEST_CHECK(NativeVramExtension_Place(&busy, &images, IgnoreUpload), "all pages claimed");
	count = 5;
	ArchipelagoBoxes_Frame();
	CTR_TEST_CHECK(used[0] && pool[0].model->headers->ptrTexLayout == NULL, "full VRAM uses the AP fallback mesh");
	CTR_TEST_CHECK_EQ(uploads, 2, "no clobbering another asset's pixels");
	kart.matrix.t[0] = 1200;
	vacuumActive = true;
	ghost = true;
	ArchipelagoBoxes_Vacuum(Chaos_PullAPBox);
	CTR_TEST_CHECK_EQ(pool[0].matrix.t[0], 1600, "locked box stays put before visual refresh");
	ghost = false;
	hardCrates = true;
	ArchipelagoBoxes_Vacuum(Chaos_PullAPBox);
	CTR_TEST_CHECK_EQ(pool[0].matrix.t[0], 1600, "hard crate immunity");
	hardCrates = false;
	ArchipelagoBoxes_Vacuum(Chaos_PullAPBox);
	CTR_TEST_CHECK_EQ(pool[0].matrix.t[0], 1600 - CHAOS_VACUUM_STEP, "pull uses Expanded step");
	vacuumActive = false;
	ArchipelagoBoxes_Vacuum(Chaos_PullAPBox);
	CTR_TEST_CHECK_EQ(pool[0].matrix.t[0], 1600, "effect ending restores authored placement");
	vacuumActive = true;
	for (int i = 0; i < 10; ++i) { ArchipelagoBoxes_Vacuum(Chaos_PullAPBox); }
	CTR_TEST_CHECK(sent == 5 && checked[4] && !used[0] && sounds == 5, "eligible vacuum check sent exactly once");
	vacuumActive = false;
	TestChallengeContacts();
	ArchipelagoBoxes_Reset();
	NativeVramExtension_Free(&busy);
	if (disc) { fclose(disc); free(sdata->ptrBigfile1); }
	TestReplacedCrate();
	return CtrTest_Summary();
}
