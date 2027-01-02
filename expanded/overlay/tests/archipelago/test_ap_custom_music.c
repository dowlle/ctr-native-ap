// The bank and song a race on a custom track loads: a stable original pair when
// the track has no song, and the main track's song for Cortex Vortex's separate
// Relic Race. The real loader and selection run over numbered banks and songs.
#include <platform/music/native_music_catalog.h>
#include <shared/ctr_test.h>
#include <common.h>
#include <platform/music/music_assignments.h>
#include <platform/music/music_sequence.h>
#include <platform/native_audio.h>
#include <platform/native_spu_memory.h>
#include <platform/music/xa/native_music_xa.h>
#include <platform/music/xa/native_track_xa.h>
#include <platform/custom-tracks/native_track_file.h>
#include <platform/custom-tracks/native_track_library.h>
#include <game/adventure-rules/AdventureSession.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include <game/adventure-rules/ArchipelagoVenue.h>

enum { FX = 40, SONG = 70, PICK = 11, PIN_PICK = 5, OFFLINE_PICK = 8, MAIN_SONG = 42, RELIC_SONG = 43, OTHER_SONG = 44, USER_SONG = 77, BOSS_FX = 90 };
enum { PLAIN, OWN, BROKEN, RETAIL, RECORDED, MAIN, RELIC, TRACKS };

struct sData sdata_static;
struct Data data;
static struct NativeTrackRegistry *s_tracks;
static int s_level[TRACKS], s_bank, s_song, s_paired = -1;
static bool s_theme = true, s_room = true, s_rule, s_mainListed = true, s_relicListed;
static struct MusicSequence s_sequence;
static struct MusicPlayback s_playback = {.sequence = &s_sequence};
static struct MusicSelection s_userSong = {.song = USER_SONG};
static struct MusicEntry s_songs[4];
static struct MusicSource s_sources[4];
static struct MusicCatalog s_catalog = {.songs = s_songs};

bool ArchipelagoSession_BossTheme(void) { return s_theme; }
int ArchipelagoVenue_FallbackMusic(int level, bool oxideFinal)
{
	return s_room && level >= NATIVE_TRACK_CUSTOM_ID_BASE ? oxideFinal ? PIN_PICK : PICK : -1;
}
int ArchipelagoVenue_OfflineMusic(const char *identity) { return identity ? OFFLINE_PICK : -1; }
int ArchipelagoVenue_PairedSong(int level) { return level == s_level[RELIC] ? s_paired : -1; }
int AdventureSession_BossIdentity(int id) { return id; }
const struct AdventureBoss *AdventureSession_Boss(int id) { (void)id; return NULL; }
int AdventureRules_OriginalBoss(const struct AdventureBoss *boss) { (void)boss; return ADV_BOSS_NONE; }
const struct NativeTrackRegistry *NativeTrackLibrary_Current(void) { return s_tracks; }
int NativeTrackLibrary_Music(const struct NativeTrackMetadata *track) { return track->music ? atoi(track->music + 7) : -1; }
static void List(uint64_t id, const char *path)
{
	s_sources[s_catalog.count] = (struct MusicSource){.origin = MUSIC_TRACK, .path = (char *)path};
	s_songs[s_catalog.count] = (struct MusicEntry){.id = id, .sources = &s_sources[s_catalog.count]};
	s_catalog.count++;
}
// broken.sca never passes the library's check, so it is never listed.
struct MusicCatalog *MusicLibrary_Get(const struct NativeTrackRegistry *tracks)
{
	(void)tracks;
	s_catalog.count = 0;
	List(OTHER_SONG, "own.sca");
	if (s_mainListed) { List(MAIN_SONG, "main.sca"); }
	if (s_relicListed) { List(RELIC_SONG, "relic.sca"); }
	return &s_catalog;
}
struct MusicPlayback *MusicPlayback_Prepare(const struct MusicCatalog *catalog, const struct MusicSelection *selection)
{
	(void)catalog;
	s_playback.songId = selection->song;
	return &s_playback;
}
struct MusicPlayback *MusicPlayback_PreviewFile(uint64_t id, enum MusicFormat format, struct MusicSource source)
{ (void)id; (void)format; (void)source; return NULL; }
struct MusicRule MusicAssignments_Get(struct MusicTarget target) { (void)target; return s_rule ? (struct MusicRule){&s_userSong, 1} : (struct MusicRule){0}; }
struct MusicPlayback *MusicAssignments_Prepare(struct MusicTarget target, const struct NativeTrackRegistry *tracks, bool resume)
{
	(void)target; (void)tracks; (void)resume;
	return s_rule ? MusicPlayback_Prepare(NULL, &s_userSong) : NULL;
}
void MusicPlayback_Free(struct MusicPlayback *p) { (void)p; }
int MusicRecording_Attach(struct MusicRecording *r, int volume) { (void)r; (void)volume; return 0; }
bool NativeMusicXa_Load(const char *id, int volume) { (void)id; (void)volume; return true; }
bool NativeMusicXa_Control(enum NativeMusicXaCommand command, int value) { (void)command; (void)value; return true; }
void NativeAudio_SetMusicSamples(u32 base, const u8 *samples, size_t size) { (void)base; (void)samples; (void)size; }
bool NativeAudio_SyncMusic(void (*tick)(void)) { (void)tick; return true; }
void howl_UnPauseChannel(struct ChannelStats *stats) { (void)stats; }
void UpdateChannelVol_Music_All(void) {}
void Smart_EnterCriticalSection(void) {}
void Smart_ExitCriticalSection(void) {}
void CseqMusic_StopAll(void) {}
void CseqMusic_Stop(u16 id) { (void)id; }
int CseqMusic_Start(u16 id, s32 tempo, struct SongSet *set, int bits, b32 loop) { (void)id; (void)tempo; (void)set; (void)bits; (void)loop; return 1; }
void CseqMusic_ChangeTempo(u16 id, s32 tempo) { (void)id; (void)tempo; }
void CseqMusic_ChangeVolume(u16 id, int volume, int step) { (void)id; (void)volume; (void)step; }
void CseqMusic_Restart(u16 id, int step) { (void)id; (void)step; }
void Audio_SetReverbMode(int level) { (void)level; }
void Bank_StartDriverVoices(int drivers) { (void)drivers; }
void Bank_UploadDriverVoices(void) {}
bool Bank_EnsureOtherFX(u16 id) { (void)id; return true; }
void Bank_DestroyAll(void) {}
static bool Bank_IsLoaded(int id) { (void)id; return false; }
int Podium_RetailDanceID(const struct GameTracker *g, int rank) { (void)g; (void)rank; return 0; }
void Bank_DestroyUntilIndex(int index) { (void)index; }
int Bank_AssignSpuAddrs(void) { return 1; }
static u16 *s_songSamples;
static bool s_loadingSongBank;
static void Bank_FreeSamples(u16 **samples) { (void)samples; }
int MainInit_ConfiguredDriverCount(struct GameTracker *g) { (void)g; return 1; }
static unsigned char *CustomMusic_Read(const struct NativeTrackRegistry *registry, int level,
    enum NativeTrackFileRole role, size_t limit, size_t *size)
{ (void)registry; (void)level; (void)role; (void)limit; (void)size; return NULL; }
// The level bank is the first one the loader asks for.
int Bank_Load(int id, struct Bank *bank) { (void)bank; if (s_bank < 0) { s_bank = id; } return 1; }
int howl_SetSong(int id) { s_song = id; return 1; }
int howl_LoadSong(void) { return 1; }
static void MusicRetail_Shutdown(void) {}
static void MusicRetail_Capture(struct MusicCheckpoint *state) { (void)state; }
void CseqMusic_AdvHubSwap(u16 song, struct SongSet *set, int bits) { (void)song; (void)set; (void)bits; }
static void MusicRetail_Restore(const struct MusicCheckpoint *state) { (void)state; }
#include <game/HOWL/HOWL_Music.c>

// One whole load. The race then plays the installed or chosen song, or 0 for the loaded pair.
static uint64_t LoadRace(int level, u32 mode)
{
	struct GameTracker *g = sdata->gGT;
	g->levelID = level;
	g->gameMode1 = (s32)mode;
	s_bank = s_song = -1;
	((u8 *)&sdata->audioDefaults[7])[0] = 1;
	Music_LoadBanks();
	for (int i = 0; i < 100 && !Music_AsyncParseBanks(); i++) {}
	return s_activeMusic ? s_activeMusic->songId : 0;
}
static bool Pair(int level) { return s_bank == FX + level && s_song == SONG + level; }

int main(void)
{
	static struct GameTracker tracker;
	sdata->gGT = &tracker;
	sdata->boolAudioEnabled = 1;
	tracker.numPlyrCurrGame = 1;
	for (int i = 0; i < 25; i++) { data.levBank_FX[i] = (char)(FX + i); data.levBank_Song[i] = (char)(SONG + i); }
	for (int i = 0; i < 6; i++) { sdata->songBankBossID[i] = BOSS_FX; }
	const struct NativeTrackMetadata tracks[TRACKS] = {
	    [PLAIN] = {.identity = "local:plain", .title = "1", .levPath = "a", .vrmPath = "a"},
	    [OWN] = {.identity = "local:own", .title = "2", .levPath = "b", .vrmPath = "b", .musicPath = "own.sca"},
	    [BROKEN] = {.identity = "local:broken", .title = "3", .levPath = "c", .vrmPath = "c", .musicPath = "broken.sca"},
	    [RETAIL] = {.identity = "local:retail", .title = "4", .levPath = "d", .vrmPath = "d", .musicPath = "own.sca", .music = "retail:7"},
	    [RECORDED] = {.identity = "local:xa", .title = "5", .levPath = "e", .vrmPath = "e", .musicPath = "a.xa", .finalLapPath = "b.xa"},
	    [MAIN] = {.identity = "local:main", .title = "6", .levPath = "f", .vrmPath = "f", .musicPath = "main.sca"},
	    [RELIC] = {.identity = "local:relic", .title = "7", .levPath = "g", .vrmPath = "g"}};
	s_tracks = NativeTrackRegistry_Create();
	for (int i = 0; i < TRACKS; i++)
	{
		if (!NativeTrackRegistry_Add(s_tracks, &tracks[i], &s_level[i])) { CtrTest_Bail("track registry"); }
	}
	const u32 boss = ADVENTURE_MODE | ADVENTURE_BOSS;

	CTR_TEST_SECTION("a track without a song in a room");
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], ADVENTURE_MODE) == 0 && Pair(PICK), "bank and song come from the room's pick");
	Music_OnRaceRestart();
	CTR_TEST_CHECK(!s_activeMusic, "a retry keeps the loaded pair");
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], ADVENTURE_MODE) == 0 && Pair(PICK), "and a new load has the same one");
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], ADVENTURE_MODE | RELIC_RACE) == 0 && Pair(PICK), "in every mode");
	CTR_TEST_CHECK(LoadRace(s_level[BROKEN], ADVENTURE_MODE) == 0 && Pair(PICK), "a song file the library refused counts as none");

	CTR_TEST_SECTION("what stays first");
	CTR_TEST_CHECK(LoadRace(s_level[OWN], ADVENTURE_MODE) == OTHER_SONG && Pair(CRASH_COVE), "the track's own song, over the usual bank");
	CTR_TEST_CHECK(LoadRace(s_level[RETAIL], ADVENTURE_MODE) == 0 && Pair(7), "an original song the player chose");
	CTR_TEST_CHECK(LoadRace(s_level[RECORDED], ADVENTURE_MODE) == 0 && Pair(CRASH_COVE), "a recorded pair");
	s_rule = true;
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], ADVENTURE_MODE) == USER_SONG, "a music assignment");
	s_rule = false;
	CTR_TEST_CHECK(LoadRace(TIGER_TEMPLE, ADVENTURE_MODE) == 0 && Pair(TIGER_TEMPLE), "an original track keeps its own");

	CTR_TEST_SECTION("boss races");
	tracker.bossID = 2;
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], boss) == 0 && s_bank == BOSS_FX && s_song == HOWL_SONG_BOSS_RACE, "Boss Theme comes first");
	s_theme = false;
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], boss) == 0 && Pair(PICK), "Track plays the pick of the pad race");
	tracker.bossID = 5;
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], boss) == 0 && Pair(PIN_PICK), "the Final Challenge says so");
	CTR_TEST_CHECK(LoadRace(s_level[OWN], boss) == OTHER_SONG, "an own song still wins");
	s_theme = true;

	CTR_TEST_SECTION("outside a room");
	s_room = false;
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], ARCADE_MODE) == 0 && Pair(OFFLINE_PICK), "Arcade uses the track's identity");
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], TIME_TRIAL) == 0 && Pair(OFFLINE_PICK), "and Time Trial the same song");
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], ADVENTURE_MODE) == 0 && Pair(CRASH_COVE), "Expanded's own Adventure is unchanged");
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], 0) == 0 && Pair(CRASH_COVE), "so is Versus");
	s_room = true;

	CTR_TEST_SECTION("Cortex Vortex's Relic Race");
	const u32 relic = ADVENTURE_MODE | RELIC_RACE;
	CTR_TEST_CHECK(LoadRace(s_level[RELIC], relic) == 0 && Pair(PICK), "no paired track, no song");
	s_paired = s_level[MAIN];
	CTR_TEST_CHECK(LoadRace(s_level[RELIC], relic) == MAIN_SONG, "plays the main track's song");
	Music_PreloadCatalog();
	CTR_TEST_CHECK(s_residentMusic.song == MAIN_SONG, "and names it as the resident song");
	Music_OnRaceRestart();
	CTR_TEST_CHECK(s_activeMusic && s_activeMusic->songId == MAIN_SONG, "and again after a retry");
	CTR_TEST_CHECK(LoadRace(s_level[PLAIN], relic) == 0 && Pair(PICK), "no other track takes it");
	s_rule = true;
	CTR_TEST_CHECK(LoadRace(s_level[RELIC], relic) == USER_SONG, "a music assignment comes first");
	s_rule = false;
	s_mainListed = false;
	CTR_TEST_CHECK(LoadRace(s_level[RELIC], relic) == 0 && Pair(PICK), "a main song the library refused is not used");
	s_mainListed = true;
	s_paired = s_level[RETAIL];
	CTR_TEST_CHECK(LoadRace(s_level[RELIC], relic) == 0 && Pair(PICK), "nor one the player replaced on the main track");
	s_paired = s_level[MAIN];
	struct NativeTrackMetadata edited = tracks[RELIC];
	edited.musicPath = "relic.sca";
	NativeTrackRegistry_Update(s_tracks, &edited);
	CTR_TEST_CHECK(LoadRace(s_level[RELIC], relic) == MAIN_SONG, "a refused file in the Relic folder does not block it");
	s_relicListed = true;
	CTR_TEST_CHECK(LoadRace(s_level[RELIC], relic) == RELIC_SONG, "a good one there comes first");
	edited.music = "retail:7";
	NativeTrackRegistry_Update(s_tracks, &edited);
	CTR_TEST_CHECK(LoadRace(s_level[RELIC], relic) == 0 && Pair(7), "and so does an original song chosen for it");

	NativeTrackRegistry_Destroy(s_tracks);
	return CtrTest_Summary();
}
