#ifdef CTR_CUSTOM_TRACKS

#include <platform/native_custom_tracks.h>
#include <platform/native_custom_content_verify.h>
#include <platform/native_cortex_asset_pins.h>
#include <platform/native_sha256.h>
#include <platform/native_custom_finish.h>
#include <platform/native_tizi_madness.h>
#ifdef CTR_CUSTOM_PACKAGES
#include <platform/native_assets.h>
#include <platform/native_custom_package.h>
#include <platform/native_custom_music.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <ctype.h>
#include <sys/stat.h>

#ifdef CTR_AP
// Bound by prototype, the way every other game-side AP call site does it
// (game/MEMPACK.c, game/231/RB_Blowup.c). Declared in ap/ap_hooks.h.
void AP_LogLine(const char *msg);
#endif

// Custom-track loader, engine half. See native_custom_tracks.h for the model
// and native_custom_tracks_policy.h for every decision this file asks.

// Every line this feature emits goes through here.
//
// It keeps writing to stdout, which is what the harnesses capture and assert
// on, AND in an AP build hands the same text to AP_LogLine, the sink that
// reaches ctr-ap.log. Before this existed the feature logged with bare printf
// to stdout only, so none of it survived a real session: a run that refused a
// track or clamped a sky left no evidence any log grep could find. Both halves
// matter -- dropping stdout would blind the harnesses, and the missing
// AP_LogLine half is what made the first runtime question unanswerable.
void CustomTrack_Log(const char *fmt, ...)
{
	char line[512];
	va_list args;

	va_start(args, fmt);
	vsnprintf(line, sizeof line, fmt, args);
	va_end(args);

	fputs(line, stdout);

#ifdef CTR_AP
	AP_LogLine(line);
#endif
}

#define CUSTOM_TRACK_HASH_CHUNK 65536

// One source file: where it is, what it must hash to, and what verifying it
// concluded. Two of these, one per role (VRM, LEV).
struct CustomTrackSource
{
	char path[CUSTOM_TRACK_PATH_MAX];
	char expectedHash[NATIVE_SHA256_HEX_BYTES];
	u32 verifiedSize;
	int verdict; // enum CustomTrackVerdict
};

static struct CustomTrackFeatureConfig s_customTrackConfig;
static struct CustomTrackSeedDescriptor s_descriptor;
static int s_haveDescriptor = 0;
static struct CustomTrackSource s_customTrackVrm;
static struct CustomTrackSource s_customTrackLev;
static struct OxideFinalTrackDescriptor s_oxideFinalDescriptor;
static struct CustomTrackSource s_oxideFinalVrm;
static struct CustomTrackSource s_oxideFinalLev;
static int s_haveOxideFinalDescriptor;
static int s_oxideFinalVerified;

// Cortex Vortex's own music: the .sca Lockheart published with the track, shipped
// beside the bundled LEV and VRM. It is read when a content-plan race arms that
// exact geometry pair and kept only when its
// sha256 is the pinned one. Optional by design: a missing, changed or unreadable
// file costs the music only (a random retail track's music plays), never the track.
#define CORTEX_LEV_SHA256 CTR_CFG_CORTEX_LEV_SHA256
#define CORTEX_VRM_SHA256 CTR_CFG_CORTEX_VRM_SHA256
#define CORTEX_SCA_SHA256 "ddde81cf1be8042400c717edeeded0d8727e3bb8ba24f0100201708372ef8b1c"
#define CORTEX_SCA_NAME "CVortex Arcade All.sca"
#define CORTEX_SCA_MAX_BYTES (2u * 1024u * 1024u)
static unsigned char *s_cortexMusic;
static size_t s_cortexMusicSize;
// The bytes a level load holds (CustomTrack_CortexMusicHold): the music player
// keeps pointers into them from the bank until the song, so a seed withdrawn
// in between only drops them once the load lets go.
static unsigned char *s_cortexMusicHeld;
// A content-plan package's own music (its pinned .sca in the shared package
// store) goes through the same holder: s_cortexMusic then holds the package's
// bytes and s_musicIsPackage says so. The pending pin is what the arm step
// handed over for the next descriptor, bound to that package's LEV digest so
// it can never be read for another track. Read by each descriptor application
// until the next UseContentFiles forgets it.
static int s_musicIsPackage;
static struct
{
	char path[CUSTOM_TRACK_PATH_MAX];
	char scaSha256[NATIVE_SHA256_HEX_BYTES];
	char levSha256[NATIVE_SHA256_HEX_BYTES];
	unsigned long bytes;
} s_pendingMusic;
static int s_customTracksLoaded = 0;
static struct CustomTrackRaceLatch s_standaloneRace = {.lastRequested = -1};
// Content-plan cup (#133 PR 5): set while the next leg's package is armed
// between two legs, so the active cup context does not hold the loader.
static int s_cupLegSwitch;
static int CustomTrack_LatchHoldsPackage(void)
{
	return (s_standaloneRace.active && !s_cupLegSwitch) || s_standaloneRace.pendingKind == 2;
}
static char s_customTrackServeFault[128];

// Entry owns the verified bytes through asynchronous load and every restart.
// Path changes cannot swap geometry underneath an accepted race identity.
#define CUSTOM_TRACK_RETAINED_FILE_MAX (64u * 1024u * 1024u)
#define CUSTOM_TRACK_RETAINED_LEV "@ctr/standalone/lev"
#define CUSTOM_TRACK_RETAINED_VRM "@ctr/standalone/vrm"
struct CustomTrackRetainedFile { unsigned char *bytes; u32 size; };
static struct CustomTrackRetainedFile s_standaloneLev, s_standaloneVrm;

enum CustomTrackResidentKind
{
	CTR_RESIDENT_GARAGE = 1,
	CTR_RESIDENT_OXIDE_FINAL,
	CTR_RESIDENT_CORTEX_PAD,
	CTR_RESIDENT_EVENT,
	CTR_RESIDENT_STANDALONE,
};

#ifdef CTR_CUSTOM_PACKAGES
#define CUSTOM_TRACK_BOSS_LEV "@ctr/boss/lev"
#define CUSTOM_TRACK_BOSS_VRM "@ctr/boss/vrm"
static struct
{
	int active, level, boss, pinnedAtEntry;
	struct CustomTrackRetainedFile lev, vrm;
	struct CustomTrackResidentSource source;
} s_bossVenueLoad;

static void CustomTrack_ResetBossVenueLoad(void)
{
	free(s_bossVenueLoad.lev.bytes);
	free(s_bossVenueLoad.vrm.bytes);
	memset(&s_bossVenueLoad, 0, sizeof s_bossVenueLoad);
}

static int CustomTrack_BossVenueLoadMatches(int levelID, int bossID)
{
	return s_bossVenueLoad.active && s_bossVenueLoad.level == levelID && s_bossVenueLoad.boss == bossID;
}
#endif

static void CustomTrack_ReleaseStandaloneBytes(void)
{
	free(s_standaloneLev.bytes);
	free(s_standaloneVrm.bytes);
	memset(&s_standaloneLev, 0, sizeof s_standaloneLev);
	memset(&s_standaloneVrm, 0, sizeof s_standaloneVrm);
}

static int CustomTrack_RetainFile(const struct CustomTrackSource *source,
	                             struct CustomTrackRetainedFile *out)
{
	unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
	char hex[NATIVE_SHA256_HEX_BYTES];
	FILE *file;
	unsigned char *bytes;
	size_t got;
	int exact;
	if (!source->verifiedSize || source->verifiedSize > CUSTOM_TRACK_RETAINED_FILE_MAX)
		return 0;
	file = fopen(source->path, "rb");
	if (!file) return 0;
	bytes = malloc(source->verifiedSize);
	if (!bytes) { fclose(file); return 0; }
	got = fread(bytes, 1, source->verifiedSize, file);
	exact = got == source->verifiedSize && fgetc(file) == EOF && !ferror(file);
	fclose(file);
	if (!exact) { free(bytes); return 0; }
	NativeSha256_Buffer(bytes, got, digest);
	NativeSha256_ToHex(digest, hex);
	if (!NativeSha256_HexEquals(hex, source->expectedHash))
	{
		free(bytes);
		return 0;
	}
	out->bytes = bytes;
	out->size = source->verifiedSize;
	return 1;
}

// Scratch used to hand a resolved path back to the caller. The game reads track
// subfiles one at a time on a single thread, so a single buffer is fine.
static char s_customTrackResolved[CUSTOM_TRACK_PATH_MAX];

static const char *CustomTrack_VerdictText(int verdict)
{
	switch (verdict)
	{
	case CTR_CT_VERDICT_OK:
		return "ok";
	case CTR_CT_VERDICT_NO_PATH:
		return "no file configured";
	case CTR_CT_VERDICT_FILE_MISSING:
		return "file missing or empty";
	case CTR_CT_VERDICT_NO_EXPECTED:
		return "no expected sha256 configured";
	case CTR_CT_VERDICT_BAD_EXPECTED:
		return "expected sha256 is not 64 hex digits";
	case CTR_CT_VERDICT_READ_FAILED:
		return "file could not be read";
	case CTR_CT_VERDICT_HASH_MISMATCH:
		return "sha256 mismatch";
	default:
		return "unknown";
	}
}

// Put everything the seed decides back to "no custom track". The two file paths
// and the display name are NOT cleared: all three come from config.ini, are read
// once at startup, and outlive any number of seeds. Leaving the name in place
// cannot show it on a cup that is no longer displaced, because
// CustomTrackPolicy_CupDisplayName answers through the redirect predicate that
// this function just turned off.
static void CustomTrack_ClearCortexMusic(void)
{
	if (s_cortexMusic != s_cortexMusicHeld)
		free(s_cortexMusic);
	s_cortexMusic = NULL;
	s_cortexMusicSize = 0;
	s_musicIsPackage = 0;
}

static void CustomTrack_ResetArmedState(void)
{
	CustomTrack_ReleaseStandaloneBytes();
	CustomTrack_ClearCortexMusic();
	s_customTrackConfig.mappedLevelID = -1;
	s_customTrackConfig.contentVerified = 0;
	s_customTrackConfig.raceEnabled = 0;
	s_customTrackConfig.raceCupID = -1;
	s_customTrackConfig.raceLaps = 0;
	s_customTrackConfig.raceBoxes = 0;
	s_customTrackConfig.raceFieldSize = 0;
	s_customTrackConfig.standalone = 0;

	s_customTrackVrm.expectedHash[0] = '\0';
	s_customTrackLev.expectedHash[0] = '\0';
	s_customTrackVrm.verdict = CTR_CT_VERDICT_NO_PATH;
	s_customTrackLev.verdict = CTR_CT_VERDICT_NO_PATH;
	s_customTrackVrm.verifiedSize = 0;
	s_customTrackLev.verifiedSize = 0;
}

static char *CustomTrack_Trim(char *s)
{
	while (isspace((unsigned char)*s))
		s++;
	if (*s == '\0')
		return s;
	char *end = s + strlen(s) - 1;
	while (end > s && isspace((unsigned char)*end))
		end--;
	*(end + 1) = '\0';
	return s;
}

static void CustomTrack_CopyField(char *dst, size_t dstSize, const char *src)
{
	size_t len = strlen(src);

	if (len > dstSize - 1)
		len = dstSize - 1;

	memcpy(dst, src, len);
	dst[len] = '\0';
}

// Hash a whole file and compare against its configured digest. Sets
// source->verdict and, on OK, source->verifiedSize.
static void CustomTrack_VerifySource(struct CustomTrackSource *source, const char *roleName)
{
	struct NativeSha256Ctx ctx;
	unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
	char actualHex[NATIVE_SHA256_HEX_BYTES];
	unsigned char chunk[CUSTOM_TRACK_HASH_CHUNK];
	struct stat st;
	FILE *f;
	u32 total = 0;
	size_t got;

	source->verifiedSize = 0;

	if (source->path[0] == '\0')
	{
		source->verdict = CTR_CT_VERDICT_NO_PATH;
		return;
	}

	if (source->expectedHash[0] == '\0')
	{
		source->verdict = CTR_CT_VERDICT_NO_EXPECTED;
		CustomTrack_Log("[CustomTracks] REFUSED %s \"%s\": %s\n", roleName, source->path,
                                CustomTrack_VerdictText(source->verdict));
		return;
	}

	if (strlen(source->expectedHash) != NATIVE_SHA256_DIGEST_BYTES * 2)
	{
		source->verdict = CTR_CT_VERDICT_BAD_EXPECTED;
		CustomTrack_Log("[CustomTracks] REFUSED %s \"%s\": %s\n", roleName, source->path,
                                CustomTrack_VerdictText(source->verdict));
		return;
	}

	if (stat(source->path, &st) != 0 || st.st_size <= 0)
	{
		source->verdict = CTR_CT_VERDICT_FILE_MISSING;
		CustomTrack_Log("[CustomTracks] REFUSED %s \"%s\": %s\n", roleName, source->path,
                                CustomTrack_VerdictText(source->verdict));
		return;
	}

	f = fopen(source->path, "rb");
	if (f == NULL)
	{
		source->verdict = CTR_CT_VERDICT_READ_FAILED;
		CustomTrack_Log("[CustomTracks] REFUSED %s \"%s\": %s\n", roleName, source->path,
                                CustomTrack_VerdictText(source->verdict));
		return;
	}

	NativeSha256_Init(&ctx);
	while ((got = fread(chunk, 1, sizeof(chunk), f)) > 0)
	{
		NativeSha256_Update(&ctx, chunk, got);
		total += (u32)got;
	}

	if (ferror(f))
	{
		fclose(f);
		source->verdict = CTR_CT_VERDICT_READ_FAILED;
		CustomTrack_Log("[CustomTracks] REFUSED %s \"%s\": %s\n", roleName, source->path,
                                CustomTrack_VerdictText(source->verdict));
		return;
	}
	fclose(f);

	NativeSha256_Final(&ctx, digest);
	NativeSha256_ToHex(digest, actualHex);

	if (!NativeSha256_HexEquals(source->expectedHash, actualHex))
	{
		source->verdict = CTR_CT_VERDICT_HASH_MISMATCH;
		CustomTrack_Log("[CustomTracks] REFUSED %s \"%s\": %s\n", roleName, source->path,
                                CustomTrack_VerdictText(source->verdict));
		CustomTrack_Log("[CustomTracks]   expected %s\n", source->expectedHash);
		CustomTrack_Log("[CustomTracks]   actual   %s\n", actualHex);
		return;
	}

	source->verdict = CTR_CT_VERDICT_OK;
	source->verifiedSize = total;
	CustomTrack_Log("[CustomTracks] verified %s \"%s\" (%u bytes, sha256 %s)\n", roleName, source->path,
                        (unsigned)total, actualHex);
}

// The armed race is a bundled Cortex Vortex pair: the seed's digests are its
// pins, the main pair's or, in a Relic Race, the relic pair's (CV1). A Saphi
// download of Cortex Vortex is a different package and never matches.
static int CustomTrack_DescriptorIsCortex(void)
{
	return s_haveDescriptor &&
	       ((NativeSha256_HexEquals(CORTEX_LEV_SHA256, s_descriptor.levSha256) &&
	         NativeSha256_HexEquals(CORTEX_VRM_SHA256, s_descriptor.vrmSha256)) ||
	        (NativeSha256_HexEquals(CTR_CFG_CORTEX_RELIC_LEV_SHA256, s_descriptor.levSha256) &&
	         NativeSha256_HexEquals(CTR_CFG_CORTEX_RELIC_VRM_SHA256, s_descriptor.vrmSha256)));
}

static unsigned char *CustomTrack_ReadMusicFile(const char *path, unsigned long expectedBytes,
                                                const char *sha256, size_t *size, const char **error)
{
	unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
	char hex[NATIVE_SHA256_HEX_BYTES];
	long length;
	*size = 0;
	if (error) *error = "cannot read the pinned music file";
	FILE *f = fopen(path, "rb");
	if (!f)
		return NULL;
	if (fseek(f, 0, SEEK_END) != 0 || (length = ftell(f)) <= 0 ||
	    (unsigned long)length > CORTEX_SCA_MAX_BYTES ||
	    (expectedBytes != 0 && (unsigned long)length != expectedBytes) || fseek(f, 0, SEEK_SET) != 0)
	{
		fclose(f);
		if (error) *error = "invalid pinned music size or file";
		return NULL;
	}
	unsigned char *bytes = (unsigned char *)malloc((size_t)length);
	if (!bytes || fread(bytes, 1, (size_t)length, f) != (size_t)length)
	{
		fclose(f);
		free(bytes);
		return NULL;
	}
	fclose(f);
	NativeSha256_Buffer(bytes, (size_t)length, digest);
	NativeSha256_ToHex(digest, hex);
	if (!NativeSha256_HexEquals(sha256, hex))
	{
		free(bytes);
		if (error) *error = "pinned music SHA-256 mismatch";
		return NULL;
	}
	*size = (size_t)length;
	if (error) *error = NULL;
	return bytes;
}

// The bundled SCA lives beside the verified Cortex Vortex LEV.
static unsigned char *CustomTrack_ReadCortexMusic(const char *levPath, size_t *size, const char **error)
{
	char path[CUSTOM_TRACK_PATH_MAX];
	const char *slash = strrchr(levPath, '/');
	const char *back = strrchr(levPath, '\\');
	if (back != NULL && (slash == NULL || back > slash))
		slash = back;
	size_t dirLength = slash ? (size_t)(slash - levPath) + 1 : 0;
	*size = 0;
	if (dirLength + sizeof CORTEX_SCA_NAME > sizeof path)
	{
		if (error) *error = "invalid bundled music path";
		return NULL;
	}
	memcpy(path, levPath, dirLength);
	memcpy(path + dirLength, CORTEX_SCA_NAME, sizeof CORTEX_SCA_NAME);
	return CustomTrack_ReadMusicFile(path, 0, CORTEX_SCA_SHA256, size, error);
}

static void CustomTrack_LoadCortexMusic(const char *levPath)
{
	CustomTrack_ClearCortexMusic();
	s_cortexMusic = CustomTrack_ReadCortexMusic(levPath, &s_cortexMusicSize, NULL);
	if (!s_cortexMusic)
	{
		CustomTrack_Log("[CortexVortex] music unavailable or failed verification, a random retail track's music plays\n");
		return;
	}
	CustomTrack_Log("[CortexVortex] music verified (%u bytes)\n", (unsigned)s_cortexMusicSize);
}

// Read the pending package .sca whole and keep it only when its size and sha256
// are the package's pin and the descriptor's LEV is the one the pin was made
// for. Anything else costs the music only: a random retail track's music plays.
static void CustomTrack_LoadPackageMusic(void)
{
	CustomTrack_ClearCortexMusic();
	if (s_pendingMusic.path[0] == '\0')
		return;
	if (!NativeSha256_HexEquals(s_pendingMusic.levSha256, s_descriptor.levSha256) || s_pendingMusic.bytes == 0 ||
	    s_pendingMusic.bytes > CORTEX_SCA_MAX_BYTES)
	{
		CustomTrack_Log("[CustomTracks] track music not used: it belongs to another package\n");
		memset(&s_pendingMusic, 0, sizeof s_pendingMusic);
		return;
	}
	s_cortexMusic = CustomTrack_ReadMusicFile(s_pendingMusic.path, s_pendingMusic.bytes,
	                                        s_pendingMusic.scaSha256, &s_cortexMusicSize, NULL);
	if (!s_cortexMusic)
	{
		CustomTrack_Log("[CustomTracks] track music unavailable or failed verification, a random retail track's music plays\n");
		return;
	}
	s_musicIsPackage = 1;
	CustomTrack_Log("[CustomTracks] track music verified (%u bytes)\n", (unsigned)s_cortexMusicSize);
}

static void CustomTrack_ForgetContentMusic(void)
{
	memset(&s_pendingMusic, 0, sizeof s_pendingMusic);
}

int CustomTrack_UseContentMusic(const char *scaPath, const char *scaSha256, unsigned long scaBytes,
	                            const char *levSha256)
{
	if (CustomTrack_LatchHoldsPackage())
		return 0;
	CustomTrack_ForgetContentMusic();
	if (scaPath == NULL || scaSha256 == NULL || levSha256 == NULL || scaBytes == 0 ||
	    strlen(scaPath) >= sizeof s_pendingMusic.path || strlen(scaSha256) != NATIVE_SHA256_HEX_BYTES - 1 ||
	    strlen(levSha256) != NATIVE_SHA256_HEX_BYTES - 1)
		return 0;
	CustomTrack_CopyField(s_pendingMusic.path, sizeof s_pendingMusic.path, scaPath);
	CustomTrack_CopyField(s_pendingMusic.scaSha256, sizeof s_pendingMusic.scaSha256, scaSha256);
	CustomTrack_CopyField(s_pendingMusic.levSha256, sizeof s_pendingMusic.levSha256, levSha256);
	s_pendingMusic.bytes = scaBytes;
	return 1;
}

int CustomTrack_CortexMusic(const void **data, size_t *size)
{
	if (data)
		*data = NULL;
	if (size)
		*size = 0;
	if (!data || !size || !s_cortexMusic || !s_customTrackConfig.contentVerified ||
	    (!s_musicIsPackage && !CustomTrack_DescriptorIsCortex()))
		return 0;
	*data = s_cortexMusic;
	*size = s_cortexMusicSize;
	return 1;
}

int CustomTrack_CortexMusicHold(const void **data, size_t *size)
{
	CustomTrack_CortexMusicRelease();
	if (!CustomTrack_CortexMusic(data, size))
		return 0;
	s_cortexMusicHeld = s_cortexMusic;
	return 1;
}

void CustomTrack_CortexMusicRelease(void)
{
	if (s_cortexMusicHeld != NULL && s_cortexMusicHeld != s_cortexMusic)
		free(s_cortexMusicHeld);
	s_cortexMusicHeld = NULL;
}

// The race on screen is the plan's Cortex Vortex entry (its context says so)
// with the bundled pair armed. A package that happens to carry the same files
// under another entry is not.
int CustomTrack_CortexMusicServing(int levelID, int adventureCupActive, int cupID)
{
	const struct CustomTrackRaceContext *race = CustomTrack_StandaloneContext(levelID);

	if (race == NULL || race->retail || s_cortexMusic == NULL)
		return 0;
	// A package's own music plays on the slot that package is served on; the
	// Cortex Vortex music only for its own entry on host 13.
	if (s_musicIsPackage ? (race->cortex || levelID != race->hostLevelID)
	                     : !(levelID == 13 && race->cortex && CustomTrack_DescriptorIsCortex()))
		return 0;
	return CustomTrack_ServingLoad(levelID, adventureCupActive, cupID);
}

void CustomTrack_ClearOxideFinalDescriptor(void)
{
	memset(&s_oxideFinalDescriptor, 0, sizeof s_oxideFinalDescriptor);
	memset(&s_oxideFinalVrm, 0, sizeof s_oxideFinalVrm);
	memset(&s_oxideFinalLev, 0, sizeof s_oxideFinalLev);
	s_haveOxideFinalDescriptor = 0;
	s_oxideFinalVerified = 0;
}

int CustomTrack_ApplyOxideFinalDescriptor(const struct OxideFinalTrackDescriptor *d,
	                                       const char *assetDir)
{
	if (d == NULL || (!d->enabled && !d->padTrackEnabled))
	{
		CustomTrack_ClearOxideFinalDescriptor();
		return d != NULL;
	}
	if (s_haveOxideFinalDescriptor && !memcmp(&s_oxideFinalDescriptor, d, sizeof *d))
		return s_oxideFinalVerified;
	CustomTrack_ClearOxideFinalDescriptor();
	s_oxideFinalDescriptor = *d;
	s_haveOxideFinalDescriptor = 1;
	if (assetDir == NULL || d->hostLevelID != 13 ||
	    snprintf(s_oxideFinalLev.path, sizeof s_oxideFinalLev.path,
	             "%s/tracks/cortex-vortex/" CTR_CFG_CORTEX_LEV_FILE, assetDir) >= (int)sizeof s_oxideFinalLev.path ||
	    snprintf(s_oxideFinalVrm.path, sizeof s_oxideFinalVrm.path,
	             "%s/tracks/cortex-vortex/" CTR_CFG_CORTEX_VRM_FILE, assetDir) >= (int)sizeof s_oxideFinalVrm.path)
	{
		CustomTrack_Log("[CortexVortex] REFUSED: bundled asset path or host LevelID is invalid\n");
		return 0;
	}
	CustomTrack_CopyField(s_oxideFinalLev.expectedHash, sizeof s_oxideFinalLev.expectedHash, d->levSha256);
	CustomTrack_CopyField(s_oxideFinalVrm.expectedHash, sizeof s_oxideFinalVrm.expectedHash, d->vrmSha256);
	CustomTrack_VerifySource(&s_oxideFinalLev, "Cortex Vortex lev");
	CustomTrack_VerifySource(&s_oxideFinalVrm, "Cortex Vortex vrm");
	s_oxideFinalVerified = s_oxideFinalLev.verdict == CTR_CT_VERDICT_OK &&
	                       s_oxideFinalVrm.verdict == CTR_CT_VERDICT_OK;
	if (!s_oxideFinalVerified)
		CustomTrack_Log("[CortexVortex] REFUSED: exact bundled pair is missing or mismatched; %s%s%s will not load\n",
		                d->enabled ? "the Final Challenge" : "",
		                (d->enabled && d->padTrackEnabled) ? " and " : "",
		                d->padTrackEnabled ? "the Cortex Vortex pad track" : "");
	else
		CustomTrack_Log("[CortexVortex] armed for %s%s%s\n",
		                d->enabled ? "N. Oxide's Final Challenge" : "",
		                (d->enabled && d->padTrackEnabled) ? " and " : "",
		                d->padTrackEnabled ? "the pad track (destination 110)" : "");
	return s_oxideFinalVerified;
}

int CustomTrack_ReverifyOxideFinalContent(void)
{
	if (!s_haveOxideFinalDescriptor ||
	    (!s_oxideFinalDescriptor.enabled && !s_oxideFinalDescriptor.padTrackEnabled))
		return 1;
	CustomTrack_VerifySource(&s_oxideFinalLev, "Cortex Vortex lev preflight");
	CustomTrack_VerifySource(&s_oxideFinalVrm, "Cortex Vortex vrm preflight");
	s_oxideFinalVerified = s_oxideFinalLev.verdict == CTR_CT_VERDICT_OK &&
	                       s_oxideFinalVrm.verdict == CTR_CT_VERDICT_OK;
	return s_oxideFinalVerified;
}

int CustomTrack_OxideFinalReady(void) { return s_oxideFinalVerified; }

static struct GarageVenueDescriptor s_garageVenue[CUSTOM_TRACK_GARAGE_VENUES];
static struct CustomTrackSource s_garageVenueLev[CUSTOM_TRACK_GARAGE_VENUES];
static struct CustomTrackSource s_garageVenueVrm[CUSTOM_TRACK_GARAGE_VENUES];
static int s_garageVenueVerified[CUSTOM_TRACK_GARAGE_VENUES];

void CustomTrack_ClearGarageVenueDescriptors(void)
{
	memset(s_garageVenue, 0, sizeof s_garageVenue);
	memset(s_garageVenueLev, 0, sizeof s_garageVenueLev);
	memset(s_garageVenueVrm, 0, sizeof s_garageVenueVrm);
	memset(s_garageVenueVerified, 0, sizeof s_garageVenueVerified);
}

int CustomTrack_ApplyGarageVenueDescriptor(int garage, const struct GarageVenueDescriptor *d)
{
	if (garage < 0 || garage >= CUSTOM_TRACK_GARAGE_VENUES)
		return 0;
	if (d != NULL && d->enabled && !memcmp(&s_garageVenue[garage], d, sizeof *d))
		return s_garageVenueVerified[garage];
	memset(&s_garageVenue[garage], 0, sizeof s_garageVenue[garage]);
	memset(&s_garageVenueLev[garage], 0, sizeof s_garageVenueLev[garage]);
	memset(&s_garageVenueVrm[garage], 0, sizeof s_garageVenueVrm[garage]);
	s_garageVenueVerified[garage] = 0;
	if (d == NULL || !d->enabled)
		return 1;
	s_garageVenue[garage] = *d;
	if (snprintf(s_garageVenueLev[garage].path, sizeof s_garageVenueLev[garage].path, "%s", d->levPath) >=
	        (int)sizeof s_garageVenueLev[garage].path ||
	    snprintf(s_garageVenueVrm[garage].path, sizeof s_garageVenueVrm[garage].path, "%s", d->vrmPath) >=
	        (int)sizeof s_garageVenueVrm[garage].path || d->hostLevelID < 0)
	{
		CustomTrack_Log("[CustomTracks] garage %d venue REFUSED: file path or host LevelID is invalid\n", garage);
		return 0;
	}
	CustomTrack_CopyField(s_garageVenueLev[garage].expectedHash, sizeof s_garageVenueLev[garage].expectedHash, d->levSha256);
	CustomTrack_CopyField(s_garageVenueVrm[garage].expectedHash, sizeof s_garageVenueVrm[garage].expectedHash, d->vrmSha256);
	CustomTrack_VerifySource(&s_garageVenueLev[garage], "garage venue lev");
	CustomTrack_VerifySource(&s_garageVenueVrm[garage], "garage venue vrm");
	s_garageVenueVerified[garage] = s_garageVenueLev[garage].verdict == CTR_CT_VERDICT_OK &&
	                                s_garageVenueVrm[garage].verdict == CTR_CT_VERDICT_OK;
	CustomTrack_Log("[CustomTracks] garage %d venue %s on host %d\n", garage,
	                s_garageVenueVerified[garage] ? "armed" : "REFUSED: files missing or mismatched", d->hostLevelID);
	return s_garageVenueVerified[garage];
}

int CustomTrack_GarageVenueReady(int garage)
{
	return garage >= 0 && garage < CUSTOM_TRACK_GARAGE_VENUES && s_garageVenueVerified[garage];
}

int CustomTrack_GarageVenueServing(int levelID, int bossID, int adventureBossActive)
{
	if (!adventureBossActive || bossID < 0 || bossID >= CUSTOM_TRACK_GARAGE_VENUES)
		return -1;
#ifdef CTR_CUSTOM_PACKAGES
	if (CustomTrack_BossVenueLoadMatches(levelID, bossID) && !s_bossVenueLoad.lev.bytes)
		return -1;
#endif
	return s_garageVenueVerified[bossID] && s_garageVenue[bossID].enabled &&
	       s_garageVenue[bossID].hostLevelID == levelID ? bossID : -1;
}

// WF1: the LEV and VRM pins a boss race on a custom venue serves; 0 if none.
int CustomTrack_BossVenuePins(int levelID, int bossID, int adventureBossActive, const char **lev, const char **vrm)
{
	const int garage = CustomTrack_GarageVenueServing(levelID, bossID, adventureBossActive);
	if (garage >= 0)
	{
		*lev = s_garageVenue[garage].levSha256;
		*vrm = s_garageVenue[garage].vrmSha256;
		return 1;
	}
	if (CustomTrack_OxideFinalServing(levelID, bossID, adventureBossActive))
	{
		*lev = s_oxideFinalDescriptor.levSha256;
		*vrm = s_oxideFinalDescriptor.vrmSha256;
		return 1;
	}
	return 0;
}

int CustomTrack_OxideFinalServing(int levelID, int bossID, int adventureBossActive)
{
#ifdef CTR_CUSTOM_PACKAGES
	if (CustomTrack_BossVenueLoadMatches(levelID, bossID) && !s_bossVenueLoad.lev.bytes)
		return 0;
#endif
	return s_oxideFinalVerified && s_oxideFinalDescriptor.enabled &&
	       adventureBossActive && levelID == s_oxideFinalDescriptor.hostLevelID && bossID == 5;
}

static void CustomTrack_DescribeGarage(const struct GarageVenueDescriptor *venue,
                                      struct CustomTrackResidentSource *resident)
{
	memset(resident, 0, sizeof *resident);
	resident->kind = CTR_RESIDENT_GARAGE;
	resident->levelID = venue->hostLevelID;
	resident->roomIdentity = venue->roomIdentity;
	memcpy(resident->trackID, venue->trackID, sizeof resident->trackID);
	memcpy(resident->packageRevision, venue->packageRevision, sizeof resident->packageRevision);
	memcpy(resident->packageUuid, venue->navPackageUuid, sizeof resident->packageUuid);
	memcpy(resident->levSha256, venue->levSha256, sizeof resident->levSha256);
	memcpy(resident->vrmSha256, venue->vrmSha256, sizeof resident->vrmSha256);
}

#ifdef CTR_CUSTOM_PACKAGES
// See native_custom_tracks.h. The pick key is the race context's track key for
// a pad or cup leg, the venue's track key for a garage venue, the bundled
// pair's LEV pin for the Oxide Final venue and the bundled Cortex Vortex pad
// track, and the armed descriptor's LEV pin for a legacy event race, which has
// no standalone context.
int CustomTrack_MusicFallbackLevel(int levelID, int adventureCupActive, int cupID, int bossID, int adventureBossActive)
{
	const struct CustomTrackRaceContext *race = CustomTrack_StandaloneContext(levelID);
	int garage;

	if (race != NULL)
		return !race->retail && CustomTrack_ServingLoad(levelID, adventureCupActive, cupID)
		       ? CustomMusic_FallbackPick(race->roomIdentity, race->trackID) : -1;
	if (CustomTrack_ServingLoad(levelID, adventureCupActive, cupID))
		return CustomMusic_FallbackPick(0, s_descriptor.levSha256);
	garage = CustomTrack_GarageVenueServing(levelID, bossID, adventureBossActive);
	if (garage >= 0)
		return CustomMusic_FallbackPick(s_garageVenue[garage].roomIdentity, s_garageVenue[garage].trackID);
	if (CustomTrack_OxideFinalServing(levelID, bossID, adventureBossActive) ||
	    CustomTrack_CortexTrackServing(levelID, adventureBossActive))
		return CustomMusic_FallbackPick(0, s_oxideFinalDescriptor.levSha256);
	return -1;
}
#endif

#ifdef CTR_CUSTOM_PACKAGES
static int CustomTrack_PrepareBossVenueLoad(int levelID, int bossID)
{
	if (CustomTrack_BossVenueLoadMatches(levelID, bossID))
		return s_bossVenueLoad.lev.bytes != NULL;

	int garage = CustomTrack_GarageVenueServing(levelID, bossID, 1);
	const struct GarageVenueDescriptor *venue = NULL;
	const struct CustomTrackSource *lev, *vrm;
	if (garage >= 0)
	{
		venue = &s_garageVenue[garage];
		lev = &s_garageVenueLev[garage];
		vrm = &s_garageVenueVrm[garage];
	}
	else if (CustomTrack_OxideFinalServing(levelID, bossID, 1))
	{
		lev = &s_oxideFinalLev;
		vrm = &s_oxideFinalVrm;
	}
	else
		return 0;

	// Bind the pair before either the geometry or optional track audio uses it.
	// The garage refuses entry if it cannot retain the advertised pair.
	int retained = CustomTrack_RetainFile(lev, &s_bossVenueLoad.lev) &&
	               CustomTrack_RetainFile(vrm, &s_bossVenueLoad.vrm);
	if (!retained)
		CustomTrack_ResetBossVenueLoad();
	s_bossVenueLoad.active = 1;
	s_bossVenueLoad.level = levelID;
	s_bossVenueLoad.boss = bossID;
	if (!retained)
		return 0;

	// Keep the provenance with the retained pair across seed preflight refreshes.
	if (venue)
		CustomTrack_DescribeGarage(venue, &s_bossVenueLoad.source);
	else
	{
		memset(&s_bossVenueLoad.source, 0, sizeof s_bossVenueLoad.source);
		s_bossVenueLoad.source.kind = CTR_RESIDENT_OXIDE_FINAL;
		s_bossVenueLoad.source.levelID = levelID;
		memcpy(s_bossVenueLoad.source.levSha256, lev->expectedHash, sizeof s_bossVenueLoad.source.levSha256);
		memcpy(s_bossVenueLoad.source.vrmSha256, vrm->expectedHash, sizeof s_bossVenueLoad.source.vrmSha256);
	}
	return 1;
}

int CustomTrack_PrepareGarageVenueEntry(int levelID, int bossID)
{
	CustomTrack_ResetBossVenueLoad();
	if (CustomTrack_GarageVenueServing(levelID, bossID, 1) < 0)
		return 1; // A retail garage venue has no package to retain.
	if (!CustomTrack_PrepareBossVenueLoad(levelID, bossID))
	{
		CustomTrack_Log("[CustomTracks] boss garage entry refused: the venue pair could not be verified\n");
		return 0;
	}
	s_bossVenueLoad.pinnedAtEntry = 1;
	return 1;
}

unsigned char *CustomTrack_ReadBossMusic(int levelID, int bossID, size_t *size, const char **error)
{
	*size = 0;
	*error = NULL;
	if (!CustomTrack_PrepareBossVenueLoad(levelID, bossID))
	{
		if (CustomTrack_BossVenueLoadMatches(levelID, bossID))
			*error = "could not retain the verified boss venue pair";
		return NULL;
	}

	int garage = CustomTrack_GarageVenueServing(levelID, bossID, 1);
	const struct GarageVenueDescriptor *venue = garage >= 0 ? &s_garageVenue[garage] : NULL;
	if (!venue)
		return s_bossVenueLoad.source.kind == CTR_RESIDENT_OXIDE_FINAL ?
		       CustomTrack_ReadCortexMusic(s_oxideFinalLev.path, size, error) : NULL;
	if (!NativeSha256_HexEquals(venue->levSha256, s_bossVenueLoad.source.levSha256) ||
	    !NativeSha256_HexEquals(venue->vrmSha256, s_bossVenueLoad.source.vrmSha256))
		return NULL;

	if (venue->cortex && NativeSha256_HexEquals(CORTEX_LEV_SHA256, venue->levSha256) &&
	    NativeSha256_HexEquals(CORTEX_VRM_SHA256, venue->vrmSha256))
		return CustomTrack_ReadCortexMusic(s_garageVenueLev[garage].path, size, error);

	char path[512], sha256[NATIVE_SHA256_HEX_BYTES];
	unsigned long bytes;
	if (!venue->musicPackageRevision[0] ||
	    !CustomPackage_FindPinnedMusicWithStatus(NativeAssets_GetAssetDir(), venue->musicPackageRevision, venue->packageUuid, 0,
	                                          venue->levSha256, venue->levBytes, venue->vrmSha256, venue->vrmBytes,
	                                          path, sizeof path, sha256, &bytes, error))
		return NULL;
	return CustomTrack_ReadMusicFile(path, bytes, sha256, size, error);
}
#endif

static struct CortexTrackLatch s_cortexTrackLatch = {-1, 0, 0, -1};

void CustomTrack_CortexTrackSelectNextLoad(int cortex)
{
	CortexTrackLatch_Select(&s_cortexTrackLatch, cortex);
}

void CustomTrack_CortexTrackOnRequestLoad(int levelID)
{
	int was = s_cortexTrackLatch.current;
	CortexTrackLatch_OnRequest(&s_cortexTrackLatch, levelID);
	if (was != s_cortexTrackLatch.current)
		CustomTrack_Log("[CortexVortex] pad-track serving %s (level request %d)\n",
		                s_cortexTrackLatch.current ? "ON" : "off", levelID);
}

int CustomTrack_CortexTrackIntent(int levelID, int adventureBossActive)
{
	return CortexTrackLatch_Identity(&s_cortexTrackLatch, levelID, adventureBossActive);
}

int CustomTrack_CortexTrackServing(int levelID, int adventureBossActive)
{
	return CustomTrack_CortexTrackIntent(levelID, adventureBossActive) &&
	       s_haveOxideFinalDescriptor && s_oxideFinalDescriptor.padTrackEnabled &&
	       s_oxideFinalVerified;
}

int CustomTrack_CortexTrackPrevServed(void)
{
	return s_cortexTrackLatch.prevServed;
}

int CustomTrack_CortexTrackReady(void)
{
	return s_haveOxideFinalDescriptor && s_oxideFinalDescriptor.padTrackEnabled &&
	       s_oxideFinalVerified;
}

void CustomTrack_Load(void)
{
	FILE *f;
	char line[1024];
	char section[64] = "";
	char navUuidText[64] = "";
	char navRevText[32] = "";

	// Idempotent: parse and verify exactly once per run.
	if (s_customTracksLoaded)
		return;
	s_customTracksLoaded = 1;

	memset(&s_customTrackConfig, 0, sizeof(s_customTrackConfig));
	memset(&s_customTrackVrm, 0, sizeof(s_customTrackVrm));
	memset(&s_customTrackLev, 0, sizeof(s_customTrackLev));

	// Disarmed until a seed hands over a descriptor. There is deliberately no
	// config.ini path to a working feature any more: no block on the wire means
	// the feature is fully off, whatever config.ini says.
	memset(&s_descriptor, 0, sizeof(s_descriptor));
	s_haveDescriptor = 0;
	CustomTrack_ResetArmedState();

	f = fopen("config.ini", "r");
	if (f == NULL)
	{
		// No config is a valid state: behave exactly like the retail build.
		CustomTrack_Log("[CustomTracks] config.ini not found, loader disarmed\n");
		return;
	}

	// Same INI shape as platform/native_config.c: [section] headers, key = value
	// lines, ';' or '#' comments. The loader's keys live in [CustomTracks].
	while (fgets(line, sizeof(line), f))
	{
		char *p = CustomTrack_Trim(line);
		char *eq;
		char *key;
		char *value;

		if (*p == '\0' || *p == ';' || *p == '#')
			continue;

		if (*p == '[')
		{
			char *end = strchr(p + 1, ']');
			if (end)
			{
				*end = '\0';
				CustomTrack_CopyField(section, sizeof(section), p + 1);
			}
			continue;
		}

		if (strcmp(section, "CustomTracks") != 0)
			continue;

		eq = strchr(p, '=');
		if (eq == NULL)
			continue;

		*eq = '\0';
		key = CustomTrack_Trim(p);
		value = CustomTrack_Trim(eq + 1);

		if (*value == '\0')
			continue;

		// config.ini carries ONLY where the two files are, and what to call the
		// track on screen. Everything else the loader needs -- both digests, the
		// lap count, the host slot, which cup is replaced, and whether boxes are
		// allowed -- arrives from slot_data, so the seed is the single authority
		// on what is SERVED and a local file cannot talk this client into racing
		// content the seed did not name.
		//
		// The name is here and not on the wire precisely because it is the one
		// thing that changes nothing about what is served. Decision 10 records
		// that a descriptor field is the proper long-term home for it. The two
		// nav-identity keys below join it for the same reason, and carry the
		// same caveat: decision 11 records that they belong in the descriptor.
		if (strcmp(key, "custom_track_vrm") == 0)
			CustomTrack_CopyField(s_customTrackVrm.path, sizeof(s_customTrackVrm.path), value);
		else if (strcmp(key, "custom_track_lev") == 0)
			CustomTrack_CopyField(s_customTrackLev.path, sizeof(s_customTrackLev.path), value);
		else if (strcmp(key, "custom_track_name") == 0)
			CustomTrack_CopyField(s_customTrackConfig.raceName, sizeof(s_customTrackConfig.raceName), value);
		else if (strcmp(key, "custom_track_nav_uuid") == 0)
			CustomTrack_CopyField(navUuidText, sizeof(navUuidText), value);
		else if (strcmp(key, "custom_track_nav_rev") == 0)
			CustomTrack_CopyField(navRevText, sizeof(navRevText), value);
	}

	fclose(f);

	// A name that cannot go on screen is dropped HERE, once, with a reason,
	// rather than being re-judged silently at every draw. The cup then shows the
	// retail name, which is exactly what a client with no name configured shows.
	if (s_customTrackConfig.raceName[0] != '\0')
	{
		const char *why = NULL;

		if (CustomTrackPolicy_NameFits(s_customTrackConfig.raceName, &why))
		{
			CustomTrack_Log("[CustomTracks] displaced cup will be called \"%s\" (%d of %d pixels at FONT_BIG)\n",
			                s_customTrackConfig.raceName,
			                CustomTrackPolicy_NameWidthPixels(s_customTrackConfig.raceName), CTR_CT_NAME_MAX_PIXELS);
		}
		else
		{
			CustomTrack_Log("[CustomTracks] custom_track_name ignored: %s; the cup keeps its retail name\n", why);
			s_customTrackConfig.raceName[0] = '\0';
		}
	}

	// Decision 11: resolve the package's recording identity, once, here, for the
	// same reason the name is resolved here -- so no later caller has to re-judge
	// the text and risk disagreeing about it.
	//
	// Every failure below lands in the same place: navIdentityValid stays 0, the
	// track is still served, and recordings simply fall back to the legacy retail
	// interpretation. A malformed identity costs the AI lines, never the race.
	if (navUuidText[0] != '\0')
	{
		if (CustomTrackPolicy_ParseNavUuid(navUuidText, s_customTrackConfig.navTrackUuid))
		{
			s_customTrackConfig.navIdentityValid = 1;
			s_customTrackConfig.navRevision = 1; // the default when no revision is configured

			if (navRevText[0] != '\0' && !CustomTrackPolicy_ParseNavRevision(navRevText, &s_customTrackConfig.navRevision))
			{
				s_customTrackConfig.navRevision = 1;
				CustomTrack_Log("[CustomTracks] custom_track_nav_rev \"%s\" is not a positive whole number; "
				                "using revision 1\n",
				                navRevText);
			}

			CustomTrack_Log("[CustomTracks] recordings identify as %s revision %u\n", navUuidText,
			                s_customTrackConfig.navRevision);
		}
		else
		{
			CustomTrack_Log("[CustomTracks] custom_track_nav_uuid \"%s\" is not a canonical 8-4-4-4-12 UUID; "
			                "this build stamps and matches no custom-track recording identity\n",
			                navUuidText);
		}
	}
	else if (navRevText[0] != '\0')
	{
		CustomTrack_Log("[CustomTracks] custom_track_nav_rev is set but custom_track_nav_uuid is not; "
		                "a revision alone identifies nothing and is ignored\n");
	}

	if (s_customTrackVrm.path[0] == '\0' && s_customTrackLev.path[0] == '\0')
	{
		CustomTrack_Log("[CustomTracks] no track files configured; the feature stays off\n");
		return;
	}

	CustomTrack_Log("[CustomTracks] track files configured; awaiting a seed descriptor\n");
	CustomTrack_Log("[CustomTracks]   vrm \"%s\"\n", s_customTrackVrm.path);
	CustomTrack_Log("[CustomTracks]   lev \"%s\"\n", s_customTrackLev.path);
}

void CustomTrack_ClearSeedDescriptor(void)
{
	if (!s_customTracksLoaded)
		CustomTrack_Load();

	if (!s_haveDescriptor)
		return;

	// A seed that goes away takes the whole feature with it. Nothing is served
	// and every cup is back to its vanilla legs on the very next read.
	CustomTrack_Log("[CustomTracks] seed descriptor withdrawn; the feature is off\n");
	memset(&s_descriptor, 0, sizeof(s_descriptor));
	s_haveDescriptor = 0;
	CustomTrack_ResetArmedState();
}

int CustomTrack_UseManagedPackage(const struct CustomTrackManagerPackage *package,
	                              const struct CustomTrackManagerStatus *status)
{
	if (CustomTrack_LatchHoldsPackage())
		return 0; // A prepared/active race retains its exact package until exit.
	unsigned char uuid[CTR_CT_NAV_UUID_BYTES];

	if (!s_customTracksLoaded)
		CustomTrack_Load();
	if (package == NULL || status == NULL || status->state != CTR_CT_MANAGER_READY ||
	    status->levPath[0] == '\0' || status->vrmPath[0] == '\0' ||
	    strlen(status->levPath) >= sizeof s_customTrackLev.path ||
	    strlen(status->vrmPath) >= sizeof s_customTrackVrm.path ||
	    !CustomTrackPolicy_NameFits(package->title, NULL) ||
	    !CustomTrackPolicy_ParseNavUuid(package->navigationUuid, uuid) ||
	    package->navigationRevision == 0)
	{
		CustomTrack_Log("[CustomTracks] REFUSED manager package: invalid or not Ready\n");
		return 0;
	}

	CustomTrack_ForgetContentMusic();
	CustomTrack_CopyField(s_customTrackLev.path, sizeof s_customTrackLev.path, status->levPath);
	CustomTrack_CopyField(s_customTrackVrm.path, sizeof s_customTrackVrm.path, status->vrmPath);
	CustomTrack_CopyField(s_customTrackConfig.raceName, sizeof s_customTrackConfig.raceName, package->title);
	memcpy(s_customTrackConfig.navTrackUuid, uuid, sizeof uuid);
	s_customTrackConfig.navRevision = package->navigationRevision;
	s_customTrackConfig.navIdentityValid = 1;

	// A path or package handoff must invalidate the descriptor memcmp cache. The
	// next ApplySeedDescriptor owns the full digest check before it can arm.
	memset(&s_descriptor, 0, sizeof s_descriptor);
	s_haveDescriptor = 0;
	CustomTrack_ResetArmedState();
	CustomTrack_Log("[CustomTracks] manager selected %s %s from \"%s\"\n",
	                package->title, package->version, status->packageRoot);
	return 1;
}

int CustomTrack_UseContentFiles(const char *levPath, const char *vrmPath, const char *raceName)
{
	if (CustomTrack_LatchHoldsPackage())
		return 0; // A prepared/active race retains its exact package until exit.
	if (!s_customTracksLoaded)
		CustomTrack_Load();
	if (levPath == NULL || vrmPath == NULL || levPath[0] == '\0' || vrmPath[0] == '\0' ||
	    strlen(levPath) >= sizeof s_customTrackLev.path || strlen(vrmPath) >= sizeof s_customTrackVrm.path ||
	    !CustomTrackPolicy_NameFits(raceName, NULL))
	{
		CustomTrack_Log("[CustomTracks] REFUSED content-plan package: paths or race name do not fit\n");
		return 0;
	}
	CustomTrack_ForgetContentMusic();
	CustomTrack_CopyField(s_customTrackLev.path, sizeof s_customTrackLev.path, levPath);
	CustomTrack_CopyField(s_customTrackVrm.path, sizeof s_customTrackVrm.path, vrmPath);
	CustomTrack_CopyField(s_customTrackConfig.raceName, sizeof s_customTrackConfig.raceName, raceName);
	// No navigation identity: recorded AI lanes are blocked for this load, so
	// no recording of another track can replay on it (AP_NavRec_BlockRecordedLanes).
	memset(s_customTrackConfig.navTrackUuid, 0, sizeof s_customTrackConfig.navTrackUuid);
	s_customTrackConfig.navRevision = 0;
	s_customTrackConfig.navIdentityValid = 0;
	memset(&s_descriptor, 0, sizeof s_descriptor);
	s_haveDescriptor = 0;
	CustomTrack_ResetArmedState();
	CustomTrack_Log("[CustomTracks] content plan selected \"%s\" from \"%s\"\n", raceName, levPath);
	return 1;
}

int CustomTrack_ReverifyArmedContent(void)
{
	if (!s_customTracksLoaded)
		CustomTrack_Load();
	if (!s_haveDescriptor || !s_customTrackConfig.contentVerified)
		return 0;
	if (s_standaloneRace.active || s_standaloneRace.pendingKind == 2)
		return s_standaloneLev.bytes != NULL && s_standaloneVrm.bytes != NULL;

	CustomTrack_VerifySource(&s_customTrackVrm, "vrm preflight");
	CustomTrack_VerifySource(&s_customTrackLev, "lev preflight");
	if (s_customTrackVrm.verdict != CTR_CT_VERDICT_OK ||
	    s_customTrackLev.verdict != CTR_CT_VERDICT_OK)
	{
		CustomTrack_Log("[CustomTracks] event-entry preflight failed; custom race disarmed\n");
		s_customTrackConfig.contentVerified = 0;
		s_customTrackConfig.raceEnabled = 0;
		s_customTrackConfig.mappedLevelID = -1;
		return 0;
	}
	return 1;
}

const char *CustomTrack_ServeFaultReason(void)
{
	return s_customTrackServeFault[0] != '\0' ? s_customTrackServeFault : NULL;
}

// For a loadable pair already in memory, check the exact bytes that will be
// retained. A caller-supplied digest or a path alone cannot arm the loader.
static void CustomTrack_VerifyBuffer(struct CustomTrackSource *source, const unsigned char *bytes, size_t size)
{
	unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
	char hex[NATIVE_SHA256_HEX_BYTES];
	NativeSha256_Buffer(bytes, size, digest);
	NativeSha256_ToHex(digest, hex);
	source->verdict = NativeSha256_HexEquals(hex, source->expectedHash) ? CTR_CT_VERDICT_OK : CTR_CT_VERDICT_HASH_MISMATCH;
	source->verifiedSize = source->verdict == CTR_CT_VERDICT_OK ? (u32)size : 0;
}

static int CustomTrack_ApplyDescriptor(const struct CustomTrackSeedDescriptor *d, const struct CustomContentOwnedPair *pair)
{
	const char *why = NULL;
	int cupID;
	int soloRace;

	if (!s_customTracksLoaded)
		CustomTrack_Load();

	if (d == NULL)
	{
		CustomTrack_ClearSeedDescriptor();
		return 0;
	}

	// Idempotent by content. This is called every frame from AP_OnFrame rather
	// than from a connect callback, because the parse has no hook of its own;
	// re-hashing a multi-MiB track 60 times a second is not an option, so an
	// unchanged descriptor must cost a memcmp and nothing else.
	if (!pair && s_haveDescriptor && memcmp(&s_descriptor, d, sizeof(s_descriptor)) == 0)
		return s_customTrackConfig.contentVerified;
	if (CustomTrack_LatchHoldsPackage())
		return 0;

	s_descriptor = *d;
	s_haveDescriptor = 1;
	CustomTrack_ResetArmedState();

	cupID = d->replacesCupLevelID - 100;

	CustomTrack_Log("[CustomTracks] seed descriptor: cup LevelID %d -> single %d-lap race on host "
                        "slot %d (boxes %s)\n",
                        d->replacesCupLevelID, d->laps, d->hostLevelID, d->boxes ? "allowed" : "denied");

	// Wire-shape validation already ran in ap_seedcfg; this is the engine's own
	// authority over what it can actually serve, and it is deliberately separate.
	// A value that is well-formed on the wire can still be one this build cannot
	// honour, and refusing here is what keeps a plausible descriptor from
	// producing a wrong-content race.
	if (!CustomTrackPolicy_LevelIDIsMappable(d->hostLevelID))
	{
		CustomTrack_Log("[CustomTracks] REFUSED: host slot %d is not an arcade slot 0..%d\n",
                                d->hostLevelID, CTR_CT_MAX_LEVELS - 1);
		return 0;
	}

	if ((d->standalone != 0 && d->standalone != 1) ||
	    (d->standalone && d->replacesCupLevelID != -1))
		return 0;
	if (!d->standalone && (cupID < 0 || cupID > 4))
	{
		CustomTrack_Log("[CustomTracks] REFUSED: cup LevelID %d is not a Gem Cup 100..104\n",
                                d->replacesCupLevelID);
		return 0;
	}

	if (d->laps < 1 || d->laps > 7)
	{
		CustomTrack_Log("[CustomTracks] REFUSED: %d laps is outside 1..7\n", d->laps);
		return 0;
	}

	soloRace = d->standalone && d->soloRace;
	if (soloRace)
	{
		// A solo race needs neither AI paths nor a full starting grid.
		CustomTrack_Log("[CustomTracks] solo event race: AI nav paths and grid spawns are not required\n");
	}
	else if (!CustomTrackPolicy_FlagsSupportRace(d->flagAiNav, d->flagSpawns,
	                                      d->standalone ? 0 : cupID, &why))
	{
		CustomTrack_Log("[CustomTracks] REFUSED: %s (ai_nav=%d spawns=%d, this cup's grid needs %d)\n",
                                why, d->flagAiNav, d->flagSpawns, CustomTrackPolicy_RequiredSpawns(cupID));
		return 0;
	}

	if (s_customTrackVrm.path[0] == '\0' || s_customTrackLev.path[0] == '\0')
	{
		// The seed names a track this client has no files for. Loud, because the
		// player CAN fix it, and total, because the alternative is racing the
		// host slot's retail track for a Gem the seed thinks is on Baby T Park.
		CustomTrack_Log("[CustomTracks] REFUSED: this seed binds a custom track, but config.ini "
                                "names no custom_track_lev/custom_track_vrm files for it\n");
		CustomTrack_Log("[CustomTracks] the cup stays vanilla; add the track files to play this seed\n");
		return 0;
	}

	// The seed is the authority on content: its digests, not config.ini's.
	CustomTrack_CopyField(s_customTrackLev.expectedHash, sizeof(s_customTrackLev.expectedHash),
	                      d->levSha256);
	CustomTrack_CopyField(s_customTrackVrm.expectedHash, sizeof(s_customTrackVrm.expectedHash),
	                      d->vrmSha256);

	s_customTrackConfig.mappedLevelID = d->hostLevelID;
	s_customTrackConfig.raceCupID = cupID;
	s_customTrackConfig.standalone = d->standalone;
	s_customTrackConfig.raceLaps = d->laps;
	s_customTrackConfig.raceBoxes = d->boxes ? 1 : 0;

	// The field follows the track. Derived once, here, so the driver count, the
	// standings layout and the harnesses all read one number instead of each
	// re-clamping the raw spawn count.
	s_customTrackConfig.raceFieldSize = soloRace ? 1 : CustomTrackPolicy_FieldSizeForSpawns(d->flagSpawns);
	s_customTrackConfig.raceEnabled = 1;

	if (!soloRace)
		CustomTrack_Log("[CustomTracks] event race grids %d karts (track reports %d spawn slots, clamped to %d..%d)\n",
		                s_customTrackConfig.raceFieldSize, d->flagSpawns, CTR_CT_FIELD_MIN, CTR_CT_FIELD_MAX);

	if (pair)
	{
		CustomTrack_VerifyBuffer(&s_customTrackVrm, pair->vrm, pair->vrmBytes);
		CustomTrack_VerifyBuffer(&s_customTrackLev, pair->lev, pair->levBytes);
	}
	else
	{
		CustomTrack_VerifySource(&s_customTrackVrm, "vrm");
		CustomTrack_VerifySource(&s_customTrackLev, "lev");
	}

	if (s_customTrackVrm.verdict != CTR_CT_VERDICT_OK || s_customTrackLev.verdict != CTR_CT_VERDICT_OK)
	{
		// Loud and total: no bytes served AND the cup stays vanilla. Serving
		// retail bytes for a race the seed thinks is the custom track is exactly
		// the silent wrong-content outcome the digests exist to prevent.
		CustomTrack_Log("[CustomTracks] DISARMED: content did not match the seed's digests "
                                "(vrm: %s, lev: %s)\n",
                                CustomTrack_VerdictText(s_customTrackVrm.verdict),
                                CustomTrack_VerdictText(s_customTrackLev.verdict));
		CustomTrack_Log("[CustomTracks] the cup stays vanilla and no custom bytes are served\n");
		s_customTrackConfig.raceEnabled = 0;
		s_customTrackConfig.mappedLevelID = -1;
		return 0;
	}

	s_customTrackConfig.contentVerified = 1;
	s_customTrackServeFault[0] = '\0';
	// A package route hands its music pin over right before arming; the
	// bundled Cortex Vortex route never does. So a pending pin means a
	// downloaded package, even one whose bytes equal a bundled pair (CV1:
	// Saphi 1.1.5 and 1.1.6 are both bundled now).
	if (s_pendingMusic.path[0] == '\0' && CustomTrack_DescriptorIsCortex())
		CustomTrack_LoadCortexMusic(s_customTrackLev.path);
	else
		CustomTrack_LoadPackageMusic();
	if (d->standalone)
		CustomTrack_Log("[CustomTracks] standalone package verified: %d laps on host slot %d; awaiting entry context\n",
		                d->laps, d->hostLevelID);
	else
		CustomTrack_Log("[CustomTracks] armed: cup %d becomes a single %d-lap race on host slot %d\n",
		                cupID, d->laps, d->hostLevelID);
	CustomTrack_Log("[CustomTracks] host slot %d serves custom bytes ONLY for that race; its retail "
                        "race pad still loads retail bytes\n",
                        d->hostLevelID);
	return 1;
}

int CustomTrack_ApplySeedDescriptor(const struct CustomTrackSeedDescriptor *d)
{
	return CustomTrack_ApplyDescriptor(d, NULL);
}

int CustomTrack_StageMeasuredRace(const struct CustomTrackSeedDescriptor *d,
                                  const struct CustomTrackRaceContext *context,
                                  struct CustomContentOwnedPair *pair)
{
	if (!d || !d->standalone || !CustomRaceContext_Valid(context) || context->retail ||
	    context->hostLevelID != d->hostLevelID || context->laps != d->laps ||
	    !NativeSha256_HexEquals(d->levSha256, context->levSha256) ||
	    !NativeSha256_HexEquals(d->vrmSha256, context->vrmSha256) ||
	    !pair || !pair->report.loadable || !pair->lev || !pair->vrm || pair->lev == pair->vrm ||
	    !pair->levBytes || pair->levBytes > CUSTOM_TRACK_RETAINED_FILE_MAX ||
	    !pair->vrmBytes || pair->vrmBytes > CUSTOM_TRACK_RETAINED_FILE_MAX ||
	    pair->report.levBytes != pair->levBytes || pair->report.vrmBytes != pair->vrmBytes ||
	    !NativeSha256_HexEquals(pair->report.levSha256, context->levSha256) ||
	    !NativeSha256_HexEquals(pair->report.vrmSha256, context->vrmSha256))
		return 0;
	// Validate the full transition before replacing the previous leg's bytes.
	struct CustomTrackRaceLatch next = s_standaloneRace;
	if (!(s_cupLegSwitch ? CustomRaceLatch_StageNext(&next, context) : CustomRaceLatch_Stage(&next, context)))
		return 0;
	if (!CustomTrack_ApplyDescriptor(d, pair)) return 0;
	s_standaloneLev.bytes = pair->lev;
	s_standaloneLev.size = (u32)pair->levBytes;
	s_standaloneVrm.bytes = pair->vrm;
	s_standaloneVrm.size = (u32)pair->vrmBytes;
	memset(pair, 0, sizeof *pair);
	s_standaloneRace = next;
	return 1;
}

const struct CustomTrackFeatureConfig *CustomTrack_Config(void)
{
	if (!s_customTracksLoaded)
		CustomTrack_Load();

	return &s_customTrackConfig;
}

int CustomTrack_StandaloneBusy(void)
{
	return s_standaloneRace.active || s_standaloneRace.pendingKind;
}

int CustomTrack_StageStandaloneRace(const struct CustomTrackRaceContext *context)
{
	if (CustomRaceContext_Valid(context) && context->retail)
	{
		if (s_standaloneRace.active || s_standaloneRace.pendingKind) return 0;
		CustomTrack_ReleaseStandaloneBytes();
		return CustomRaceLatch_Stage(&s_standaloneRace, context);
	}
	if (!CustomRaceContext_Valid(context) || !s_haveDescriptor ||
	    !s_customTrackConfig.standalone || !s_customTrackConfig.contentVerified ||
	    context->hostLevelID != s_descriptor.hostLevelID || context->laps != s_descriptor.laps ||
	    !NativeSha256_HexEquals(s_descriptor.levSha256, context->levSha256) ||
	    !NativeSha256_HexEquals(s_descriptor.vrmSha256, context->vrmSha256))
		return 0;
	if (s_standaloneRace.active || s_standaloneRace.pendingKind) return 0;
	CustomTrack_ReleaseStandaloneBytes();
	if (!CustomTrack_RetainFile(&s_customTrackLev, &s_standaloneLev) ||
	    !CustomTrack_RetainFile(&s_customTrackVrm, &s_standaloneVrm))
	{
		CustomTrack_ReleaseStandaloneBytes();
		CustomTrack_Log("[CustomTracks] standalone entry refused: unable to retain the exact verified package bytes\n");
		return 0;
	}
	return CustomRaceLatch_Stage(&s_standaloneRace, context);
}

// Content-plan cup (#133 PR 5): arm the next leg between two legs. Begin lets
// the loader take the next leg's package while the cup context is active;
// End closes that window again. Only while the current race is a cup leg.
int CustomTrack_BeginCupLegSwitch(void)
{
	s_cupLegSwitch = s_standaloneRace.active && s_standaloneRace.current.cup && !s_standaloneRace.pendingKind;
	return s_cupLegSwitch;
}
void CustomTrack_EndCupLegSwitch(void) { s_cupLegSwitch = 0; }

// Stage the next leg of the running cup: a retail leg holds no bytes; a custom
// or Cortex Vortex leg retains the exact verified bytes of its armed package.
int CustomTrack_StageCupLeg(const struct CustomTrackRaceContext *context)
{
	if (!s_cupLegSwitch || !CustomRaceContext_Valid(context) || !context->cup)
		return 0;
	if (context->retail)
	{
		CustomTrack_ReleaseStandaloneBytes();
		return CustomRaceLatch_StageNext(&s_standaloneRace, context);
	}
	if (!s_haveDescriptor || !s_customTrackConfig.standalone || !s_customTrackConfig.contentVerified ||
	    context->hostLevelID != s_descriptor.hostLevelID || context->laps != s_descriptor.laps ||
	    !NativeSha256_HexEquals(s_descriptor.levSha256, context->levSha256) ||
	    !NativeSha256_HexEquals(s_descriptor.vrmSha256, context->vrmSha256))
		return 0;
	CustomTrack_ReleaseStandaloneBytes();
	if (!CustomTrack_RetainFile(&s_customTrackLev, &s_standaloneLev) ||
	    !CustomTrack_RetainFile(&s_customTrackVrm, &s_standaloneVrm))
	{
		CustomTrack_ReleaseStandaloneBytes();
		CustomTrack_Log("[CustomTracks] cup leg refused: unable to retain the exact verified package bytes\n");
		return 0;
	}
	return CustomRaceLatch_StageNext(&s_standaloneRace, context);
}

void CustomTrack_SelectRetailRace(void) { CustomRaceLatch_Retail(&s_standaloneRace); }
void CustomTrack_OnRaceLoadRequested(int levelID)
{
#ifdef CTR_CUSTOM_PACKAGES
	// An admitted garage race keeps the pair through same-level retries.
	if (!s_bossVenueLoad.pinnedAtEntry || s_bossVenueLoad.level != levelID)
		CustomTrack_ResetBossVenueLoad();
#endif
	CustomRaceLatch_OnRequest(&s_standaloneRace, levelID);
	if (!s_standaloneRace.active) CustomTrack_ReleaseStandaloneBytes();
}

const struct CustomTrackRaceContext *CustomTrack_StandaloneContext(int levelID)
{
	return CustomRaceLatch_Intent(&s_standaloneRace, levelID) ? &s_standaloneRace.current : NULL;
}

int CustomTrack_GetStandaloneSoloSpawn(int levelID, u8 preferred, struct SpawnPosRot *out)
{
	const struct CustomTrackRaceContext *race = CustomTrack_StandaloneContext(levelID);
	const size_t offset = sizeof(u32) + offsetof(struct Level, DriverSpawn);
	const size_t gridBytes = sizeof(((struct Level *)0)->DriverSpawn);
	const unsigned char empty[sizeof *out] = {0};
	const size_t slots = gridBytes / sizeof empty;
	const unsigned char *grid, *spawn;
	if (!out || !race || race->retail || race->cup || !s_standaloneLev.bytes ||
	    s_standaloneLev.size < offset + gridBytes || preferred >= slots)
		return 0;

	// The fly-in camera adjusts heights in the live level. Read the retained
	// LEV so both initial placement and retries use the authored spawn.
	grid = s_standaloneLev.bytes + offset;
	spawn = grid + preferred * sizeof empty;
	if (memcmp(spawn, empty, sizeof empty) == 0)
	{
		for (size_t i = 0; i < slots; ++i)
		{
			const unsigned char *candidate = grid + i * sizeof empty;
			if (memcmp(candidate, empty, sizeof empty) != 0)
			{
				spawn = candidate;
				break;
			}
		}
	}
	memcpy(out, spawn, sizeof *out);
	return 1;
}

const struct CustomTrackRaceContext *CustomTrack_PreviousStandaloneContext(void)
{
	return s_standaloneRace.previousValid ? &s_standaloneRace.previous : NULL;
}

static int CustomTrack_LoadServes(const struct CustomTrackLoadContext *ctx)
{
	const struct CustomTrackRaceContext *race;
	if (!ctx) return 0;
	race = CustomTrack_StandaloneContext(ctx->levelID);
	if (race && race->retail) return 0;
	if (race)
		return s_customTrackConfig.standalone && s_customTrackConfig.contentVerified &&
		       s_standaloneLev.bytes && s_standaloneVrm.bytes &&
		       s_customTrackConfig.raceEnabled && s_customTrackConfig.mappedLevelID == race->hostLevelID &&
		       NativeSha256_HexEquals(s_descriptor.levSha256, race->levSha256) &&
		       NativeSha256_HexEquals(s_descriptor.vrmSha256, race->vrmSha256);
	return CustomTrackPolicy_ShouldServe(&s_customTrackConfig, ctx);
}

int CustomTrack_GetOverride(int subfileIndex, const struct CustomTrackLoadContext *ctx, const char **outPath, u32 *outSize)
{
	const struct CustomTrackSource *source;
	struct stat st;
	int role;

	if (!s_customTracksLoaded)
		CustomTrack_Load();

#ifdef CTR_CUSTOM_PACKAGES
	if (ctx && ctx->adventureBossActive && CustomTrackPolicy_SubfileRole(subfileIndex, ctx->levelID) != CTR_CT_ROLE_NONE)
		CustomTrack_PrepareBossVenueLoad(ctx->levelID, ctx->bossID);
	if (ctx && ctx->adventureBossActive && CustomTrack_BossVenueLoadMatches(ctx->levelID, ctx->bossID))
	{
		role = CustomTrackPolicy_SubfileRole(subfileIndex, ctx->levelID);
		if (role == CTR_CT_ROLE_NONE || !s_bossVenueLoad.lev.bytes)
			return 0;
		if (outPath) *outPath = role == CTR_CT_ROLE_LEV ? CUSTOM_TRACK_BOSS_LEV : CUSTOM_TRACK_BOSS_VRM;
		if (outSize) *outSize = role == CTR_CT_ROLE_LEV ? s_bossVenueLoad.lev.size : s_bossVenueLoad.vrm.size;
		return 1;
	}
#endif

	// A content-plan garage venue on custom bytes (#133 PR 6b): the same
	// shape as the Oxide 2 venue below, one descriptor per garage.
	if (ctx != NULL)
	{
		int garage = CustomTrack_GarageVenueServing(ctx->levelID, ctx->bossID, ctx->adventureBossActive);
		if (garage >= 0)
		{
			role = CustomTrackPolicy_SubfileRole(subfileIndex, s_garageVenue[garage].hostLevelID);
			if (role == CTR_CT_ROLE_NONE) return 0;
			source = (role == CTR_CT_ROLE_LEV) ? &s_garageVenueLev[garage] : &s_garageVenueVrm[garage];
			if (stat(source->path, &st) != 0 || (u32)st.st_size != source->verifiedSize)
			{
				s_garageVenueVerified[garage] = 0;
				CustomTrack_Log("[CustomTracks] garage %d venue REFUSED subfile %d: file changed after verification\n",
				                garage, subfileIndex);
				return 0;
			}
			CustomTrack_CopyField(s_customTrackResolved, sizeof s_customTrackResolved, source->path);
			if (outPath) *outPath = s_customTrackResolved;
			if (outSize) *outSize = source->verifiedSize;
			return 1;
		}
	}

	if (ctx != NULL && (CustomTrack_OxideFinalServing(ctx->levelID, ctx->bossID,
	                                                 ctx->adventureBossActive) ||
	                    CustomTrack_CortexTrackServing(ctx->levelID, ctx->adventureBossActive)))
	{
		role = CustomTrackPolicy_SubfileRole(subfileIndex, s_oxideFinalDescriptor.hostLevelID);
		if (role == CTR_CT_ROLE_NONE) return 0;
		source = (role == CTR_CT_ROLE_LEV) ? &s_oxideFinalLev : &s_oxideFinalVrm;
		if (stat(source->path, &st) != 0 || (u32)st.st_size != source->verifiedSize)
		{
			s_oxideFinalVerified = 0;
			CustomTrack_Log("[CortexVortex] REFUSED subfile %d: bundled file changed after verification\n", subfileIndex);
			return 0;
		}
		CustomTrack_CopyField(s_customTrackResolved, sizeof s_customTrackResolved, source->path);
		if (outPath) *outPath = s_customTrackResolved;
		if (outSize) *outSize = source->verifiedSize;
		return 1;
	}

	// Cheapest terms first: this runs on EVERY BIGFILE read in the game, and for
	// all but the event race's own two subfiles it must fall out immediately.
	if (!s_customTrackConfig.contentVerified)
		return 0;

	role = CustomTrackPolicy_SubfileRole(subfileIndex, s_customTrackConfig.mappedLevelID);
	if (role == CTR_CT_ROLE_NONE)
		return 0;

	// The index is in the mapped group, but that alone does not make this read
	// the event race's -- the host slot's own retail race reads the same eight
	// indices. Only the load context can tell them apart, and it is what keeps
	// that retail race retail.
	if (!CustomTrack_LoadServes(ctx))
		return 0;

	source = (role == CTR_CT_ROLE_LEV) ? &s_customTrackLev : &s_customTrackVrm;
	if (s_standaloneRace.active)
	{
		const struct CustomTrackRetainedFile *owned =
			(role == CTR_CT_ROLE_LEV) ? &s_standaloneLev : &s_standaloneVrm;
		if (!owned->bytes) return 0;
		if (outPath) *outPath = (role == CTR_CT_ROLE_LEV) ?
			CUSTOM_TRACK_RETAINED_LEV : CUSTOM_TRACK_RETAINED_VRM;
		if (outSize) *outSize = owned->size;
		return 1;
	}

	// The content was hashed at startup. Re-hashing on every subfile read would
	// cost a multi-MiB digest inside the load path, so the serve-time check is
	// the cheap half: the file must still be exactly the size that was verified.
	// That catches the realistic accident -- a file replaced or truncated while
	// the game is running -- without turning every level load into a hash.
	if (stat(source->path, &st) != 0 || (u32)st.st_size != source->verifiedSize)
	{
		CustomTrack_CopyField(s_customTrackServeFault, sizeof s_customTrackServeFault,
		                      "Package file changed after verification.");
		CustomTrack_Log("[CustomTracks] REFUSED subfile %d: \"%s\" changed since it was verified, "
		                        "custom race disarmed\n",
		                        subfileIndex, source->path);
		s_customTrackConfig.contentVerified = 0;
		s_customTrackConfig.raceEnabled = 0;
		s_customTrackConfig.mappedLevelID = -1;
		return 0;
	}

	CustomTrack_CopyField(s_customTrackResolved, sizeof(s_customTrackResolved), source->path);

	if (outPath)
		*outPath = s_customTrackResolved;
	if (outSize)
		*outSize = source->verifiedSize;

	CustomTrack_Log("[CustomTracks] serving subfile %d (%s) from \"%s\" (%u bytes)\n", subfileIndex,
                        (role == CTR_CT_ROLE_LEV) ? "lev" : "vrm", s_customTrackResolved,
                        (unsigned)source->verifiedSize);
	return 1;
}

int CustomTrack_ReadFile(const char *path, void *dst, u32 bufBytes, u32 fileBytes)
{
	FILE *f;
	size_t got;
	const struct CustomTrackRetainedFile *owned = NULL;

	if (path == NULL || dst == NULL)
		return 0;
	if (!strcmp(path, CUSTOM_TRACK_RETAINED_LEV) || !strcmp(path, CUSTOM_TRACK_RETAINED_VRM))
	{
		if (!s_standaloneRace.active || !s_customTrackConfig.contentVerified)
			return 0;
		owned = !strcmp(path, CUSTOM_TRACK_RETAINED_LEV) ? &s_standaloneLev : &s_standaloneVrm;
	}
#ifdef CTR_CUSTOM_PACKAGES
	else if (!strcmp(path, CUSTOM_TRACK_BOSS_LEV))
		owned = &s_bossVenueLoad.lev;
	else if (!strcmp(path, CUSTOM_TRACK_BOSS_VRM))
		owned = &s_bossVenueLoad.vrm;
#endif
	if (owned)
	{
		if (!owned->bytes || owned->size != fileBytes || bufBytes < fileBytes)
			return 0;
		memcpy(dst, owned->bytes, fileBytes);
		if (bufBytes > fileBytes) memset((char *)dst + fileBytes, 0, bufBytes - fileBytes);
		return 1;
	}

	if (fileBytes > bufBytes)
		fileBytes = bufBytes; // defensive: never write past the caller's buffer

	f = fopen(path, "rb");
	if (f == NULL)
	{
		CustomTrack_Log("[CustomTracks] ERROR: could not reopen \"%s\"\n", path);
		return 0;
	}

	got = fread(dst, 1, (size_t)fileBytes, f);
	fclose(f);

	if (got != (size_t)fileBytes)
	{
		CustomTrack_Log("[CustomTracks] ERROR: short read on \"%s\" (%u of %u bytes)\n", path, (unsigned)got,
                                (unsigned)fileBytes);
		return 0;
	}

	// Zero the sector-round padding tail, matching a BIGFILE sector read whose
	// trailing padding is not part of the subfile's payload.
	if (bufBytes > fileBytes)
		memset((char *)dst + fileBytes, 0, (size_t)(bufBytes - fileBytes));

	return 1;
}

int CustomTrack_CupRaceRedirectActive(int cupID, int isAdventureCup)
{
	return CustomTrackPolicy_ShouldRedirectCup(CustomTrack_Config(), cupID, isAdventureCup);
}

int CustomTrack_CupRaceLevelID(int cupID, int isAdventureCup)
{
	return CustomTrackPolicy_RaceLevelID(CustomTrack_Config(), cupID, isAdventureCup);
}

int CustomTrack_CupRaceLaps(int cupID, int isAdventureCup)
{
	return CustomTrackPolicy_RaceLaps(CustomTrack_Config(), cupID, isAdventureCup);
}

int CustomTrack_CupIsComplete(int cupID, int isAdventureCup, int trackIndexAfterIncrement)
{
	return CustomTrackPolicy_CupIsComplete(CustomTrack_Config(), cupID, isAdventureCup, trackIndexAfterIncrement);
}

int CustomTrack_CupLegCount(int cupID, int isAdventureCup)
{
	return CustomTrackPolicy_CupLegCount(CustomTrack_Config(), cupID, isAdventureCup);
}

const char *CustomTrack_CupDisplayName(int cupID, int isAdventureCup)
{
	return CustomTrackPolicy_CupDisplayName(CustomTrack_Config(), cupID, isAdventureCup);
}

int CustomTrack_BoxVerdict(int levelID, int adventureCupActive, int cupID)
{
	struct CustomTrackLoadContext ctx;
	if (CustomTrack_StandaloneContext(levelID)) return CTR_CT_BOX_DENY;

	ctx.levelID = levelID;
	ctx.adventureCupActive = adventureCupActive;
	ctx.cupID = cupID;

	return CustomTrackPolicy_BoxVerdict(CustomTrack_Config(), &ctx);
}

int CustomTrack_EventFieldSize(int levelID, int adventureCupActive, int cupID)
{
	struct CustomTrackLoadContext ctx;
	const struct CustomTrackRaceContext *race = CustomTrack_StandaloneContext(levelID);
	if (race && race->retail) return 8;
	if (CustomTrack_StandaloneContext(levelID))
		return s_customTrackConfig.contentVerified ? s_customTrackConfig.raceFieldSize : 0;

	ctx.levelID = levelID;
	ctx.adventureCupActive = adventureCupActive;
	ctx.cupID = cupID;

	return CustomTrackPolicy_EventFieldSize(CustomTrack_Config(), &ctx);
}

int CustomTrack_ServingLoad(int levelID, int adventureCupActive, int cupID)
{
	struct CustomTrackLoadContext ctx;

	ctx.levelID = levelID;
	ctx.adventureCupActive = adventureCupActive;
	ctx.cupID = cupID;

	CustomTrack_Config();
	return CustomTrack_LoadServes(&ctx);
}

int CustomTrack_FinishTerrain(const struct CustomTrackLoadContext *ctx)
{
	int garage;
	if (!ctx) return -1;
	CustomTrack_Config();
	/* Match GetOverride's precedence, including its separate boss venues. */
	garage = CustomTrack_GarageVenueServing(ctx->levelID, ctx->bossID, ctx->adventureBossActive);
	if (garage >= 0)
		return CustomFinish_Terrain(s_garageVenue[garage].levSha256, s_garageVenue[garage].vrmSha256);
	if (CustomTrack_OxideFinalServing(ctx->levelID, ctx->bossID, ctx->adventureBossActive) ||
	    CustomTrack_CortexTrackServing(ctx->levelID, ctx->adventureBossActive))
		return CustomFinish_Terrain(s_oxideFinalDescriptor.levSha256, s_oxideFinalDescriptor.vrmSha256);
	return CustomTrack_LoadServes(ctx) ?
	       CustomFinish_Terrain(s_descriptor.levSha256, s_descriptor.vrmSha256) : -1;
}

static struct CustomTrackResidentSource s_customTrackResident;
static unsigned int s_customTrackResidentParts;
static int s_customTrackResidentMismatch;

void CustomTrack_ClearResidentSource(void)
{
	memset(&s_customTrackResident, 0, sizeof s_customTrackResident);
	s_customTrackResidentParts = 0;
	s_customTrackResidentMismatch = 0;
}

const struct CustomTrackResidentSource *CustomTrack_ResidentSource(int levelID)
{
	return s_customTrackResident.kind && s_customTrackResident.levelID == levelID ? &s_customTrackResident : NULL;
}

int CustomTrack_ResidentSeedRace(int levelID)
{
	const struct CustomTrackResidentSource *resident = CustomTrack_ResidentSource(levelID);
	return resident && (resident->kind == CTR_RESIDENT_STANDALONE || resident->kind == CTR_RESIDENT_EVENT);
}

int CustomTrack_ResidentBlocksRecordedLanes(int levelID)
{
	const struct CustomTrackResidentSource *resident = CustomTrack_ResidentSource(levelID);
	const struct CustomTrackRaceContext *race = CustomTrack_StandaloneContext(levelID);
	return (resident && resident->kind != CTR_RESIDENT_EVENT && resident->kind != CTR_RESIDENT_STANDALONE) ||
	       (race && race->cortex);
}

int CustomTrack_ResidentGarageNavIdentity(int levelID, unsigned char uuid[CTR_CT_NAV_UUID_BYTES],
                                         unsigned int *revision)
{
	const struct CustomTrackResidentSource *resident = CustomTrack_ResidentSource(levelID);
	if (!resident || resident->kind != CTR_RESIDENT_GARAGE || CustomTrack_ResidentAssetsMixed() ||
	    !CustomTrackPolicy_ParseNavUuid(resident->packageUuid, uuid))
		return 0;
	*revision = CustomTrackPolicy_NavRevision(resident->levSha256);
	return *revision != 0;
}

int CustomTrack_ResidentAssetsMixed(void)
{
	return s_customTrackResidentMismatch ||
	       (s_customTrackResidentParts && s_customTrackResidentParts != (CTR_CT_ROLE_LEV | CTR_CT_ROLE_VRM));
}

void CustomTrack_NoteLoadedAsset(const struct CustomTrackLoadContext *ctx, int role, int seedOwned)
{
	struct CustomTrackResidentSource current;
	const struct CustomTrackRaceContext *race = CustomTrack_StandaloneContext(ctx->levelID);
	const unsigned int previousParts = s_customTrackResidentParts;
	int garage;

	s_customTrackResidentParts |= (unsigned int)role;
	// Offline loads keep their own package identity.
	if (!seedOwned)
	{
		if (s_customTrackResident.kind)
			s_customTrackResidentMismatch = 1;
		return;
	}
#ifdef CTR_CUSTOM_PACKAGES
	if (ctx->adventureBossActive && CustomTrack_BossVenueLoadMatches(ctx->levelID, ctx->bossID))
		memcpy(&current, &s_bossVenueLoad.source, sizeof current);
	else
#endif
	if ((garage = CustomTrack_GarageVenueServing(ctx->levelID, ctx->bossID, ctx->adventureBossActive)) >= 0)
		CustomTrack_DescribeGarage(&s_garageVenue[garage], &current);
	else if (CustomTrack_OxideFinalServing(ctx->levelID, ctx->bossID, ctx->adventureBossActive) ||
	         CustomTrack_CortexTrackServing(ctx->levelID, ctx->adventureBossActive))
	{
		memset(&current, 0, sizeof current);
		current.kind = ctx->adventureBossActive ? CTR_RESIDENT_OXIDE_FINAL : CTR_RESIDENT_CORTEX_PAD;
		current.levelID = ctx->levelID;
		memcpy(current.levSha256, s_oxideFinalDescriptor.levSha256, sizeof current.levSha256);
		memcpy(current.vrmSha256, s_oxideFinalDescriptor.vrmSha256, sizeof current.vrmSha256);
	}
	else if (race && !race->retail)
	{
		memset(&current, 0, sizeof current);
		current.kind = race->cortex ? CTR_RESIDENT_CORTEX_PAD : CTR_RESIDENT_STANDALONE;
		current.levelID = race->hostLevelID;
		current.roomIdentity = race->roomIdentity;
		memcpy(current.trackID, race->trackID, sizeof current.trackID);
		memcpy(current.packageRevision, race->packageRevision, sizeof current.packageRevision);
		memcpy(current.packageUuid, race->packageUuid, sizeof current.packageUuid);
		memcpy(current.levSha256, race->levSha256, sizeof current.levSha256);
		memcpy(current.vrmSha256, race->vrmSha256, sizeof current.vrmSha256);
	}
	else
	{
		if (!CustomTrack_ServingLoad(ctx->levelID, ctx->adventureCupActive, ctx->cupID))
		{
			s_customTrackResidentMismatch = 1;
			return;
		}
		memset(&current, 0, sizeof current);
		current.kind = CTR_RESIDENT_EVENT;
		current.levelID = ctx->levelID;
		if (s_customTrackConfig.navIdentityValid)
		{
			memcpy(current.legacyNavUuid, s_customTrackConfig.navTrackUuid, sizeof current.legacyNavUuid);
			current.legacyNavRevision = s_customTrackConfig.navRevision;
		}
		memcpy(current.levSha256, s_descriptor.levSha256, sizeof current.levSha256);
		memcpy(current.vrmSha256, s_descriptor.vrmSha256, sizeof current.vrmSha256);
	}
	if (previousParts && memcmp(&s_customTrackResident, &current, sizeof current) != 0)
		s_customTrackResidentMismatch = 1;
	memcpy(&s_customTrackResident, &current, sizeof current);
}

int CustomTrack_TiziMadness(const struct CustomTrackLoadContext *ctx)
{
	int garage;
	if (!ctx) return 0;
	CustomTrack_Config();
	/* Same precedence as CustomTrack_FinishTerrain and GetOverride: the pair
	   that is actually served for this load decides (A4-96). */
	garage = CustomTrack_GarageVenueServing(ctx->levelID, ctx->bossID, ctx->adventureBossActive);
	if (garage >= 0)
		return CustomTrack_IsTiziMadness(s_garageVenue[garage].levSha256, s_garageVenue[garage].vrmSha256);
	if (CustomTrack_OxideFinalServing(ctx->levelID, ctx->bossID, ctx->adventureBossActive) ||
	    CustomTrack_CortexTrackServing(ctx->levelID, ctx->adventureBossActive))
		return CustomTrack_IsTiziMadness(s_oxideFinalDescriptor.levSha256, s_oxideFinalDescriptor.vrmSha256);
	return CustomTrack_LoadServes(ctx) &&
	       CustomTrack_IsTiziMadness(s_descriptor.levSha256, s_descriptor.vrmSha256);
}

int CustomTrack_RetailPodiumLevelID(int levelID, int adventureCupActive, int cupID)
{
	struct CustomTrackLoadContext ctx;
	if (CustomTrack_StandaloneContext(levelID)) return -1;

	ctx.levelID = levelID;
	ctx.adventureCupActive = adventureCupActive;
	ctx.cupID = cupID;

	return CustomTrackPolicy_RetailPodiumLevelID(CustomTrack_Config(), &ctx);
}

int CustomTrack_NavIdentityForLoad(int levelID, int adventureCupActive, int cupID, unsigned char outUuid[CTR_CT_NAV_UUID_BYTES],
                                   unsigned int *outRevision)
{
	const struct CustomTrackFeatureConfig *cfg;
	int                                    i;

	if (outUuid == NULL || outRevision == NULL)
		return 0;

	const struct CustomTrackResidentSource *resident = CustomTrack_ResidentSource(levelID);
	if (resident && resident->kind == CTR_RESIDENT_EVENT)
	{
		if (CustomTrack_ResidentAssetsMixed() || !resident->legacyNavRevision)
			return 0;
		memcpy(outUuid, resident->legacyNavUuid, sizeof resident->legacyNavUuid);
		*outRevision = resident->legacyNavRevision;
		return 1;
	}
	if (resident && resident->kind == CTR_RESIDENT_STANDALONE)
	{
		if (CustomTrack_ResidentAssetsMixed() || !CustomTrackPolicy_ParseNavUuid(resident->packageUuid, outUuid))
			return 0;
		*outRevision = CustomTrackPolicy_NavRevision(resident->levSha256);
		return *outRevision != 0;
	}

	// The identity answers for exactly the loads the BYTES answer for. Asking
	// the same predicate here is what keeps a recording's identity and the
	// geometry it was recorded against from ever disagreeing: if this load is
	// not serving the custom track, it is a retail load and carries the retail
	// identity, whatever config.ini holds.
	if (!CustomTrack_ServingLoad(levelID, adventureCupActive, cupID))
		return 0;

	if (CustomTrack_StandaloneContext(levelID))
		return 0;

	cfg = CustomTrack_Config();
	if (!cfg->navIdentityValid)
		return 0;

	for (i = 0; i < CTR_CT_NAV_UUID_BYTES; i++)
		outUuid[i] = cfg->navTrackUuid[i];
	*outRevision = cfg->navRevision;
	return 1;
}

int CustomTrack_RaceFeatureEnabled(void)
{
	const struct CustomTrackFeatureConfig *cfg = CustomTrack_Config();

	return (cfg->raceEnabled && cfg->contentVerified) ? 1 : 0;
}

// ---------------------------------------------------------------------------
// Per-load render accounting. See native_custom_tracks.h for why the rung-1
// high-water line could not answer the question it was built for.

struct CustomTrackDiagLoad
{
	int levelID;
	int active;    // a frame has been seen for this levelID
	int frameOpen; // between BeginFrame and NoteFrameSpend, which is the only
	               // window whose drops belong to this load. Split-screen never
	               // opens it, so a 3P race cannot leave its refusals in the
	               // report of the 1P load before it.

	unsigned long capacityBytes;
	unsigned long frames;

	// The frame with the largest post-sky spend, and its breakdown.
	unsigned long worstSpend;
	unsigned long worstBeforeGeom;
	unsigned long worstAfterGeom;
	int worstPrimCount;
	int worstLeavesDrawn;

	// Events a completed frame cannot show.
	unsigned long reserveRefusals;
	unsigned long tightestReserve; // what the bucket wanted, on the closest refusal
	unsigned long tightestFree;    // what was left when it wanted it
	unsigned long renderedListFull;
	unsigned long bspRecordsDropped;
};

static struct CustomTrackDiagLoad sCustomTrackDiag;

static void CustomTrackDiag_Begin(int levelID, unsigned long capacityBytes)
{
	memset(&sCustomTrackDiag, 0, sizeof sCustomTrackDiag);
	sCustomTrackDiag.levelID = levelID;
	sCustomTrackDiag.capacityBytes = capacityBytes;
	sCustomTrackDiag.active = 1;
}

void CustomTrackDiag_FlushLevelLoad(void)
{
	struct CustomTrackDiagLoad *d = &sCustomTrackDiag;
	unsigned long freeBytes;

	if (!d->active || d->frames == 0)
	{
		d->active = 0;
		return;
	}

	freeBytes = (d->capacityBytes > d->worstSpend) ? (d->capacityBytes - d->worstSpend) : 0;

	CustomTrack_Log("[CustomTracks] level %d over %lu frames: prim arena worst frame %lu/%lu bytes "
	                "(other draws %lu, terrain +%lu, sky +%lu, %lu free, %d primitives across %d leaves); "
	                "reserve refused %lu, rendered list full %lu, bsp records dropped %lu\n",
	                d->levelID, d->frames, d->worstSpend, d->capacityBytes, d->worstBeforeGeom,
	                d->worstAfterGeom - d->worstBeforeGeom, d->worstSpend - d->worstAfterGeom, freeBytes, d->worstPrimCount,
	                d->worstLeavesDrawn, d->reserveRefusals, d->renderedListFull, d->bspRecordsDropped);

	if (d->reserveRefusals != 0)
	{
		// Loud and separate, because this is the prefix cut itself rather than a
		// figure that hints at it: the frame stopped drawing level geometry
		// partway through and told the player nothing.
		CustomTrack_Log("[CustomTracks] level %d LOST LEVEL GEOMETRY: a bucket reserve was refused %lu times across %lu "
		                "frames, closest %lu bytes wanted with %lu left, and DrawLevelOvr1P abandoned the rest of each "
		                "of those frames\n",
		                d->levelID, d->reserveRefusals, d->frames, d->tightestReserve, d->tightestFree);
	}

	if (d->renderedListFull != 0)
	{
		CustomTrack_Log("[CustomTracks] level %d rendered-quadblock list hit the end of its %lu slots %lu times; "
		                "those appends were refused rather than written past the array\n",
		                d->levelID, CTR_CT_RENDERED_QUADBLOCK_SLOTS, d->renderedListFull);
	}

	d->active = 0;
}

void CustomTrackDiag_BeginFrame(int levelID, unsigned long capacityBytes)
{
	struct CustomTrackDiagLoad *d = &sCustomTrackDiag;

	// levelID keys the load rather than the arena size rung 1 used, because two
	// different levels can share a budget and one level can be loaded twice in a
	// session -- both of which merged into a single report before. Capacity is
	// still part of the key so a same-level reload with a different arena starts
	// a fresh report.
	if (!d->active || d->levelID != levelID || d->capacityBytes != capacityBytes)
	{
		CustomTrackDiag_FlushLevelLoad();
		CustomTrackDiag_Begin(levelID, capacityBytes);
	}

	d->frames++;
	d->frameOpen = 1;
}

void CustomTrackDiag_NoteFrameSpend(unsigned long beforeGeomBytes, unsigned long afterGeomBytes, unsigned long afterSkyBytes, int primCount,
                                    int leavesDrawn)
{
	struct CustomTrackDiagLoad *d = &sCustomTrackDiag;

	d->frameOpen = 0;

	if (!d->active || afterSkyBytes <= d->worstSpend)
		return;

	d->worstSpend = afterSkyBytes;
	d->worstBeforeGeom = beforeGeomBytes;
	d->worstAfterGeom = afterGeomBytes;
	d->worstPrimCount = primCount;
	d->worstLeavesDrawn = leavesDrawn;
}

void CustomTrackDiag_NoteReserveRefused(unsigned long reserveBytes, unsigned long freeBytes)
{
	struct CustomTrackDiagLoad *d = &sCustomTrackDiag;

	if (!d->frameOpen)
		return;

	d->reserveRefusals++;

	// Keep the refusal that came closest to fitting. The smallest shortfall is
	// the one that says how much headroom this load actually needed, and it is
	// the figure a later sizing decision would be based on.
	if (d->reserveRefusals == 1 || (reserveBytes - freeBytes) < (d->tightestReserve - d->tightestFree))
	{
		d->tightestReserve = reserveBytes;
		d->tightestFree = freeBytes;
	}
}

void CustomTrackDiag_NoteRenderedListFull(void)
{
	if (sCustomTrackDiag.frameOpen)
		sCustomTrackDiag.renderedListFull++;
}

void CustomTrackDiag_NoteBspRecordDropped(void)
{
	if (sCustomTrackDiag.frameOpen)
		sCustomTrackDiag.bspRecordsDropped++;
}

#endif // CTR_CUSTOM_TRACKS
