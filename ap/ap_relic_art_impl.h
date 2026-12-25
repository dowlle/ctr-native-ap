// Included from ap_track_fill.c after the verified donor models and tiles.
#include "ap_relic_art.h"
#include "ap_relic_paint.h"

static void AP_RelicKeepSamples(const u8 *pixels)
{
	// AP_TrackFillDecodeTextures output: 0/2/4 are the near faces,
	// 6 is the edge, 11 the unlettered Wumpa face.
	for (int y = 0; y < 64; ++y)
	{
		for (int i = 0; i < 3; ++i)
		{
			int base = (i / 2 * 64 + y) * AP_FILL_TEXTURE_W + i % 2 * 128;
			memcpy(apRelicSource.retail[i][y], pixels + base * 4, 64 * 4);
		}
		memcpy(apRelicSource.planks[y], pixels + ((128 + y) * AP_FILL_TEXTURE_W + 192) * 4, 64 * 4);
		if (y < 16)
			memcpy(apRelicSource.edge[y], pixels + ((64 + y) * AP_FILL_TEXTURE_W + 128) * 4, 16 * 4);
	}
	AP_RelicPickColours();
}

// Byte UVs limit each texture page to 256x256. One page for freezes and
// neutral, one for penalties. Each carries up to 11 near faces at 64x64,
// 11 warning billboards at 32x32 and 4 frame tiles at 16x16.
static void AP_RelicPaint(AP_RelicPixel *page, int value, int index)
{
	const int stride = AP_RELIC_TEXTURE_SIZE;
	AP_RelicPixel *face = page + 64 * ((index / 4) * stride + index % 4);
	AP_RelicPixel *warning = page + 192 * stride + 32 * ((index / 8) * stride + index % 8);
	AP_RelicPaintFace(face, stride, value);
	for (int y = 0; y < 64; y += 2)
		for (int x = 0; x < 64; x += 2)
		{
			const AP_RelicPixel p = face[y * stride + x];
			warning[(y / 2) * stride + x / 2] =
			    x < 6 || y < 6 || x >= 58 || y >= 58 ? AP_RelicBrighten(p) : p;
		}
}

// Share geometry, command lists and hitbox type with the verified donor.
// Layout arrays belong to the variant so an in-flight primitive can never
// see another crate's newly rolled number.
struct AP_RelicVariant {
	struct Model model;
	struct ModelHeader lod[2];
	struct TextureLayout tiles[22];
	struct TextureLayout *refs[22];
};
static struct AP_RelicVariant apRelicVariants[21][2];
static unsigned apRelicPages[AP_RELIC_TEXTURE_PAGES];
static int apRelicArtReady;

static void AP_RelicBuildModel(int value, int warning, int page, int index)
{
	struct AP_RelicVariant *variant = &apRelicVariants[value + 10][warning];
	struct Model *src = apFillCrateModels[value == 3 ? 2 : value == 2 ? 1 : 0];
	variant->model = *src;
	memcpy(variant->lod, src->headers, sizeof variant->lod);
	variant->model.headers = variant->lod;
	variant->lod[0].ptrTexLayout = variant->refs;
	variant->lod[1].ptrTexLayout = variant->refs + 20;
	for (int i = 0; i < 22; ++i)
	{
		int farLod = i >= 20;
		struct TextureLayout *t = &variant->tiles[i];
		variant->refs[i] = t;
		*t = *src->headers[farLod].ptrTexLayout[farLod ? i-20 : i];
		const int edge = t->clut == apFillTiles[6].clut;
		int u = 64 * (index % 4), v = 64 * (index / 4), mask = 63;
		if (edge)
		{
			u = 192 + 16 * (2 * (value == 0) + warning);
			v = 240;
			mask = 15;
		}
		else if (farLod && warning)
		{
			u = 32 * (index % 8);
			v = 192 + 32 * (index / 8);
			mask = 31;
		}
		t->u0 = u + (t->u0 & mask); t->v0 = v + (t->v0 & mask);
		t->u1 = u + (t->u1 & mask); t->v1 = v + (t->v1 & mask);
		t->u2 = u + (t->u2 & mask); t->v2 = v + (t->v2 & mask);
		t->u3 = u + (t->u3 & mask); t->v3 = v + (t->v3 & mask);
		t->tpage = AP_TPAGE_TIME_CRATE_BITS | (t->tpage & 0x60) | page;
	}
}

int AP_RelicArtPrepare(void)
{
	if (apRelicArtReady) return 1;
	if (!AP_TrackFillPrepare() || !apRelicSource.ready) return 0;
	for (int p = 0; p < AP_RELIC_TEXTURE_PAGES; ++p)
	{
		// If only one upload succeeded, retry only the missing page.
		if (apRelicPages[p]) continue;
		const int size = AP_RELIC_TEXTURE_SIZE;
		AP_RelicPixel *pixels = calloc(size * size, sizeof *pixels);
		if (!pixels) return 0;
		for (int i = 0; i < (p ? 10 : 11); ++i)
		{
			const int value = p ? -1-i : i;
			AP_RelicPaint(pixels, value, i);
			for (int warning = 0; warning < 2; ++warning)
				AP_RelicBuildModel(value, warning, p+1, i);
		}
		for (int y = 0; y < 16; ++y)
			for (int x = 0; x < 16; ++x)
			{
				AP_RelicPixel wood = apRelicSource.edge[y][x];
				AP_RelicPixel *base = pixels + (240+y) * size + 192+x;
				base[0] = p ? AP_RelicWood(-1, wood.r) : wood;
				base[16] = AP_RelicBrighten(base[0]);
				base[32] = AP_RelicWood(0, wood.r);
				base[48] = AP_RelicBrighten(base[32]);
			}
		apRelicPages[p] = NativeRenderer_CreateRGBATextureChecked(size, size, (u8 *)pixels);
		free(pixels);
		if (!apRelicPages[p]) return 0;
		NativeGpu_SetRelicTexture(p+1, apRelicPages[p]);
	}
	apRelicArtReady = 1;
	AP_LogLine("[Relic] prepared 21 wooden time-box values from verified local assets\n");
	return 1;
}

struct Model *AP_RelicArtModel(int value, int warning)
{
	if (!apRelicArtReady || value < -10 || value > 10) return NULL;
	if (!warning && value >= 1 && value <= 3)
		return apFillCrateModels[value - 1];
	return &apRelicVariants[value + 10][warning != 0].model;
}

// INSTANCE_Birth copies a fixed 15 bytes. HUD instances can share these
// models, so only the spawn name plus model identifies a placed fill box.
static const char apRelicFillName[16] = "ap-fill-crate";

int AP_RelicArtIsFill(const struct Instance *inst)
{
	if (!inst || !inst->model || memcmp(inst->name, apRelicFillName, sizeof "ap-fill-crate")) return 0;
	if (inst->model == apFillCrateModels[0] || inst->model == apFillCrateModels[1] ||
	    inst->model == apFillCrateModels[2]) return 1;
	uintptr_t offset = (uintptr_t)inst->model - (uintptr_t)apRelicVariants;
	return apRelicArtReady && offset < sizeof apRelicVariants && !(offset % sizeof(struct AP_RelicVariant));
}
