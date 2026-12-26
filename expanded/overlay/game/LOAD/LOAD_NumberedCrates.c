#include <common.h>
#if defined(CTR_EXPANDED_AP)
#include <game/adventure-rules/ArchipelagoCrates.h>
#include <ap_box_edge_logic.h>
#include <ap_relic_paint.h>

// The time crates of -10 to 10 seconds a room can ask for. The mesh, wood and
// the faces 1 to 3 come from the player's disc, the other faces are painted
// from them. Direct-colour pages in the VRAM extension keep the track's own
// textures untouched.
enum
{
	CRATE_LOWEST = -10,
	CRATE_VALUES = 21,
	CRATE_LAYOUTS = 20,
	CRATE_FACE = 64,
	CRATE_EDGE = 16,
	CRATE_FACES_PER_PAGE = NATIVE_VRAM_EXTENSION_PAGE_HEIGHT / CRATE_FACE,
	CRATE_PAGES = (CRATE_VALUES + CRATE_FACES_PER_PAGE - 1) / CRATE_FACES_PER_PAGE,
	// The last page holds one face, then the edges.
	CRATE_EDGE_PAGE = CRATE_PAGES - 1,
	CRATE_EDGE_KINDS = 6, // freeze, penalty and neutral wood, each also lit
	CRATE_LAST_PAGE_HEIGHT = CRATE_FACE + CRATE_EDGE_KINDS * CRATE_EDGE,
	CRATE_DIRECT_COLOR = 0x100,
	CRATE_BLEND_BITS = 0x60,
};
CTR_STATIC_ASSERT(CRATE_VALUES % CRATE_FACES_PER_PAGE == 1);

struct NumberedCrate
{
	struct Model model;
	struct ModelHeader header;
	struct TextureLayout layouts[CRATE_LAYOUTS];
	struct TextureLayout *refs[CRATE_LAYOUTS];
};
static struct NumberedCrate s_numberedCrates[CRATE_VALUES][2];
static struct NativeVramExtensionPlace s_numberedCratePlace;
static bool s_numberedCratesReady;
static u16 s_numberedCratePages[CRATE_PAGES][NATIVE_VRAM_EXTENSION_PAGE_HEIGHT * NATIVE_VRAM_EXTENSION_PAGE_WIDTH];

int AP_RelicArtPrepare(void) { return s_numberedCratesReady; }

struct Model *AP_RelicArtModel(int value, int warning)
{
	const unsigned int index = (unsigned int)(value - CRATE_LOWEST);
	return s_numberedCratesReady && index < CRATE_VALUES ? &s_numberedCrates[index][warning != 0].model : NULL;
}

void LOAD_ResetNumberedCrates(void)
{
	NativeVramExtension_Free(&s_numberedCratePlace);
	s_numberedCratesReady = false;
}

static bool NumberedCrates_Rect(const struct TextureLayout *t, AP_BoxEdgeRect *rect)
{
	const u8 uv[] = {t->u0, t->v0, t->u1, t->v1, t->u2, t->v2, t->u3, t->v3};
	return AP_BoxEdge_RectFromLayout(uv, t->tpage, t->clut, rect);
}

// Decodes a model's 64x64 face, and its 16x16 wood edge when asked for.
static bool NumberedCrates_Decode(const struct BorrowedModelCopy *copy, const u8 *vram, int size, AP_RelicPixel *face, AP_RelicPixel *edge)
{
	bool haveFace = false, haveEdge = edge == NULL;
	for (int i = 0; i < copy->layoutCount; i++)
	{
		AP_BoxEdgeRect rect;
		if (!NumberedCrates_Rect((const struct TextureLayout *)(copy->bytes + copy->layouts[i]), &rect)) { return false; }
		if (!haveFace && AP_BoxEdge_IsFaceRect(&rect))
		{
			haveFace = AP_BoxEdge_Decode4bpp(vram, size, &rect, &face->r, CRATE_FACE);
		}
		else if (!haveEdge && AP_BoxEdge_IsWoodRect(&rect))
		{
			haveEdge = AP_BoxEdge_Decode4bpp(vram, size, &rect, &edge->r, CRATE_EDGE);
		}
	}
	return haveFace && haveEdge;
}

// Reads the three time crates from the Relic Race version of a track, and the
// blank planks from the Wumpa crate of the ordinary one.
static bool NumberedCrates_Read(struct BigHeader *bigfile, struct BorrowedModelCopy crates[3])
{
	static const s16 ids[] = {STATIC_TIME_CRATE_01, STATIC_TIME_CRATE_02, STATIC_TIME_CRATE_03};
	const int header = sizeof(u32);
	bool read = true;
	for (int blank = 0; blank <= 1 && read; blank++)
	{
		const int lod = blank ? LOAD_LEVEL_LOD_1P : LOAD_LEVEL_LOD_RELIC;
		int levSize = 0, vramSize = 0;
		u8 *lev = LOAD_ReadFileToHost(bigfile, LOAD_GetBigfileIndex(DINGO_CANYON, lod, LVI_LEV), &levSize);
		u8 *vram = LOAD_ReadFileToHost(bigfile, LOAD_GetBigfileIndex(DINGO_CANYON, lod, LVI_VRAM), &vramSize);
		read = lev != NULL && vram != NULL && levSize >= header + (int)sizeof(struct Level);
		for (int i = 0; i < (blank ? 1 : 3) && read; i++)
		{
			struct BorrowedModelCopy planks, *copy = blank ? &planks : &crates[i];
			read = LOAD_CopyBorrowedModel(lev + header, (u32)(levSize - header), blank ? PU_FRUIT_CRATE : ids[i], copy) &&
			       (blank || copy->layoutCount == CRATE_LAYOUTS) &&
			       NumberedCrates_Decode(copy, vram, vramSize, blank ? apRelicSource.planks[0] : apRelicSource.retail[i][0],
			                             blank || i ? NULL : apRelicSource.edge[0]);
		}
		free(lev);
		free(vram);
	}
	if (read) { AP_RelicPickColours(); }
	return read && apRelicSource.ready;
}

static u16 NumberedCrates_Texel(AP_RelicPixel p)
{
	return p.a ? (u16)(0x8000 | p.r >> 3 | p.g >> 3 << 5 | p.b >> 3 << 10) : 0;
}

static void NumberedCrates_Paint(void)
{
	static AP_RelicPixel face[CRATE_FACE * CRATE_FACE];
	for (int i = 0; i < CRATE_VALUES; i++)
	{
		AP_RelicPaintFace(face, CRATE_FACE, i + CRATE_LOWEST);
		u16 *out = &s_numberedCratePages[i / CRATE_FACES_PER_PAGE][i % CRATE_FACES_PER_PAGE * len(face)];
		for (int j = 0; j < (int)len(face); j++) { out[j] = NumberedCrates_Texel(face[j]); }
	}
	for (int y = 0; y < CRATE_EDGE; y++)
	{
		for (int x = 0; x < CRATE_EDGE; x++)
		{
			const AP_RelicPixel wood = apRelicSource.edge[y][x];
			const AP_RelicPixel kinds[] = {wood, AP_RelicWood(-1, wood.r), AP_RelicWood(0, wood.r)};
			for (int kind = 0; kind < CRATE_EDGE_KINDS; kind++)
			{
				const AP_RelicPixel p = kinds[kind / 2];
				s_numberedCratePages[CRATE_EDGE_PAGE][(CRATE_FACE + kind * CRATE_EDGE + y) * NATIVE_VRAM_EXTENSION_PAGE_WIDTH + x] =
				    NumberedCrates_Texel(kind % 2 ? AP_RelicBrighten(p) : p);
			}
		}
	}
}

static bool NumberedCrates_Place(void)
{
	struct NativeVramExtensionImages images = {.pageCount = CRATE_PAGES};
	for (int i = 0; i < CRATE_PAGES; i++)
	{
		images.pageHeights[i] = i == CRATE_EDGE_PAGE ? CRATE_LAST_PAGE_HEIGHT : NATIVE_VRAM_EXTENSION_PAGE_HEIGHT;
		images.pages[i] = s_numberedCratePages[i];
	}
	return NativeVramExtension_Place(&s_numberedCratePlace, &images, LOAD_UploadTexels);
}

// The layouts belong to the variant, so a crate that changes its number never
// changes a crate already queued for drawing.
static bool NumberedCrates_Build(const struct Model *source, int value, int lit)
{
	const int index = value - CRATE_LOWEST;
	const int edgeKind = (value > 0 ? 0 : value < 0 ? 2 : 4) + lit;
	struct NumberedCrate *crate = &s_numberedCrates[index][lit];
	crate->model = *source;
	crate->header = source->headers[0];
	crate->model.headers = &crate->header;
	crate->header.ptrTexLayout = crate->refs;
	for (int i = 0; i < CRATE_LAYOUTS; i++)
	{
		struct TextureLayout *t = &crate->layouts[i];
		*t = *source->headers[0].ptrTexLayout[i];
		crate->refs[i] = t;
		AP_BoxEdgeRect rect;
		if (!NumberedCrates_Rect(t, &rect)) { return false; }
		const bool edge = AP_BoxEdge_IsWoodRect(&rect);
		if (!edge && !AP_BoxEdge_IsFaceRect(&rect)) { return false; }
		const int page = edge ? CRATE_EDGE_PAGE : index / CRATE_FACES_PER_PAGE;
		const int du = -rect.minU;
		const int dv = (edge ? CRATE_FACE + edgeKind * CRATE_EDGE : index % CRATE_FACES_PER_PAGE * CRATE_FACE) - rect.minV;
		t->u0 += du; t->u1 += du; t->u2 += du; t->u3 += du;
		t->v0 += dv; t->v1 += dv; t->v2 += dv; t->v3 += dv;
		t->clut = 0;
		t->tpage = NATIVE_VRAM_EXTENSION_PAGE_BIT | CRATE_DIRECT_COLOR | (t->tpage & CRATE_BLEND_BITS) | s_numberedCratePlace.pageSlot[page];
	}
	return true;
}

// Before the level's crates are born. A room that needs these models without
// them refuses the race instead of showing wrong numbers.
static void LOAD_StoreNumberedCrates(struct GameTracker *gGT, struct BigHeader *bigfile)
{
	if (!ArchipelagoSession_NumbersCrates()) { return; }
	if (!s_numberedCratesReady)
	{
		struct BorrowedModelCopy crates[3];
		bool ready = NumberedCrates_Read(bigfile, crates);
		if (ready)
		{
			for (int i = 0; i < 3; i++) { LOAD_RunPtrMap((char *)crates[i].bytes, crates[i].pointers, crates[i].pointerCount); }
			NumberedCrates_Paint();
			ready = NumberedCrates_Place();
		}
		for (int i = 0; i < CRATE_VALUES * 2 && ready; i++)
		{
			const int value = i / 2 + CRATE_LOWEST;
			ready = NumberedCrates_Build((const struct Model *)crates[value == 3 ? 2 : value == 2 ? 1 : 0].bytes, value, i % 2);
		}
		if (!ready)
		{
			LOAD_ResetNumberedCrates();
			Platform_LogWarn("[Archipelago] Cannot prepare the numbered time crates\n");
			return;
		}
		s_numberedCratesReady = true;
	}
	// The crate counter shows this model, which a custom track can lack.
	if (gGT->modelPtr[STATIC_TIME_CRATE_01] == NULL) { gGT->modelPtr[STATIC_TIME_CRATE_01] = AP_RelicArtModel(1, 0); }
}
#endif
