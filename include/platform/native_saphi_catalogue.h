#ifndef NATIVE_SAPHI_CATALOGUE_H
#define NATIVE_SAPHI_CATALOGUE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Source identity before acquisition. A Saphi media pair is not a package
   pin or a Ready verdict; the downloaded, verified snapshot produces those. */
struct CustomSaphiMedia
{
    int id;
    unsigned int bytes;
    uint32_t crc32;
    char path[241];
    char sha256[65]; /* v3 supplies this for hosted files; v2 uses CRC32. */
};
struct CustomSaphiRevision
{
    int trackID;
    char title[641], author[81], version[65];
    struct CustomSaphiMedia lev, vrm;
    /* The track's audio (.sca), versioned apart from LEV and VRM. Set only on
       current revisions, and only when Saphi lists exactly one current .sca
       with a download; id zero otherwise. Optional: never disables a row. */
    struct CustomSaphiMedia sca;
    /* A historical pair can be repaired only with an exact-version SCA. */
    struct CustomSaphiMedia historicalSca;
    unsigned int modeTags;
    int current;
    int sourceLaps; /* Track-level source metadata, zero if unspecified. */
    int relicTicks[3]; /* Source or reviewed targets for these files, in medal order. */
    int reviewedRaceData;
    char disabledReason[129]; /* Ambiguous/missing pair remains visible. */
    /* Track author permission check (A4-74). authorID is Saphi's author_id,
       zero when absent or unreadable. saphiPermission is Saphi's own
       permission value for this revision as CustomSaphi_Permission reads it:
       CUSTOM_SAPHI_PERMISSION_*, from the track's `permissions` object
       (public_non_profit; A4-79). creditRequired is the author's credit
       setting, CUSTOM_SAPHI_CREDIT_*, unknown until the author specified. */
    int authorID;
    int saphiPermission;
    int creditRequired;
};
/* Same values as AP_TRACK_PERMISSION_* (ap/ap_track_consent.h). */
enum
{
    CUSTOM_SAPHI_PERMISSION_UNKNOWN = 0,
    CUSTOM_SAPHI_PERMISSION_ALLOW = 1,
    CUSTOM_SAPHI_PERMISSION_DENY = 2
};
/* The author's credit setting (A4-79); unknown until the author specified. */
enum
{
    CUSTOM_SAPHI_CREDIT_UNKNOWN = 0,
    CUSTOM_SAPHI_CREDIT_REQUIRED = 1,
    CUSTOM_SAPHI_CREDIT_NOT_REQUIRED = 2
};
struct CustomSaphiCatalogue;
/* Parse a complete, bounded response transactionally. No downloads/writes.
   Exactly one LEV and VRM must match both version and mode signature. */
int CustomSaphi_ParseCatalogue(const char *json, size_t size,
    struct CustomSaphiCatalogue **out, char *error, size_t errorSize);
size_t CustomSaphi_Count(const struct CustomSaphiCatalogue *catalogue);
const struct CustomSaphiRevision *CustomSaphi_Row(const struct CustomSaphiCatalogue *catalogue, size_t index);
void CustomSaphi_SetReviewedRace(struct CustomSaphiCatalogue *catalogue, size_t index, int laps, const int ticks[3],
    const char levSha256[65], const char vrmSha256[65]);
void CustomSaphi_Free(struct CustomSaphiCatalogue **catalogue);
/* Main-thread network job. Poll: 0 running, 1 transfers completed catalogue,
   -1 idle, -2 failed. On failure the caller's prior catalogue is untouched. */
int CustomSaphi_StartRefresh(const char *assets);
int CustomSaphi_PollRefresh(struct CustomSaphiCatalogue **out, char *error, size_t errorSize);
/* Check installed packages against a fresh catalogue on a worker. Poll
   returns -1 idle, 0 running, or 1 with the number of successful repairs. */
int CustomSaphi_StartMusicRepair(const struct CustomSaphiCatalogue *catalogue, const char *assets);
int CustomSaphi_PollMusicRepair(int *available);
/* Returns the catalogue row with the exact MR2 Relic files, if available. */
const struct CustomSaphiRevision *CustomSaphi_FindRelicCompanion(const struct CustomSaphiCatalogue *catalogue,
    const struct CustomSaphiRevision *race);
/* Downloads the copied source revision. To repair only a companion, pass the
   pin of the race package already verified by the Library. */
int CustomSaphi_StartInstall(const struct CustomSaphiRevision *revision, const struct CustomSaphiRevision *companion,
    const char *assets, const char *installedRacePin);
int CustomSaphi_PollInstall(char pin[65], char *error, size_t errorSize);
#ifdef __cplusplus
}
#include <nlohmann/json_fwd.hpp>
CustomSaphiMedia CustomSaphi_SelectMusic(const nlohmann::json &downloads, int trackID, int apiVersion,
                                        const char *exactVersion = nullptr);
#endif
#endif
