// Boss Music on Track: a boss race plays what the same track plays in any other
// race. The venue is a custom track with its own song, like Cortex Vortex in
// the final challenge with track.sca added beside its files.
#include <platform/music/native_music_catalog.h>
#include <shared/ctr_test.h>
#include <common.h>
#include <platform/music/music_assignments.h>
#include <platform/music/music_sequence.h>
#include <platform/native_audio.h>
#include <platform/native_spu_memory.h>
#include <platform/music/xa/native_music_xa.h>
#include <platform/custom-tracks/native_track_library.h>
#include <game/adventure-rules/AdventureSession.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include <game/adventure-rules/ArchipelagoVenue.h>

enum { OWN_SONG = 42, BOSS_SONG = 77, RESIDENT_SONG = 9, BOSS = 5 };

struct sData sdata_static;
struct Data data;
static bool s_theme = true, s_bossRule;
static int s_xaLoads;
static struct NativeTrackRegistry *s_tracks;
static u8 s_sample[16];
static struct MusicSequence s_sequence = {.samples = s_sample, .sampleBytes = sizeof(s_sample)};
static struct MusicPlayback s_own = {.songId = OWN_SONG, .sequence = &s_sequence},
                            s_boss = {.songId = BOSS_SONG, .sequence = &s_sequence};
static struct MusicSelection s_bossSong = {.song = BOSS_SONG};
static struct MusicSource s_ownSource = {.origin = MUSIC_TRACK, .path = "track.sca"},
                          s_retailSource = {.howl = true};
static struct MusicEntry s_songs[] = {{.id = RESIDENT_SONG, .sources = &s_retailSource},
                                      {.id = OWN_SONG, .sources = &s_ownSource}};
static struct MusicCatalog s_catalog = {.songs = s_songs, .count = 2};

bool ArchipelagoSession_BossTheme(void) { return s_theme; }
int ArchipelagoVenue_PairedSong(int level) { (void)level; return -1; }
int AdventureSession_BossIdentity(int id) { return id; }
const struct NativeTrackRegistry *NativeTrackLibrary_Current(void) { return s_tracks; }
int NativeTrackLibrary_Music(const struct NativeTrackMetadata *track) { return track->music ? 0 : -1; }
struct MusicCatalog *MusicLibrary_Get(const struct NativeTrackRegistry *tracks) { (void)tracks; return &s_catalog; }
struct MusicPlayback *MusicPlayback_Prepare(const struct MusicCatalog *catalog, const struct MusicSelection *selection)
{
	(void)catalog;
	return selection->song == OWN_SONG ? &s_own : NULL;
}
struct MusicPlayback *MusicPlayback_PreviewFile(uint64_t id, enum MusicFormat format, struct MusicSource source)
{ (void)id; (void)format; (void)source; return NULL; }
struct MusicRule MusicAssignments_Get(struct MusicTarget target)
{
	return target.boss == BOSS && s_bossRule ? (struct MusicRule){&s_bossSong, 1} : (struct MusicRule){0};
}
struct MusicPlayback *MusicAssignments_Prepare(struct MusicTarget target, const struct NativeTrackRegistry *tracks, bool resume)
{
	(void)tracks; (void)resume;
	return MusicAssignments_Get(target).count ? &s_boss : NULL;
}
void MusicPlayback_Free(struct MusicPlayback *p) { (void)p; }
int MusicRecording_Attach(struct MusicRecording *r, int volume) { (void)r; (void)volume; return 0; }
bool NativeMusicXa_Load(const char *id, int volume) { (void)volume; s_xaLoads += id != NULL; return true; }
bool NativeMusicXa_Control(enum NativeMusicXaCommand command, int value) { (void)command; (void)value; return true; }
void NativeAudio_SetMusicSamples(u32 base, const u8 *samples, size_t size) { (void)base; (void)samples; (void)size; }
bool NativeAudio_SyncMusic(void (*tick)(void)) { (void)tick; return true; }
void howl_UnPauseChannel(struct ChannelStats *stats) { (void)stats; }
void UpdateChannelVol_Music_All(void) {}
void Smart_EnterCriticalSection(void) {}
void Smart_ExitCriticalSection(void) {}
void Music_LoadBanks(void) {}
u32 Music_AsyncParseBanks(void) { return 1; }
void Music_Stop(void) {}
void CseqMusic_StopAll(void) {}
void CseqMusic_Stop(u16 id) { (void)id; }
void Music_Adjust(u32 song, int tempo, struct SongSet *set, u32 bits) { (void)song; (void)tempo; (void)set; (void)bits; }
static void MusicRetail_Shutdown(void) {}
static void MusicRetail_Capture(struct MusicCheckpoint *state) { (void)state; }
void CseqMusic_AdvHubSwap(u16 song, struct SongSet *set, int bits) { (void)song; (void)set; (void)bits; }
static void MusicRetail_Restore(const struct MusicCheckpoint *state) { (void)state; }
static void Music_ApplyAssignment(bool resume);
#include <game/HOWL/HOWL_MusicPreview.c>
#include <game/HOWL/HOWL_Assignments.c>

// The song a race starts with, 0 for the bank the loader left in memory.
static uint64_t Starts(bool boss, bool theme, bool rule)
{
	s_theme = theme;
	s_bossRule = rule;
	sdata->gGT->gameMode1 = boss ? (s32)ADVENTURE_BOSS : 0;
	s_activeMusic = NULL;
	Music_ApplyAssignment(false);
	return s_activeMusic ? s_activeMusic->songId : 0;
}

int main(void)
{
	static struct GameTracker tracker;
	static int offsets[1];
	sdata->gGT = &tracker;
	sdata->boolAudioEnabled = 1;
	sdata->howl_songOffsets = (void *)offsets;
	tracker.bossID = BOSS;
	const struct NativeTrackMetadata tracks[] = {
	    {.identity = "local:own", .title = "Own", .levPath = "a.lev", .vrmPath = "a.vrm", .musicPath = "track.sca"},
	    {.identity = "local:none", .title = "None", .levPath = "b.lev", .vrmPath = "b.vrm"},
	    {.identity = "local:xa", .title = "Xa", .levPath = "c.lev", .vrmPath = "c.vrm", .musicPath = "track.xa", .finalLapPath = "final.xa"}};
	int level[3];
	s_tracks = NativeTrackRegistry_Create();
	for (int i = 0; i < 3; i++)
	{
		if (!NativeTrackRegistry_Add(s_tracks, &tracks[i], &level[i])) { CtrTest_Bail("track registry"); }
	}

	CTR_TEST_SECTION("a track with its own song");
	tracker.levelID = level[0];
	CTR_TEST_CHECK(Starts(false, true, false) == OWN_SONG && Starts(false, false, false) == OWN_SONG, "any pad race plays it");
	CTR_TEST_CHECK(Starts(true, true, false) == 0, "Boss Theme keeps the boss bank");
	Music_PreloadCatalog();
	CTR_TEST_CHECK(s_residentMusic.song == RESIDENT_SONG, "Boss Theme is the resident song");
	CTR_TEST_CHECK(Starts(true, false, false) == OWN_SONG, "Track plays it in the boss race");
	Music_PreloadCatalog();
	CTR_TEST_CHECK(s_residentMusic.song == OWN_SONG, "and names it as the resident song");
	Music_OnRaceRestart();
	CTR_TEST_CHECK(s_activeMusic && s_activeMusic->songId == OWN_SONG, "and again after a retry");
	CTR_TEST_CHECK(Starts(true, true, true) == BOSS_SONG && Starts(true, false, true) == BOSS_SONG,
	               "a song picked for the boss wins either way");

	CTR_TEST_SECTION("a track without a song");
	tracker.levelID = level[1];
	CTR_TEST_CHECK(Starts(true, false, false) == 0 && Starts(false, false, false) == 0, "keeps the bank the loader chose");

	CTR_TEST_SECTION("a track with a recorded pair");
	tracker.levelID = level[2];
	for (int theme = 0; theme < 2; theme++)
	{
		Starts(true, theme != 0, false);
		s_activeMusic = &s_own;
		s_xaLoads = 0;
		Music_OnRaceRestart();
		CTR_TEST_CHECK(s_xaLoads == !theme, theme ? "Boss Theme leaves it out on a retry" : "Track reloads it on a retry");
	}
	NativeTrackRegistry_Destroy(s_tracks);
	return CtrTest_Summary();
}
