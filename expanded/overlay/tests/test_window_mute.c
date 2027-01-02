// The real mixer and SDL's dummy device, measured after SDL applied the stream
// gain. Only the window's focus flag is simulated.
#include <shared/ctr_test.h>
#include <platform/custom-characters/native_character_voice.c>
#include <platform/native_audio.c>
#include <platform/native_task.c>

NativeConfig g_config;
static bool s_focused = true, s_minimized;
static SDL_Window *g_window;

unsigned NativeCharacterLibrary_Generation(void) { return 0; }
struct NativeDiscImage *NativeDiscImage_Get(enum NativeDiscImageId id) { (void)id; return NULL; }
const char *NativeDiscImage_Path(enum NativeDiscImageId id) { (void)id; return NULL; }
struct NativeDiscImage *NativeDiscImage_OpenReader(const char *path) { (void)path; return NULL; }
void NativeDiscImage_CloseReader(struct NativeDiscImage *reader) { (void)reader; }
u32 NativeDiscImage_Generation(void) { return 0; }
int NativeDiscImage_ReadDataSectorsOn(enum NativeDiscImageId id, const struct NativeDiscImageFile *file, u32 start, u32 count, void *dst)
{
	(void)id; (void)file; (void)start; (void)count; (void)dst;
	return 0;
}
int NativeDiscImage_ReadFileBytesOn(enum NativeDiscImageId id, const char *path, int raw, u8 **bytes, int *size)
{
	(void)id; (void)path; (void)raw; (void)bytes; (void)size;
	return 0;
}
int NativeDiscImage_ReadFileBytesFrom(struct NativeDiscImage *reader, const char *path, int raw, u8 **bytes, int *size)
{
	(void)reader; (void)path; (void)raw; (void)bytes; (void)size;
	return 0;
}
int NativeDiscImage_FindFileOn(enum NativeDiscImageId id, const char *path, struct NativeDiscImageFile *out)
{
	(void)id; (void)path; (void)out;
	return 0;
}
int NativeDiscImage_FindFileFrom(struct NativeDiscImage *reader, const char *path, struct NativeDiscImageFile *out)
{
	(void)reader; (void)path; (void)out;
	return 0;
}
int NativeDiscImage_ReadRawSectorsFrom(struct NativeDiscImage *reader, const struct NativeDiscImageFile *file, u32 start, u32 count, void *dst)
{
	(void)reader; (void)file; (void)start; (void)count; (void)dst;
	return 0;
}
void NativeAssets_FreeBytes(struct NativeAssetsByteBuffer *bytes) { free(bytes->data); }
int NativeAssets_ReadBytes(const char *path, int mode, struct NativeAssetsByteBuffer *out) { (void)path; (void)mode; (void)out; return 0; }
int NativeAssets_ResolvePath(const char *path, char *out, size_t size) { (void)path; (void)out; (void)size; return 0; }

#include <platform/text/native_language_disc.c>

#define SDL_GetWindowFlags(window) ((s_focused ? SDL_WINDOW_INPUT_FOCUS : 0) | (s_minimized ? SDL_WINDOW_MINIMIZED : 0))
#include <platform/native_window_mute.c>
#undef SDL_GetWindowFlags

static SDL_AtomicInt s_blocks, s_peak;

static void SDLCALL Listen(void *userdata, const SDL_AudioSpec *spec, float *buffer, int bytes)
{
	(void)userdata; (void)spec;
	int peak = SDL_GetAtomicInt(&s_peak);
	for (int i = 0; i < bytes / (int)sizeof(float); i++) { peak = SDL_max(peak, (int)(SDL_fabsf(buffer[i]) * 32768.0f)); }
	SDL_SetAtomicInt(&s_peak, peak);
	SDL_AddAtomicInt(&s_blocks, 1);
}

static void WaitBlocks(int count)
{
	const int end = SDL_GetAtomicInt(&s_blocks) + count;
	const Uint64 limit = SDL_GetTicks() + 5000;
	while (SDL_GetAtomicInt(&s_blocks) < end)
	{
		if (SDL_GetTicks() > limit) { CtrTest_Bail("the dummy device stopped"); }
		SDL_Delay(1);
	}
}

// Peak of what the device receives, once blocks from before the change are gone.
static int Heard(void)
{
	Platform_SyncWindowMute();
	WaitBlocks(3);
	SDL_SetAtomicInt(&s_peak, 0);
	WaitBlocks(4);
	return SDL_GetAtomicInt(&s_peak);
}

static void OpenAudio(void)
{
	if (!NativeAudio_SpuInit() || !SDL_SetAudioPostmixCallback(s_audio.output.device, Listen, NULL))
	{
		CtrTest_Bail("no dummy audio device");
	}
}

static void PlayTone(s16 volume)
{
	// One looping ADPCM block: a loud square wave.
	static const u8 tone[16] = {0x00, 0x07, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x77, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99, 0x99};
	NativeAudio_SpuSetTransferStartAddr(0x2000);
	NativeAudio_SpuWrite(tone, sizeof(tone));
	SpuVoiceAttr voice = {.voice = 1, .volume = {volume, volume}, .pitch = 0x1000, .addr = 0x2000, .adsr1 = 0x000f, .adsr2 = 0};
	voice.mask = SPU_VOICE_VOLL | SPU_VOICE_VOLR | SPU_VOICE_PITCH | SPU_VOICE_WDSA | SPU_VOICE_ADSR_ADSR1 | SPU_VOICE_ADSR_ADSR2;
	NativeAudio_SpuSetVoiceAttr(&voice);
	NativeAudio_SpuSetKey(1, 1);
}

int main(void)
{
	SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
	static char window;
	void *handle = &window;
	g_window = handle;
	CTR_TEST_CHECK(!g_config.muteInBackground, "off by default");
	OpenAudio();
	PlayTone(0x1800);
	const int loud = Heard();
	CTR_TEST_CHECK(loud > 1000, "the tone reaches the device");

	CTR_TEST_SECTION("option off");
	s_focused = false;
	CTR_TEST_CHECK_EQ(Heard(), loud, "losing focus changes nothing");

	CTR_TEST_SECTION("focus transitions");
	g_config.muteInBackground = true;
	CTR_TEST_CHECK_EQ(Heard(), 0, "turning it on in the background mutes without a focus event");
	s_focused = s_minimized = true;
	CTR_TEST_CHECK_EQ(Heard(), 0, "minimize mutes even if the driver retains focus");
	g_config.muteInBackground = false;
	CTR_TEST_CHECK_EQ(Heard(), loud, "the option still controls minimized windows");
	g_config.muteInBackground = true;
	s_focused = s_minimized = false;
	const int position = SDL_GetAtomicInt(&s_blocks);
	CTR_TEST_CHECK(s_audio.voices[0].active && s_audio.voices[0].attr.volume.left == 0x1800, "the voice and its volume are untouched");
	WaitBlocks(2);
	CTR_TEST_CHECK(SDL_GetAtomicInt(&s_blocks) > position, "the song keeps running while muted");
	for (int i = 0; i < 3; i++)
	{
		s_focused = true;
		CTR_TEST_CHECK_EQ(Heard(), loud, "returning restores the exact level");
		s_focused = false;
		CTR_TEST_CHECK_EQ(Heard(), 0, "leaving mutes again");
	}
	g_config.muteInBackground = false;
	CTR_TEST_CHECK_EQ(Heard(), loud, "turning it off in the background restores the level");
	g_config.muteInBackground = true;

	CTR_TEST_SECTION("volume, pause and mute changes while in the background");
	SpuVoiceAttr quiet = {.voice = 1, .mask = SPU_VOICE_VOLL | SPU_VOICE_VOLR, .volume = {0x0c00, 0x0c00}};
	NativeAudio_SpuSetVoiceAttr(&quiet);
	CTR_TEST_CHECK_EQ(Heard(), 0, "a new volume stays silent in the background");
	s_focused = true;
	const int half = Heard();
	CTR_TEST_CHECK(half > loud * 2 / 5 && half < loud * 3 / 5, "the new volume is heard on return");
	s_focused = false;
	Heard();
	NativeAudio_SetMutedVoices(1, true);
	s_focused = true;
	CTR_TEST_CHECK_EQ(Heard(), 0, "focus does not lift the game's own mute");
	NativeAudio_SetMutedVoices(0, false);
	CTR_TEST_CHECK_EQ(Heard(), half, "lifting that mute is heard");
	s_focused = false;
	Heard();
	NativeAudio_SetPausedVoices(1, true);
	s_focused = true;
	CTR_TEST_CHECK_EQ(Heard(), 0, "focus does not resume a paused game");
	NativeAudio_SetPausedVoices(0, false);
	CTR_TEST_CHECK_EQ(Heard(), half, "resuming is heard");

	CTR_TEST_SECTION("device and window lifetime");
	s_focused = false;
	Heard();
	NativeAudio_Shutdown();
	Platform_SyncWindowMute();
	OpenAudio();
	CTR_TEST_CHECK_EQ(Heard(), 0, "a reopened device is muted again");
	g_window = NULL;
	CTR_TEST_CHECK_EQ(Heard(), half, "without a window the game is never muted");
	NativeAudio_Shutdown();
	return CtrTest_Summary();
}
