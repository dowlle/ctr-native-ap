#include <common.h>
#include <custom-characters/character_resources.h>
#include <platform/custom-characters/native_character_model.h>
#include <platform/graphics/native_vram_extension.h>
#include <platform/native_assets.h>
#include <platform/native_external_file.h>
#include <platform/native_log.h>
#include <platform/native_memory.h>

// Oxide's winning dance, a model by Anzu. The disc only has his other dance. The model
// comes with one image that holds its texels and palettes. Its own place in VRAM belongs
// to a hub or to the podium, so it is moved into the extension.
#define OXIDE_WIN_MODEL_FILE "podium/oxide_podium_win.ctr"
#define OXIDE_WIN_IMAGE_FILE "podium/oxide_podium_win.vrm"

enum
{
	OXIDE_WIN_MODEL_MAX_BYTES = 2 * 1024 * 1024,
	OXIDE_WIN_IMAGE_MAX_BYTES = 256 * 1024,
	// The longest asset folder, then a file name.
	OXIDE_WIN_PATH_BYTES = 1024 + 64,
	OXIDE_WIN_MAX_LAYOUTS = 128,
	OXIDE_WIN_IMAGE_TAG = 0x10,
	OXIDE_WIN_PAGE_COLUMNS = 16,
	// The bits of a layout's page that select its blend mode.
	OXIDE_WIN_BLEND_MASK = 0x60,
};

static struct NativeVramExtensionPlace s_oxideWinTextures;

void LOAD_ResetOxideWinDance(void)
{
	NativeVramExtension_Free(&s_oxideWinTextures);
}

static u8 *LOAD_ReadOxideWinImage(const char *path, int *size)
{
	struct NativeExternalFile *file = NativeExternalFile_Open(path);
	const size_t bytes = NativeExternalFile_Size(file);
	const size_t capacity = NativeExternalFile_SectorBytes(file);
	u8 *image = bytes >= sizeof(struct VramHeader) && bytes <= OXIDE_WIN_IMAGE_MAX_BYTES ? malloc(capacity) : NULL;
	if (image != NULL && !NativeExternalFile_Read(file, image, capacity))
	{
		free(image);
		image = NULL;
	}
	NativeExternalFile_Close(file);
	*size = (int)bytes;
	return image;
}

// Whether the file is one image that starts a texture page and fits in it.
static bool LOAD_OxideWinImageFits(const u8 *image, const RECT *rect)
{
	return CTR_ReadU32LE(image) == OXIDE_WIN_IMAGE_TAG && rect->x >= 0 && rect->y >= 0 && rect->w > 0 && rect->h > 0 &&
	       rect->x % NATIVE_VRAM_EXTENSION_PAGE_WIDTH == 0 && rect->w <= NATIVE_VRAM_EXTENSION_PAGE_WIDTH &&
	       rect->y % NATIVE_VRAM_EXTENSION_PAGE_HEIGHT == 0 && rect->h <= NATIVE_VRAM_EXTENSION_PAGE_HEIGHT;
}

// Gives the model its textures, which every rank it stands on shares.
static bool LOAD_BindOxideWinTextures(u8 *model, size_t modelSize, const u8 *image, int imageSize)
{
	static u16 texels[NATIVE_VRAM_EXTENSION_PAGE_HEIGHT * NATIVE_VRAM_EXTENSION_PAGE_WIDTH];
	u16 palettes[OXIDE_WIN_MAX_LAYOUTS][NATIVE_VRAM_EXTENSION_PALETTE_WORDS];
	u32 layouts[OXIDE_WIN_MAX_LAYOUTS];
	const RECT rect = ((const struct VramHeader *)image)->rect;
	const size_t count = NativeCharacterModel_TextureLayouts(model, modelSize, layouts, len(layouts));
	if (count == 0 || !LOAD_OxideWinImageFits(image, &rect)) { return false; }
	const int page = rect.x / NATIVE_VRAM_EXTENSION_PAGE_WIDTH + rect.y / NATIVE_VRAM_EXTENSION_PAGE_HEIGHT * OXIDE_WIN_PAGE_COLUMNS;
	for (size_t i = 0; i < count; i++)
	{
		struct TextureLayout *layout = (struct TextureLayout *)(model + layouts[i]);
		const RECT palette = {(layout->clut & 0x3f) * NATIVE_VRAM_EXTENSION_PALETTE_WORDS, layout->clut >> 6, NATIVE_VRAM_EXTENSION_PALETTE_WORDS, 1};
		if ((layout->tpage & ~OXIDE_WIN_BLEND_MASK) != page || !LOAD_ReadVramFileRect(image, imageSize, &palette, palettes[i])) { return false; }
		// The image is the only page of its own.
		layout->tpage = (u16)((layout->tpage & OXIDE_WIN_BLEND_MASK) | NATIVE_VRAM_EXTENSION_LOCAL_BIT);
		layout->clut = (u16)i;
	}
	if (s_oxideWinTextures.pageCount == 0)
	{
		memset(texels, 0, sizeof(texels));
		for (int row = 0; row < rect.h; row++)
		{
			const RECT line = {rect.x, (s16)(rect.y + row), rect.w, 1};
			if (!LOAD_ReadVramFileRect(image, imageSize, &line, &texels[row * NATIVE_VRAM_EXTENSION_PAGE_WIDTH])) { return false; }
		}
		const struct NativeVramExtensionImages images = {
		    .pageCount = 1, .pageHeights = {(u16)rect.h}, .pages = {texels}, .paletteCount = (unsigned int)count, .palettes = palettes[0]};
		if (!NativeVramExtension_Place(&s_oxideWinTextures, &images, LOAD_UploadTexels)) { return false; }
	}
	return NativeVramExtension_BindLayouts(&s_oxideWinTextures, model, layouts, count);
}

struct Model *LOAD_ReadOxideWinDance(void)
{
	struct Model *model = NULL;
	char modelPath[OXIDE_WIN_PATH_BYTES], imagePath[OXIDE_WIN_PATH_BYTES];
	const char *assets = NativeAssets_GetAssetDir();
	snprintf(modelPath, sizeof(modelPath), "%s/%s", assets, OXIDE_WIN_MODEL_FILE);
	snprintf(imagePath, sizeof(imagePath), "%s/%s", assets, OXIDE_WIN_IMAGE_FILE);
	int imageSize = 0;
	size_t size = 0;
	u8 *image = LOAD_ReadOxideWinImage(imagePath, &imageSize);
	u8 *file = image != NULL ? LOAD_ReadCustomCharacterFile(modelPath, OXIDE_WIN_MODEL_MAX_BYTES, &size, NULL) : NULL;
	char *buffer = NULL;
	if (file != NULL && LOAD_BindOxideWinTextures(file, size, image, imageSize)) { buffer = Platform_ModelArenaAlloc((int)size); }
	if (buffer != NULL)
	{
		memcpy(buffer, file, size);
		model = LOAD_RelocateCustomCharacterModel(buffer);
		model->id = STATIC_OXIDEDANCE;
	}
	else
	{
		Platform_LogWarn("[Podium] Cannot use %s with %s; Oxide keeps his other dance\n", OXIDE_WIN_MODEL_FILE, OXIDE_WIN_IMAGE_FILE);
	}
	free(file);
	free(image);
	return model;
}
