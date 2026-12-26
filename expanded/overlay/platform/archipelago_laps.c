// Expanded owns race lifetime and track selection. Use the same NAV2/NAV3
// sampler, clean-lap policy, serializer and sharing queue as the native client.
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#else
// Let Win32 declare RECT and EnterCriticalSection before the PSX macros.
#include <platform/native_win32.h>
#endif
#include <common.h>
#include <platform/archipelago_laps.h>
#include <platform/native_ini.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <game/adventure-rules/ArchipelagoSession.h>
#include <game/adventure-rules/ArchipelagoKart.h>
#include <game/adventure-rules/ArchipelagoVenue.h>
#include <game/adventure-rules/AdventureSession.h>
#include <ap_lap_upload.h>
#include <ap_net.h>
#include <ap_expanded_venue.h>
#include <ap_navrec_format.h>
#include "../include/platform/native_sha256.h"
#include "../include/platform/native_nav_identity.h"

static bool s_save;
static const char *s_message;
static int s_level = -1;
static bool s_observed;
static int s_physics[8];

static bool HostSaveLaps(void) { return s_save; }
static short HostLapDifficulty(void) { return (short)ArchipelagoSession_Options().difficulty; }
static const char *HostLapName(void)
{
    static char name[AP_NAVREC_NAME_CHARS + 1];
    char slot[128] = "";
    if (AdventureSession_HasPadHost()) { ap_net_slot_name(slot, sizeof(slot)); }
    AP_NavRecFormat_SanitizeName(slot, name, sizeof(name));
    return *name ? name : "Anonymous";
}

#include <ap_navrec.c>

#define AP_LAP_SETTINGS AP_NAVREC_DIR "/record.ini"

void APLaps_Init(void)
{
    FILE *file = fopen(AP_LAP_SETTINGS, "rb");
    char line[32];
    s_save = file && fgets(line, sizeof(line), file) && !strcmp(line, "nav_record=1\n");
    if (file) { fclose(file); }
}

bool APLaps_Saving(void) { return s_save; }

static bool WriteSave(FILE *file, const void *value)
{
    return fprintf(file, "nav_record=%d\n", *(const bool *)value) > 0;
}

void APLaps_Restart(void)
{
    s_level = -1;
    s_observed = false;
    AP_NavRec_ResetCapture();
}

void APLaps_ToggleSave(void)
{
    const bool next = !s_save;
    if (!AP_NavRec_MakeDir(AP_NAVREC_DIR) || !NativeIni_Save(AP_LAP_SETTINGS, WriteSave, &next))
    {
        s_message = "Cannot save the recording setting.";
        return;
    }
    s_message = NULL;
    s_save = next;
    APLaps_Restart();
}

const char *APLaps_Status(void)
{
    return s_message ? s_message : "Local files include your slot name. Sharing is separate.";
}

void APLaps_ChangeSharing(void)
{
    const bool before = apShareAI;
    apShareAI = !before;
    const char *name = HostLapName();
    AP_ContributionChange(&apShareAI, strcmp(name, "Anonymous") ? name : "");
    // Changing consent cannot publish an earlier lap or a partial one.
    if (before != apShareAI) { APLaps_Restart(); }
}

// Observe the exact bytes Expanded admitted, before relocation. Offline
// Time Trial uses the same two digest prefixes as the Solo library.
static struct
{
    int level;
    bool vrm, ready;
    unsigned char uuid[AP_NAVREC_TRACK_UUID_BYTES];
    unsigned revision;
} s_files;

void APLaps_LeaveTrack(void)
{
    APLaps_Restart();
    memset(&s_files, 0, sizeof(s_files));
    AP_NavRec_ClearActiveCustomTrack();
}

void APLaps_TrackFile(int level, bool vram, const void *bytes, size_t size)
{
    APLaps_Restart();
    if (vram)
    {
        memset(&s_files, 0, sizeof(s_files));
        s_files.level = level;
    }
    if (!AP_NavRecWanted() || AdventureSession_HasPadHost()) { return; }
    unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
    NativeSha256_Buffer(bytes, size, digest);
    const size_t half = sizeof(s_files.uuid) / 2;
    if (vram)
    {
        memcpy(s_files.uuid + half, digest, half);
        s_files.vrm = true;
    }
    else if (s_files.vrm && level == s_files.level)
    {
        char hex[NATIVE_SHA256_HEX_BYTES];
        NativeSha256_ToHex(digest, hex);
        memcpy(s_files.uuid, digest, half);
        s_files.revision = CustomTrackPolicy_NavRevision(hex);
        s_files.ready = true;
        s_files.vrm = false;
    }
}

static void SelectTrack(int level)
{
    if (level < NATIVE_TRACK_CUSTOM_ID_BASE)
    {
        AP_NavRec_ClearActiveCustomTrack();
        return;
    }
    AP_NavRec_BlockRecordedLanes();
    if (!AdventureSession_HasPadHost())
    {
        if (s_files.ready && s_files.level == level)
        {
            AP_NavRec_SetActiveCustomTrack(s_files.uuid, s_files.revision);
        }
        return;
    }
    // Room packages have an explicit UUID. The active mode's LEV fixes
    // the revision, including a separate Relic pair. Never guess from a title.
    for (int source = 0; source < AP_XVENUE_CORTEX; ++source)
    {
        if (ArchipelagoVenue_Level(source) != level) { continue; }
        const ctr_content_package *pkg = ap_content_plan_package(source / 2);
        ap_xvenue_pin pin;
        unsigned char uuid[AP_NAVREC_TRACK_UUID_BYTES];
        if (pkg && CustomTrackPolicy_ParseNavUuid(pkg->uuid, uuid) && ap_xvenue_pin_of(source, &pin))
        {
            const unsigned revision = CustomTrackPolicy_NavRevision(pin.lev_sha256);
            if (revision) { AP_NavRec_SetActiveCustomTrack(uuid, revision); }
        }
        return;
    }
}

void APLaps_Frame(struct GameTracker *game)
{
    if (!AP_NavRecWanted())
    {
        if (s_navrecArmed) { AP_NavRec_Tick(NULL); }
        return;
    }
    if (!game || !sdata || sdata->Loading.stage != LOAD_IDLE || game->boolDemoMode || game->numPlyrCurrGame != 1 ||
        (game->levelID >= NATIVE_TRACK_CUSTOM_ID_BASE && !(game->gameMode1 & TIME_TRIAL) && !AdventureSession_HasPadHost()) ||
        (game->gameMode1 & (GAME_MODE_MENU_OR_CUTSCENE_MASK | ADVENTURE_ARENA | LOADING | BATTLE_MODE | CRYSTAL_CHALLENGE)) ||
        ((unsigned)game->levelID >= 18u && game->levelID < NATIVE_TRACK_CUSTOM_ID_BASE))
    {
        if (s_level != -1) { APLaps_Restart(); }
        return;
    }
    if ((game->gameMode1 & PAUSE_ALL) && !(game->gameMode1 & END_OF_RACE)) { return; }
    if (s_level != game->levelID)
    {
        s_level = game->levelID;
        AP_NavRec_ResetCapture();
        SelectTrack(s_level);
        // Same-level retries need the same stale-pointer barrier as a load.
        s_navrecLevelID = -1;
    }
    // A lap can be driven with any upgrade level, but never mix two
    // different physics settings in one racing line.
    const struct Driver *d = game->drivers[0];
    if (d && AdventureSession_HasPadHost())
    {
        const int current[] = {d->const_Speed_ClassStat, d->const_AccelSpeed_ClassStat,
            d->const_Accel_ClassStat, d->const_TurnRate, d->const_DriftTurnBase,
            d->const_TurnInputDelay, ArchipelagoKart_Boost(0), ArchipelagoKart_SlideTurbo(0)};
        if (s_observed && memcmp(current, s_physics, sizeof(current))) { AP_NavRec_NotePhysicsEffect(); }
        memcpy(s_physics, current, sizeof(current));
        s_observed = true;
    }
    AP_NavRec_Tick(game);
}

void APLaps_Item(struct Driver *driver, int weapon) { AP_NavRec_NoteItemFire(driver, weapon); }
