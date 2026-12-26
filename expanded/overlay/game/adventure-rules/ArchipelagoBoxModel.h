#pragma once

#include <platform/graphics/native_vram_extension.h>
#include "ArchipelagoBoxArt.h"
#include <ap_box_model_data.h>
#include <ap_box_model_framed_data.h>
#include <ap_box_offset_logic.h>

// The AP logo, local disc tiles and mesh use Expanded's extension bank. Neither
// retail model slots nor any pixels in a level's original VRAM are replaced.
struct APBoxModel
{
	struct Model model;
	struct ModelHeader header;
	struct TextureLayout layouts[AP_BOX_FRAMED_NUM_TRIS];
	struct TextureLayout *refs[AP_BOX_FRAMED_NUM_TRIS];
};
static struct APBoxModel s_boxModels[AP_BOX_COLOUR_COUNT];
static struct
{
	struct ModelFrame frame;
	u8 vertices[sizeof s_apBoxFramedVerts + 4];
} s_boxFrame;
static struct NativeVramExtensionPlace s_boxPlace;
static int s_boxLift;
static bool s_boxReady;

static void BoxUpload(int x, int y, int width, int height, const uint16_t *pixels)
{
	RECT16 rect = {(s16)x, (s16)y, (s16)width, (s16)height};
	LoadImage(&rect, (void *)pixels);
}

// One extension page is 64 words wide. At 16 bits per pixel four complete
// faces fit vertically on one page. The second holds the fifth face and all
// five wood tiles. This preserves the grain and logo without quantizing them
// together into a single 16-colour palette.
enum { BOX_PAGE_WIDTH = NATIVE_VRAM_EXTENSION_PAGE_WIDTH, BOX_PAGE_HEIGHT = NATIVE_VRAM_EXTENSION_PAGE_HEIGHT };
static u16 s_boxPages[2][BOX_PAGE_HEIGHT * BOX_PAGE_WIDTH];

static void BoxCopyTile(const u8 *rgba, u16 *dst, int side)
{
	for (int y = 0; y < side; ++y)
	{
		for (int x = 0; x < side; ++x)
		{
			const u8 *p = &rgba[(y * AP_BOX_ATLAS_W + x) * 4];
			dst[y * BOX_PAGE_WIDTH + x] = p[3] ? (u16)(0x8000 | (p[0] >> 3) | ((p[1] >> 3) << 5) |
			                                           ((p[2] >> 3) << 10)) : 0;
		}
	}
}

static void BoxPackPages(void)
{
	static bool packed;
	if (packed) { return; }
	static u8 atlas[AP_BOX_ATLAS_W * AP_BOX_ATLAS_H * 4];
	BoxBuildAtlas(atlas);
	for (int c = 0; c < AP_BOX_COLOUR_COUNT; ++c)
	{
		int x, y;
		AP_BoxColour_SlotOrigin(c, &x, &y);
		const u8 *slot = &atlas[(y * AP_BOX_ATLAS_W + x) * 4];
		BoxCopyTile(slot + AP_BOX_SLOT_FACE_X * 4, &s_boxPages[c / 4][(c % 4) * 64 * BOX_PAGE_WIDTH], 64);
		BoxCopyTile(slot + AP_BOX_SLOT_WOOD_X * 4, &s_boxPages[1][(64 + c * 16) * BOX_PAGE_WIDTH], 16);
	}
	packed = true;
}

static bool BoxBindTexture(void)
{
	BoxPackPages();
	const struct NativeVramExtensionImages images = {
	    .pageCount = 2, .pageHeights = {BOX_PAGE_HEIGHT, 64 + AP_BOX_COLOUR_COUNT * 16},
	    .pages = {s_boxPages[0], s_boxPages[1]}};
	if (!NativeVramExtension_Place(&s_boxPlace, &images, BoxUpload)) { return false; }
	for (int c = 0; c < AP_BOX_COLOUR_COUNT; ++c)
	{
		struct APBoxModel *v = &s_boxModels[c];
		for (int i = 0; i < AP_BOX_FRAMED_NUM_TRIS; ++i)
		{
			struct TextureLayout *t = &v->layouts[i];
			*t = s_apBoxFramedLayouts[i];
			const bool face = t->u0 >= AP_BOX_SLOT_FACE_X;
			const int x = face ? AP_BOX_SLOT_FACE_X : AP_BOX_SLOT_WOOD_X;
			const int y = face ? (c % 4) * 64 : 64 + c * 16;
			t->u0 -= x; t->v0 += y;
			t->u1 -= x; t->v1 += y;
			t->u2 -= x; t->v2 += y;
			t->u3 -= x; t->v3 += y;
			// Direct colour has no CLUT. Each page can be placed independently
			// among custom character and adventure textures.
			t->tpage = NATIVE_VRAM_EXTENSION_PAGE_BIT | 0x100 | (t->tpage & 0x60) |
			           s_boxPlace.pageSlot[face ? c / 4 : 1];
			t->clut = 0;
			v->refs[i] = t;
		}
	}
	return true;
}

static struct Model *BoxModel(int colour)
{
	if (!s_boxReady)
	{
		// Native AP's measured retail dimensions. Both AP meshes span 32..224
		// on every axis. Preserve the authored floor anchor on custom tracks too.
		const s16 scale = (s16)AP_BoxOffset_DeriveScale(0x6d3, 255, 192);
		const bool framed = BoxBindTexture();
		s_boxFrame.frame.pos = (SVec3){-128, -128, -128};
		s_boxFrame.frame.vertexOffset = sizeof(struct ModelFrame);
		const int vertices = framed ? AP_BOX_FRAMED_NUM_VERTS : AP_BOX_MODEL_NUM_VERTS;
		memcpy(s_boxFrame.vertices, framed ? s_apBoxFramedVerts : s_apBoxModelVerts, vertices * 3);
		// Native AP's generated mesh compensates for an X carry by lowering
		// half its vertices. RenderVertex_Pack masks the carry, so restore
		// the original height to keep the six faces square and level.
		for (int i = 0; i < vertices; ++i)
		{
			u8 *v = &s_boxFrame.vertices[3 * i];
			if (v[0] >= 128) { ++v[2]; }
		}
		s_boxLift = AP_BoxOffset_BaseY(s_boxFrame.frame.pos.y, 32, scale);
		for (int c = 0; c < AP_BOX_COLOUR_COUNT; ++c)
		{
			struct APBoxModel *v = &s_boxModels[c];
			v->model = (struct Model){.name = "apbox", .id = PU_RANDOM_CRATE, .numHeaders = 1, .headers = &v->header};
			v->header = (struct ModelHeader){
			    .name = "apbox", .maxDistanceLOD = 0x7fff, .scale = {scale, scale, scale},
			    .ptrCommandList = (u32)(uintptr_t)(framed ? s_apBoxFramedCommands : s_apBoxModelCommands),
			    .ptrFrameData = &s_boxFrame.frame, .ptrTexLayout = framed ? v->refs : NULL,
			    .ptrColors = (u32 *)(uintptr_t)(framed ? s_apBoxFramedColors : s_apBoxModelColors)};
		}
		s_boxReady = true;
	}
	if ((unsigned)colour >= AP_BOX_COLOUR_COUNT) { colour = AP_BOX_COLOUR_PINK; }
	return &s_boxModels[colour].model;
}
