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
#include <platform/archipelago_card.h>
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
#include <errno.h>
#include "../include/platform/native_sha256.h"
#include "../include/platform/native_nav_identity.h"

static bool s_save;
static char s_driver[AP_NAVREC_NAME_CHARS + 1]; // empty: the slot name
static bool s_unreadable; // record.ini exists but may hold a name we could not read
static const char *s_message;
static int s_level = -1;
static bool s_observed;
static int s_physics[8];

static bool HostSaveLaps(void) { return s_save; }
static short HostLapDifficulty(void) { return (short)ArchipelagoSession_Options().difficulty; }
static const char *HostLapName(void)
{
    if (*s_driver) { return s_driver; }
    static char name[AP_NAVREC_NAME_CHARS + 1];
    char slot[128] = "";
    if (AdventureSession_HasPadHost()) { ap_net_slot_name(slot, sizeof(slot)); }
    AP_NavRecFormat_SanitizeName(slot, name, sizeof(name));
    return *name ? name : "Anonymous";
}

#include <ap_navrec.c>

#define AP_LAP_SETTINGS AP_NAVREC_DIR "/record.ini"
enum { AP_LAP_LINE_BYTES = 2048 };

// Players edit nav_driver_name by hand, so accept any line ending and spacing.
// Anything other than a readable nav_record=1 leaves saving off. A file that
// cannot be read to its end gives no settings at all and is never rewritten.
static bool ReadSettings(void)
{
    bool save = false;
    *s_driver = '\0';
    errno = 0;
    FILE *file = fopen(AP_LAP_SETTINGS, "rb");
    s_unreadable = !file && errno != ENOENT;
    if (!file) { return false; }
    char buffer[AP_LAP_LINE_BYTES];
    struct NativeIniLine line;
    enum NativeIniReadResult result;
    while ((result = NativeIni_Read(file, buffer, sizeof(buffer), true, &line)) == NATIVE_INI_READ_RECORD)
    {
        if (line.type != NATIVE_INI_VALUE) { continue; }
        if (!strcmp(line.key, "nav_record")) { save = !strcmp(line.value, "1"); }
        else if (!strcmp(line.key, "nav_driver_name")) { AP_NavRecFormat_SanitizeName(line.value, s_driver, sizeof(s_driver)); }
    }
    fclose(file);
    s_unreadable = result != NATIVE_INI_READ_END;
    if (s_unreadable) { *s_driver = '\0'; }
    return save && !s_unreadable;
}

void APLaps_Init(void) { s_save = ReadSettings(); }

bool APLaps_Saving(void) { return s_save; }

static bool IsKey(const char *line, const char *key)
{
    line += strspn(line, " \t");
    const size_t length = strlen(key);
    if (strncmp(line, key, length)) { return false; }
    line += length;
    return line[strspn(line, " \t")] == '=';
}

// Replace nav_record and copy every other line as the player wrote it.
// NativeIni_Update needs a section, and this file has none.
static bool WriteSave(FILE *file, const void *value)
{
    const int save = *(const bool *)value;
    bool written = false, named = false, ok = true;
    char line[AP_LAP_LINE_BYTES];
    errno = 0;
    FILE *old = fopen(AP_LAP_SETTINGS, "rb");
    if (!old && errno != ENOENT) { return false; }
    while (ok && old && fgets(line, sizeof(line), old))
    {
        const bool ended = strchr(line, '\n') != NULL;
        if (!ended && !feof(old)) { ok = false; break; }
        if (IsKey(line, "nav_record"))
        {
            if (!written) { ok = fprintf(file, "nav_record=%d%s", save, strstr(line, "\r\n") ? "\r\n" : "\n") > 0; }
            written = true;
            continue;
        }
        named |= IsKey(line, "nav_driver_name");
        ok = fputs(line, file) >= 0 && (ended || fputc('\n', file) != EOF);
    }
    if (old)
    {
        ok = ok && !ferror(old);
        fclose(old);
    }
    if (ok && !written) { ok = fprintf(file, "nav_record=%d\n", save) > 0; }
    // Leave the empty setting where a player can fill it in.
    return ok && (named || fputs("nav_driver_name=\n", file) >= 0);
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
    ReadSettings(); // keep a name edited while the game is open
    if (s_unreadable)
    {
        // Off still works for this session. The file stays as the player left it.
        s_message = NULL;
        if (s_save) { s_save = false; APLaps_Restart(); }
        return;
    }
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
    if (s_message) { return s_message; }
    if (s_unreadable) { return "Cannot read record.ini. Saving is off."; }
    // The options screen can be visible while room details are hidden.
    if (*s_driver) { return "Using your custom driver name. Sharing is separate."; }
    return AdventureSession_HasPadHost() ? "Using your slot name. Sharing is separate." :
                                          "Saving anonymously. Sharing is separate.";
}

// The name a player could be credited with now, or "" when there is none. After
// a failed read a nickname may exist, so never fall back to the slot name.
static const char *CreditName(void)
{
    const char *name = s_unreadable ? "" : HostLapName();
    return strcmp(name, "Anonymous") ? name : "";
}

const char *APLaps_SharingValue(void)
{
    if (!apShareAI) { return "OFF"; }
    switch (AP_ContributionCredit(CreditName()))
    {
    case AP_LAP_CREDIT_ANONYMOUS: return "ANONYMOUS";
    case AP_LAP_CREDIT_OLD: return "OLD NAME";
    default: return "NAMED";
    }
}

const char *APLaps_SharingStatus(void) { return AP_ContributionLapStatus(CreditName()); }

void APLaps_ChangeSharing(void)
{
    const bool before = apShareAI;
    apShareAI = !before;
    // Hidden room details must also keep both possible credits off stream.
    AP_ContributionChange(&apShareAI, APCard_StreamMode() ? "" : CreditName());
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
