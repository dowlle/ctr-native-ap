#ifndef NATIVE_CUSTOM_PACKAGE_H
#define NATIVE_CUSTOM_PACKAGE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

#define CTR_PACKAGE_FILE_MAX 32
/* Unicode 15.0.0, NFC, 1..160 codepoints, no category-C or edge whitespace. */
int CustomPackage_ValidateTitle(const char *utf8, size_t size);
/* NFKD, then only the ASCII bytes kept (Python's
   unicodedata.normalize("NFKD", text).encode("ascii", "ignore")). Writes at
   most size - 1 bytes and a terminator; returns 0 for text that is not UTF-8. */
int CustomPackage_AsciiFold(const char *utf8, size_t length, char *out, size_t size);
struct CustomPackageFile
{
    char role[24];
    char path[241];
    char sha256[65];
    unsigned int bytes;
};
struct CustomPackageManifest
{
    char sha256[65];
    char uuid[37];
    char version[65];
    char title[641]; /* Up to 160 Unicode codepoints, four UTF-8 bytes each. */
    unsigned int count;
    struct CustomPackageFile files[CTR_PACKAGE_FILE_MAX];
};

/* Parse/normalize package metadata and compare the COMPLETE manifest pin.
   No catalogue membership or runtime certification is inferred. */
int CustomPackage_ParseManifest(const char *json, size_t size, const char *expectedSha256,
                                struct CustomPackageManifest *out, char *error, size_t errorSize);

struct CustomPackageOwned;
struct CustomContentVerification;
struct CustomPackageInput
{
    const char *role;
    const void *data;
    size_t size;
};

/* Copy the complete declared revision, hash the owned copies, then run CTR's
   structural LEV/VRM verifier on those same bytes. Input order is immaterial.
   The caller owns input memory and must keep it stable for this synchronous
   call. On success no input pointers are retained. *out must initially be NULL;
   failure never replaces an existing package. This grants no mode certification
   and does not validate supplemental file encodings or filesystem provenance. */
int CustomPackage_AcquireBuffers(const char *json, size_t size, const char *expectedSha256,
    const struct CustomPackageInput *inputs, size_t count, struct CustomPackageOwned **out,
    char *error, size_t errorSize);
/* Read manifest.json and its declared files from an absolute package directory.
   Refuse symlink/reparse components and non-regular files. A successful result
   owns the snapshot; no source path is retained for later gameplay reads.
   Windows currently requires a drive-qualified path, not UNC/device syntax. */
int CustomPackage_AcquireDirectory(const char *directory, const char *expectedSha256,
    struct CustomPackageOwned **out, char *error, size_t errorSize);
/* Retain an immutable snapshot without reopening files or copying asset bytes.
   Caller must hold a live reference throughout this call; *out must be NULL.
   Each retained handle must be freed exactly once. Different handles may be
   released concurrently, but access to the same handle requires synchronization. */
int CustomPackage_Retain(struct CustomPackageOwned *package, struct CustomPackageOwned **out);
/* Bytes owned by this snapshot: descriptor/report plus all file buffers.
   Excludes allocator overhead and caller/engine allocations; NULL returns zero. */
size_t CustomPackage_SnapshotBytes(const struct CustomPackageOwned *package);
/* Read geometry-bound authored standalone laps from pinned race_settings.
   Returns zero laps on refusal; no retail/catalogue/default substitution. */
int CustomPackage_GetRaceLaps(const struct CustomPackageOwned *package, unsigned int *laps,
    char *error, size_t errorSize);
void CustomPackage_Free(struct CustomPackageOwned **package);
int CustomPackage_GetManifest(const struct CustomPackageOwned *package, struct CustomPackageManifest *out);
int CustomPackage_GetPairReport(const struct CustomPackageOwned *package, struct CustomContentVerification *out);
/* Borrow verified audio for the lifetime of the snapshot. A manifest SCA
   takes precedence over music restored locally for this exact manifest pin. */
int CustomPackage_GetAudio(const struct CustomPackageOwned *package, const void **data, size_t *size);
int CustomPackage_InstallMusic(const char *directory, const char *pin, const void *data,
    size_t size, const char *sha256, int mediaID, const char *previousSha256);
/* 0 needs a download, 1 already matches, 2 refreshed the local source record.
   A stale digest is returned for a compare-and-replace after the download. */
int CustomPackage_ReconcileMusic(const char *directory, const char *pin, size_t size,
    const char *sha256, int mediaID, char previousSha256[65]);
struct CustomPackageRelicTargets
{
    unsigned int laps;
    int ticks[3]; /* Sapphire, gold, platinum; exactly 960 ticks per second. */
};
/* Interpret the pinned relic_targets sidecar from owned bytes. Bind its LEV
   and VRM hashes to this revision; never fall back to a retail target table.
   Schema validity is not author authentication or runtime certification.
   On refusal out is zeroed; missing/unknown sidecars fail explicitly. */
int CustomPackage_GetRelicTargets(const struct CustomPackageOwned *package,
    struct CustomPackageRelicTargets *out, char *error, size_t errorSize);
/* A bounded copy, never a borrowed mutable pointer. On refusal the destination
   is unchanged. Optional written reports the exact file size on success only. */
int CustomPackage_CopyFile(const struct CustomPackageOwned *package, const char *role,
                          void *destination, size_t capacity, size_t *written);
int CustomPackage_CopyManifestJSON(const struct CustomPackageOwned *package, void *destination,
                                  size_t capacity, size_t *written);
/* Install only an already acquired revision into an existing absolute store.
   Returns 1 for a newly published revision, 2 for a reverified existing revision,
   0 for failure. Never overwrites a revision. Failed .pending-* directories are
   retained, never treated as installed, and can be reviewed/cleaned separately. */
int CustomPackage_Install(const struct CustomPackageOwned *package, const char *store,
                          char *error, size_t errorSize);
/* Publish an already verified snapshot in the managed assets store, creating
   only its tracks/packages parents with the same directory safety checks. */
int CustomPackage_InstallAssets(const struct CustomPackageOwned *package, const char *assets,
                                char *error, size_t errorSize);
/* Explicit local import: ASSETS/tracks/inbox/PIN -> ASSETS/tracks/packages/PIN.
   No download or update inference. Source is verified before store creation. */
int CustomPackage_InstallInbox(const char *assets, const char *pin, char *error, size_t errorSize);
/* Main-thread job API. One install at a time; no game/UI pointers enter worker.
   Poll returns -1 idle, 0 running, 1 completed; result uses Install's 0/1/2. */
int CustomPackage_StartInboxInstall(const char *assets, const char *pin);
int CustomPackage_PollInboxInstall(int *result, char pin[65], char *error, size_t errorSize);

/* Verified local metadata for UI grouping/admission hints, never Ready evidence. */
struct CustomPackageLocalInfo
{
    char uuid[37], author[129];
    int trackID, levID, vrmID;
    int scaID; /* Saphi media id of the pinned .sca, zero when the package has none. */
    /* Track author permission check (A4-74): the Saphi author id and the
       registry track key recorded at install, zero / "" for packages
       installed before 0.3.0-alpha4 (matched by their Saphi track id).
       permissionTrackID is that Saphi track id: trackID for a catalogue
       install, the recorded saphi_track_id for a Current Seed install (whose
       trackID stays zero, so it is not offered catalogue updates). */
    int authorID, permissionTrackID;
    char trackKey[65];
    int arcade; /* Owned structural prerequisites and supported lap storage. */
    int timeTrial; /* Lap checkpoint graph and supported lap storage (one kart). */
    unsigned int laps; /* Laps the package races, 0 when its race settings are invalid. */
    int hasRaceSettings; /* A verified race-settings sidecar supplies the lap count. */
    char arcadeReason[48], timeTrialReason[48]; /* Short menu text; "" when allowed. */
    char levSha256[65], vrmSha256[65]; /* With uuid and laps: the Time Trial records key. */
    unsigned long levBytes, vrmBytes;
    /* Capability flags measured on the installed bytes (xdelta importer design,
       2026-10-15). relic: time crates, a pinned relic_targets sidecar and not
       excluded by the pack descriptor. ctrChallenge: exactly one C, one T and
       one R, not excluded. Reasons are short menu text, "" when allowed. */
    int relic, ctrChallenge;
    int relicTicks[3]; /* Verified package targets, zero when Relic is unavailable. */
    int reviewedRaceData; /* Install used exact registry race settings or targets. */
    long long installedOrder; /* Manifest modification time, for equivalent Library copies. */
    char relicReason[48], ctrChallengeReason[48];
    /* Provenance of an imported package (metadata/xdelta-source.json). */
    int xdelta, bigfileIndex;
    int saphi; /* Verified source metadata identifies Project Saphi. */
    char patchSha256[65];
    char sourceUrl[129]; /* Public xdelta source page, when the descriptor names one. */
};
struct CustomPackageStoreEntry
{
    char pin[65];
    int verified;
    struct CustomPackageManifest manifest; /* Zero on refusal, not guessed from directory name. */
    char displayTitle[641]; /* Optional corrected label, outside the pinned manifest. */
    char error[257];
    struct CustomPackageLocalInfo local;
};
typedef void (*CustomPackageStoreVisitor)(const struct CustomPackageStoreEntry *entry, void *context);
/* Read the author and provenance from an already verified snapshot. */
void CustomPackage_TrackCreditInfo(struct CustomPackageOwned *package, struct CustomPackageLocalInfo *out);
void CustomPackage_TrackCredit(const struct CustomPackageLocalInfo *local, const char *fallbackAuthor,
                               char *out, size_t size);
/* Sorted, bounded read-only discovery of exact lowercase hash names. Staging
   and unrelated names are ignored. Each revision is fully re-acquired; damaged
   entries remain visible with a reason. Copy callback data before returning.
   Discard accumulated rows if the overall scan fails. No mode certification. */
int CustomPackage_ScanStore(const char *store, CustomPackageStoreVisitor visitor, void *context,
                           char *error, size_t errorSize);
/* CustomPackage_ScanStore restricted to the revisions `want` accepts. `want`
   sees each revision's pin and its manifest, read alone and checked against
   the pin (NULL when it cannot be read or does not match); no payload is read
   or hashed for a revision it refuses. Accepted revisions are fully
   re-acquired and visited exactly as ScanStore visits them. `want` runs before
   every revision, so it can stop the walk once it has what it needs. */
typedef int (*CustomPackageStoreFilter)(const char *pin, const struct CustomPackageManifest *manifest, void *context);
int CustomPackage_ScanStoreMatching(const char *store, CustomPackageStoreFilter want,
                                    CustomPackageStoreVisitor visitor, void *context,
                                    char *error, size_t errorSize);
/* Resolve one verified installed revision by its exact seed pins. Both paths
   always come from the same acquired package; the caller rechecks them when
   arming the race. Returns 1 when found, 0 when absent or on scan failure. */
int CustomPackage_FindPinnedFiles(const char *assets, const char *revision, const char *uuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *levPath, size_t levCapacity, char *vrmPath, size_t vrmCapacity);
/* Prefer the seed UUID, then accept another manifest with the exact pair. */
int CustomPackage_FindPinnedFilesWithIdentity(const char *assets, const char *revision, const char *preferredUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *levPath, size_t levCapacity, char *vrmPath, size_t vrmCapacity, char outUuid[37]);
/* One preflight's candidates only. Queue copies the candidate pin, never
   retaining game pointers. Verify joins the optional worker before returning
   the count of verified pairs. Find consumes each result once. Missing or
   failed jobs use serial acquisition. Free before leaving the preflight. */
struct CustomPackageIndex;
struct CustomPackageIndex *CustomPackage_IndexStore(const char *assets);
void CustomPackage_FreeIndex(struct CustomPackageIndex *index);
int CustomPackage_QueuePair(struct CustomPackageIndex *index, const char *revision, const char *preferredUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes);
int CustomPackage_VerifyQueued(struct CustomPackageIndex *index);
/* Alternative for room joins. A successful start gives the worker exclusive
   access until Poll returns 1 (usable) or -1 (discard). Poll 0 means running.
   Cancel is nonblocking. Keep polling cancelled jobs before FreeIndex except
   during shutdown, when FreeIndex may wait for a read already in progress. */
int CustomPackage_StartQueued(struct CustomPackageIndex *index);
void CustomPackage_CancelQueued(struct CustomPackageIndex *index);
int CustomPackage_PollQueued(struct CustomPackageIndex *index, const char *assets);
/* A null index uses the normal single-lookup path and leaves the report empty. */
int CustomPackage_FindIndexedFiles(struct CustomPackageIndex *index, const char *assets,
    const char *revision, const char *preferredUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *levPath, size_t levCapacity, char *vrmPath, size_t vrmCapacity, char outUuid[37],
    struct CustomContentVerification *report);
/* Resolve a verified matching pair's SCA path, SHA-256 and size. Embedded
   music wins over restored audio. Within either tier, favor uuid when
   supplied. Require it when exactUuid is set. Returns 0 when none match. */
int CustomPackage_FindPinnedMusic(const char *assets, const char *revision, const char *uuid, int exactUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *scaPath, size_t scaCapacity, char scaSha256[65], unsigned long *scaBytes);
/* Same lookup, with a static diagnostic when a matching audio candidate is refused. */
int CustomPackage_FindPinnedMusicWithStatus(const char *assets, const char *revision, const char *uuid, int exactUuid,
    const char *levSha256, unsigned long levBytes, const char *vrmSha256, unsigned long vrmBytes,
    char *scaPath, size_t scaCapacity, char scaSha256[65], unsigned long *scaBytes, const char **refusal);
/* A descriptor derived from one verified store revision. Return 1 for a
   complete descriptor, 2 when author laps must be picked, or 0 with a reason.
   `key` is the seed key when known; otherwise source metadata or the title
   supplies it. Facts and pins are always measured from the owned snapshot. */
int CustomPackage_StoreDescriptor(const char *assets, const char *pin, const char *key,
    char *contentId, size_t contentIdSize, char *revision, size_t revisionSize,
    char *json, size_t jsonSize, char *error, size_t errorSize);
struct CustomTrackLibrary;
int CustomPackage_StartStoreScan(const char *store);
/* -1 idle, 0 running, 1 applied, -2 failed (old library retained). */
int CustomPackage_PollStoreScan(struct CustomTrackLibrary *library, char *error, size_t errorSize);

#ifdef __cplusplus
}
#endif
#endif
