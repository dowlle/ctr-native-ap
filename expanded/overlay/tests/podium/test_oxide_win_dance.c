// Oxide's winning dance from the assets: the production reader, validator, model arena
// and VRAM extension over files on disk. Only the screen's memory is doubled.
// Usage: test_oxide_win_dance [ASSET_DIR], which also loads the real files in there.
#include <shared/ctr_test_files.h>
#include <shared/ctr_test_scratch.h>
#include <common.h>
#include <platform/native_renderer_types.h>
#include <platform/native_memory.c>
#include <game/LOAD/LOAD_File.c>
#include <game/LOAD/custom-characters/LOAD_CharacterModels.c>
#include <game/LOAD/custom-characters/LOAD_OxideWinDance.c>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;

enum
{
	VRAM_SIZE = 1024,
	SCRATCH_PATH_BYTES = 900,
	// The fixture's payload.
	COMMANDS = 88, COLORS = 108, TEXTURES = 112, LAYOUTS = 120, ANIMATIONS = 144, ANIMATION = 148, FRAMES = 172,
	FRAME_BYTES = 40, FRAME_COUNT = 3, PAYLOAD = FRAMES + FRAME_COUNT * FRAME_BYTES, POINTERS = 8,
	MODEL_BYTES = 4 + PAYLOAD + 4 + POINTERS * 4,
	IMAGE_X = 832, IMAGE_Y = 256, IMAGE_W = 32, IMAGE_H = 8, IMAGE_BYTES = 20 + IMAGE_W * IMAGE_H * 2,
	PAGE = IMAGE_X / 64 + 16, BLENDED = 0x60, EIGHT_BIT = 0x80,
};

static char s_assets[SCRATCH_PATH_BYTES];
static u16 s_vram[VRAM_SIZE][VRAM_SIZE];
static int s_uploads, s_retailUploads, s_warnings;

const char *NativeAssets_GetAssetDir(void) { return s_assets; }
void NativeCheckpoint_ForgetPointerSlots(const void *start, u32 size) { (void)start; (void)size; }
void NativeCheckpoint_OnMempackArenaReset(void) {}
void Platform_LogWarn(const char *format, ...) { (void)format; s_warnings++; }
int LoadImage(RECT16 *rect, void *pixels)
{
	s_uploads++;
	s_retailUploads += rect->y < NATIVE_VRAM_EXTENSION_BANK_Y;
	for (int y = 0; y < rect->h; y++) { memcpy(&s_vram[rect->y + y][rect->x], (u16 *)pixels + y * rect->w, (size_t)rect->w * sizeof(u16)); }
	return 0;
}
void LOAD_RunPtrMap(char *origin, int *offsets, int count)
{
	for (int i = 0; i < count; i++) { *(u32 *)(origin + (offsets[i] & ~3)) += (u32)origin; }
}

static void Put16(u8 *at, int value)
{
	at[0] = (u8)value;
	at[1] = (u8)(value >> 8);
}

static void AssetPath(char *path, size_t size, const char *name) { snprintf(path, size, "%s/%s", s_assets, name); }

static void BuildModel(u8 *file)
{
	const u32 pointers[POINTERS][2] = {{20, 24},           {24 + 0x20, COMMANDS},   {24 + 0x28, TEXTURES},     {24 + 0x2c, COLORS},
	                                   {24 + 0x38, ANIMATIONS}, {TEXTURES, LAYOUTS}, {TEXTURES + 4, LAYOUTS + 12}, {ANIMATIONS, ANIMATION}};
	const u32 commands[] = {1, 0x80000001u, 0x80000002u, 0x80000002u, 0xffffffffu};
	u8 *model = file + 4;
	memset(file, 0, MODEL_BYTES);
	CtrTest_PutLE32(file, PAYLOAD);
	Put16(model + 16, 0xffff);
	Put16(model + 18, 1);
	CtrTest_PutLE32(model + 24 + 0x34, 1);
	for (int i = 0; i < (int)len(commands); i++) { CtrTest_PutLE32(model + COMMANDS + i * 4, commands[i]); }
	Put16(model + LAYOUTS + 2, IMAGE_X / 16 | (IMAGE_Y + 6) << 6);
	Put16(model + LAYOUTS + 6, PAGE | BLENDED);
	Put16(model + LAYOUTS + 12 + 2, (IMAGE_X / 16 + 1) | (IMAGE_Y + 7) << 6);
	Put16(model + LAYOUTS + 12 + 6, PAGE);
	Put16(model + ANIMATION + 16, FRAME_COUNT);
	Put16(model + ANIMATION + 18, FRAME_BYTES);
	for (int i = 0; i < FRAME_COUNT; i++) { CtrTest_PutLE32(model + FRAMES + i * FRAME_BYTES + 0x18, 0x1c); }
	CtrTest_PutLE32(model + PAYLOAD, POINTERS * 4);
	for (int i = 0; i < POINTERS; i++)
	{
		CtrTest_PutLE32(model + pointers[i][0], pointers[i][1]);
		CtrTest_PutLE32(model + PAYLOAD + 4 + i * 4, pointers[i][0]);
	}
}

static void BuildImage(u8 *file)
{
	CtrTest_PutLE32(file, 0x10);
	CtrTest_PutLE32(file + 4, 2);
	CtrTest_PutLE32(file + 8, IMAGE_BYTES - 8);
	Put16(file + 12, IMAGE_X);
	Put16(file + 14, IMAGE_Y);
	Put16(file + 16, IMAGE_W);
	Put16(file + 18, IMAGE_H);
	for (int i = 0; i < IMAGE_W * IMAGE_H; i++) { Put16(file + 20 + i * 2, 0x4000 + i); }
}

static void Reset(void)
{
	LOAD_ResetOxideWinDance();
	Platform_ResetModelArena();
	s_uploads = s_retailUploads = s_warnings = 0;
}

static struct Model *LoadDance(void)
{
	return LOAD_ReadOxideWinDance();
}

// Every texel and palette a layout now names holds what the image had at its old place.
static bool SameTextures(const struct TextureLayout *bound, const struct TextureLayout *original, const u8 *image)
{
	RECT rect;
	memcpy(&rect, image + 12, sizeof(rect));
	const u16 *pixels = (const u16 *)(image + 20);
	const int x = (bound->tpage & 0xf) * 64, y = 512 + (bound->tpage >> 4 & 1) * 256;
	bool same = (bound->tpage & BLENDED) == (original->tpage & BLENDED) && (bound->tpage & NATIVE_VRAM_EXTENSION_PAGE_BIT) != 0;
	for (int row = 0; row < rect.h; row++) { same = same && memcmp(&s_vram[y + row][x], &pixels[row * rect.w], (size_t)rect.w * 2) == 0; }
	const int from = ((original->clut >> 6) - rect.y) * rect.w + (original->clut & 0x3f) * 16 - rect.x;
	return same && (bound->clut >> 6) >= 512 && memcmp(&s_vram[bound->clut >> 6][(bound->clut & 0x3f) * 16], &pixels[from], 32) == 0;
}

static void TestPlacement(const u8 *model, const u8 *image)
{
	CTR_TEST_SECTION("the model and its textures");
	Reset();
	struct Model *first = LoadDance();
	CTR_TEST_CHECK(first != NULL, "the pair loads");
	if (first == NULL) { return; }
	const struct ModelHeader *header = first->headers;
	const struct TextureLayout *original = (const struct TextureLayout *)(model + 4 + LAYOUTS);
	CTR_TEST_CHECK(first->id == STATIC_OXIDEDANCE && header == (struct ModelHeader *)((char *)first + 24), "it is relocated and takes the dance's ID");
	CTR_TEST_CHECK(header->numAnimations == 1 && header->ptrAnimations[0]->numFrames == FRAME_COUNT, "its animation is kept");
	CTR_TEST_CHECK(SameTextures(header->ptrTexLayout[0], &original[0], image) && SameTextures(header->ptrTexLayout[1], &original[1], image),
	               "both layouts find their texels and palettes in the extension");
	CTR_TEST_CHECK_EQ(s_retailUploads, 0, "the hub's and the podium's own textures are left alone");

	const int uploads = s_uploads;
	struct Model *second = LoadDance();
	CTR_TEST_CHECK(second != NULL && second != first, "a second Oxide gets a model of his own");
	CTR_TEST_CHECK(second != NULL && s_uploads == uploads && second->headers->ptrTexLayout[1]->clut == header->ptrTexLayout[1]->clut &&
	                   second->headers->ptrTexLayout[1]->tpage == header->ptrTexLayout[1]->tpage, "and shares the textures");

	const u16 page = header->ptrTexLayout[0]->tpage, clut = header->ptrTexLayout[0]->clut;
	for (int i = 0; i < 2 * NATIVE_VRAM_EXTENSION_PAGE_LIMIT; i++)
	{
		Reset();
		first = LoadDance();
		if (first == NULL || first->headers->ptrTexLayout[0]->tpage != page || first->headers->ptrTexLayout[0]->clut != clut) { break; }
	}
	CTR_TEST_CHECK(first != NULL && first->headers->ptrTexLayout[0]->tpage == page && first->headers->ptrTexLayout[0]->clut == clut,
	               "a reset gives back the textures' place");
}

static void CheckRefused(const char *what)
{
	Reset();
	const int used = Platform_GetModelArenaUsedSize();
	CTR_TEST_CHECK(LoadDance() == NULL && Platform_GetModelArenaUsedSize() == used && s_retailUploads == 0, what);
	CTR_TEST_CHECK(s_warnings > 0, "and the log says so");
}

static void TestFallback(const u8 *model, const u8 *image, const char *modelPath, const char *imagePath)
{
	CTR_TEST_SECTION("files that cannot be used");
	static u8 large[OXIDE_WIN_MODEL_MAX_BYTES + 1];
	u8 changed[MODEL_BYTES > IMAGE_BYTES ? MODEL_BYTES : IMAGE_BYTES];
	SDL_RemovePath(imagePath);
	CheckRefused("no image");
	CtrTest_WriteFile(imagePath, image, 12);
	CheckRefused("an image without a header");
	CtrTest_WriteFile(imagePath, image, IMAGE_BYTES - 2);
	CheckRefused("a truncated image");
	memcpy(changed, image, IMAGE_BYTES);
	Put16(changed + 12, IMAGE_X - 64);
	CtrTest_WriteFile(imagePath, changed, IMAGE_BYTES);
	CheckRefused("another page's image");
	Put16(changed + 12, IMAGE_X);
	Put16(changed + 16, 65);
	CtrTest_WriteFile(imagePath, changed, IMAGE_BYTES);
	CheckRefused("an image wider than a page");
	CtrTest_WriteFile(imagePath, image, IMAGE_BYTES);

	SDL_RemovePath(modelPath);
	CheckRefused("no model");
	CtrTest_WriteFile(modelPath, model, MODEL_BYTES - 4);
	CheckRefused("a truncated model");
	memcpy(changed, model, MODEL_BYTES);
	Put16(changed + 4 + LAYOUTS + 6, PAGE | EIGHT_BIT);
	CtrTest_WriteFile(modelPath, changed, MODEL_BYTES);
	CheckRefused("a texture in another format");
	memcpy(large, model, MODEL_BYTES);
	CtrTest_WriteFile(modelPath, large, sizeof(large));
	CheckRefused("a model above the size limit");
	CtrTest_WriteFile(modelPath, model, MODEL_BYTES);

	Reset();
	CTR_TEST_CHECK(Platform_ModelArenaAlloc(CTR_NATIVE_MODEL_ARENA_SIZE - 16) != NULL && LoadDance() == NULL, "a full model arena");
	Reset();
	static u16 texels[NATIVE_VRAM_EXTENSION_PAGE_WIDTH];
	struct NativeVramExtensionImages all = {.pageCount = NATIVE_VRAM_EXTENSION_PAGE_LIMIT};
	struct NativeVramExtensionPlace taken;
	for (int i = 0; i < NATIVE_VRAM_EXTENSION_PAGE_LIMIT; i++) { all.pageHeights[i] = 1; all.pages[i] = texels; }
	CTR_TEST_CHECK(NativeVramExtension_Place(&taken, &all, LOAD_UploadTexels) && LoadDance() == NULL, "a full VRAM extension");
	NativeVramExtension_Free(&taken);
	CTR_TEST_CHECK(LoadDance() != NULL, "the same files load once there is room");
}

static void TestAssets(const char *directory)
{
	CTR_TEST_SECTION("the real files");
	enum { DANCE_FRAMES = 258 };
	char path[1024];
	snprintf(s_assets, sizeof(s_assets), "%s", directory);
	Reset();
	struct Model *first = LoadDance(), *second = LoadDance();
	CTR_TEST_CHECK(first != NULL && second != NULL && first != second, "two ranks load them");
	if (first == NULL || second == NULL) { return; }
	AssetPath(path, sizeof(path), OXIDE_WIN_MODEL_FILE);
	size_t modelSize = 0, imageSize = 0;
	u8 *model = SDL_LoadFile(path, &modelSize);
	AssetPath(path, sizeof(path), OXIDE_WIN_IMAGE_FILE);
	u8 *image = SDL_LoadFile(path, &imageSize);
	u32 layouts[OXIDE_WIN_MAX_LAYOUTS];
	const size_t count = NativeCharacterModel_TextureLayouts(model, modelSize, layouts, len(layouts));
	bool same = count > 0;
	for (size_t i = 0; i < count; i++)
	{
		const struct TextureLayout *original = (const struct TextureLayout *)(model + layouts[i]);
		same = same && SameTextures((const struct TextureLayout *)((u8 *)first - 4 + layouts[i]), original, image) &&
		       SameTextures((const struct TextureLayout *)((u8 *)second - 4 + layouts[i]), original, image);
	}
	CTR_TEST_CHECK(same, "every layout finds its texels and palette in the extension");
	CTR_TEST_CHECK_EQ(s_retailUploads, 0, "nothing lands on a hub's or the podium's textures");
	CTR_TEST_CHECK(first->numHeaders == 1 && first->headers->numAnimations == 1, "one detail and one animation");
	CTR_TEST_CHECK_EQ(first->headers->ptrAnimations[0]->numFrames, DANCE_FRAMES, "the whole dance");
	printf("  %d layouts, %d of %d arena bytes for two ranks, %u palettes, %u page\n", (int)count, Platform_GetModelArenaUsedSize(),
	       Platform_GetModelArenaBackingSize(), s_oxideWinTextures.paletteCount, s_oxideWinTextures.pageCount);
	SDL_free(model);
	SDL_free(image);
}

int main(int argc, char **argv)
{
	static const char suite[] = "test-oxide-win-dance";
	u8 model[MODEL_BYTES], image[IMAGE_BYTES];
	char folder[1024], modelPath[1024], imagePath[1024];
	CtrTestScratch_Open(s_assets, sizeof(s_assets), suite, NULL);
	AssetPath(folder, sizeof(folder), "podium");
	AssetPath(modelPath, sizeof(modelPath), OXIDE_WIN_MODEL_FILE);
	AssetPath(imagePath, sizeof(imagePath), OXIDE_WIN_IMAGE_FILE);
	if (!SDL_CreateDirectory(folder)) { CtrTest_Bail("could not create the asset folder"); }
	BuildModel(model);
	BuildImage(image);
	CtrTest_WriteFile(modelPath, model, sizeof(model));
	CtrTest_WriteFile(imagePath, image, sizeof(image));
	TestPlacement(model, image);
	TestFallback(model, image, modelPath, imagePath);
	SDL_RemovePath(modelPath);
	SDL_RemovePath(imagePath);
	SDL_RemovePath(folder);
	CtrTestScratch_Remove(suite, NULL);
	if (argc > 1) { TestAssets(argv[1]); }
	return CtrTest_Summary();
}
