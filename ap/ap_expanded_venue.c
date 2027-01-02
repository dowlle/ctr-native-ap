// The custom tracks of a room on an Expanded host. See ap_expanded_venue.h.
#ifdef CTR_AP
#include "ap_expanded_venue.h"
#include "ap_box_spot_logic.h"
#include "ap_cup_box_policy.h"
#include "ap_content_capability.h"
#include "ap_box_seat_logic.h"
#include "ap_content_modes.h"
#include "ap_fallback_music.h"
#include "ap_placed_letters.h"
#include "ap_seedcfg.h"
#include "../include/platform/native_sha256.h"
#include <stdio.h>
#include <string.h>

static int ap_xvenue_no(char *why, size_t size, const char *reason)
{
    if (why && size) snprintf(why, size, "%s", reason);
    return 0;
}

// The parser binds each permanent number to its track's exact location and
// to the room's checked + missing set.
static int ap_xvenue_box_pad(const ctr_content_pad *pad, char *why, size_t size)
{
    if (!pad->box_count) return 1;
    if (!pad->occupied || pad->cup || pad->crystal ||
        pad->retail_id >= AP_BOX_SPOT_RETAIL_TRACKS || pad->mode_count < 1 ||
        AP_HubKeysForPad(pad->physical) < 0)
        return ap_xvenue_no(why, size, "AP boxes need a pad with its own race in this demo.");
    if (!pad->box_spots) {
        // Boxes that replace weapon crates: a custom track, numbered from 1.
        if (pad->retail_id >= 0 || pad->cortex || pad->package_index < 0 || pad->box_crates <= 0 || pad->box_count > AP_BOX_SEAT_MAX)
            return ap_xvenue_no(why, size, "AP boxes need authored spots or weapon crates.");
    } else if (!AP_BoxSpot_PickShapeCount(pad->box_count, pad->box_number, pad->box_count, AP_BOX_SPOT_MAX_NUMBER))
        return ap_xvenue_no(why, size, "Invalid AP box spot numbers.");
    for (int i = 0; i < pad->box_count; ++i)
        if (pad->box_locations[i] <= 0)
            return ap_xvenue_no(why, size, "Missing AP box location.");
    return 1;
}

int ap_xvenue_boxes_supported(char *why, size_t size)
{
    if (!ap_content_plan_active()) return ap_xvenue_no(why, size, "Missing AP box plan.");
    for (int id = 0; id <= AP_HUB_CUP_PAD_LAST; ++id) {
        const ctr_content_pad *pad = ap_content_plan_pad(id);
        if (pad && pad->box_count && !ap_xvenue_box_pad(pad, why, size)) return 0;
    }
    return 1;
}

static int ap_xvenue_package_source(int cortex, int package, int relic)
{
    const ctr_content_package *pkg;
    if (cortex) return relic ? AP_XVENUE_CORTEX_RELIC : AP_XVENUE_CORTEX;
    pkg = package >= 0 ? ap_content_plan_package(package) : NULL;
    return pkg ? ap_xvenue_source(package, relic && pkg->has_relic_files) : -1;
}

int ap_xvenue_pad_source(const ctr_content_pad *pad, int mode)
{
    if (!pad || !pad->occupied || pad->cup || pad->crystal || pad->retail_id >= 0) return -1;
    return ap_xvenue_package_source(pad->cortex, pad->package_index, mode == AP_CONTENT_MODE_RELIC);
}

int ap_xvenue_leg_source(const ctr_content_leg *leg)
{
    return !leg || leg->retail_id >= 0 ? -1 : ap_xvenue_package_source(leg->cortex, leg->package_index, 0);
}

int ap_xvenue_garage_source(int garage)
{
    const ctr_content_bosses *b = ap_content_plan_bosses();
    if (garage < 0 || garage >= 4 || !b || !b->present || b->cup[garage]) return -1;
    return ap_xvenue_package_source(b->venue_cortex[garage], b->venue_package[garage], 0);
}

int ap_xvenue_first_source(void)
{
    const ctr_content_bosses *b = ap_content_plan_bosses();
    return b && b->present && b->oxide_goal != 3 ? ap_xvenue_package_source(b->first.cortex, b->first.package, 0) : -1;
}

int ap_xvenue_final_source(int leg)
{
    const ctr_content_bosses *b = ap_content_plan_bosses();
    return b && b->present && b->oxide_goal != 3 && leg >= 0 && leg < b->final.leg_count
               ? ap_xvenue_package_source(b->final.legs[leg].cortex, b->final.legs[leg].package, 0) : -1;
}

unsigned ap_xvenue_uses(int source)
{
    unsigned uses = 0;
    int id, i;
    if (source < 0 || source >= AP_XVENUE_SOURCES || !ap_content_plan_active()) return 0;
    // Garage cups are pads too, so this covers every leg in the plan.
    for (id = 0; id < AP_CONTENT_GARAGE_CUP_PAD + 4; ++id) {
        const ctr_content_pad *pad = ap_content_plan_pad(id);
        if (!pad || !pad->occupied) continue;
        for (i = 0; pad->cup && i < AP_CONTENT_CUP_LEGS; ++i)
            if (ap_xvenue_leg_source(&pad->legs[i]) == source) uses |= AP_XVENUE_RACE;
        for (i = 0; !pad->cup && i < pad->mode_count; ++i)
            if (ap_xvenue_pad_source(pad, pad->modes[i]) == source)
                uses |= pad->modes[i] == AP_CONTENT_MODE_RELIC ? AP_XVENUE_RELIC
                        : pad->modes[i] == AP_CONTENT_MODE_CTR && !pad->placed_letters ? AP_XVENUE_RACE | AP_XVENUE_LETTERS : AP_XVENUE_RACE;
    }
    // A Relic Race on separate files stands its boxes where the main files have crates.
    for (id = 0; !(source % 2) && source < AP_XVENUE_CORTEX && id < AP_CONTENT_GARAGE_CUP_PAD; ++id) {
        const ctr_content_pad *pad = ap_content_plan_pad(id);
        const int relic = ap_xvenue_pad_source(pad, AP_CONTENT_MODE_RELIC);
        if (relic != source + 1 || pad->box_spots || !pad->box_count) continue;
        for (i = 0; i < pad->mode_count; ++i) if (pad->modes[i] == AP_CONTENT_MODE_RELIC) uses |= AP_XVENUE_SEATS;
    }
    for (i = 0; i < 4; ++i) if (ap_xvenue_garage_source(i) == source) uses |= AP_XVENUE_RACE;
    if (ap_xvenue_first_source() == source) uses |= AP_XVENUE_RACE;
    for (i = 0; i < AP_CONTENT_FINAL_LEGS; ++i) if (ap_xvenue_final_source(i) == source) uses |= AP_XVENUE_RACE;
    return uses;
}

unsigned ap_xvenue_file_uses(int source)
{
    const unsigned uses = ap_xvenue_uses(source);
    const ctr_content_package *pkg = source >= 0 && source < AP_XVENUE_CORTEX ? ap_content_plan_package(source / 2) : NULL;
    return pkg && pkg->fill_crate_count && !(source % 2) ? uses & ~(unsigned)AP_XVENUE_RELIC : uses;
}

static int ap_xvenue_package_supported(const ctr_content_package *pkg, unsigned main, unsigned relic, char *why, size_t size)
{
    if (main & AP_XVENUE_RACE && !(pkg->capabilities & AP_CONTENT_CAP_ARCADE))
        return ap_xvenue_no(why, size, "has no computer racers");
    if (main & AP_XVENUE_LETTERS && !(pkg->capabilities & AP_CONTENT_CAP_CTR_TOKENS))
        return ap_xvenue_no(why, size, "has no CTR letters");
    if ((main | relic) & AP_XVENUE_RELIC && (!(pkg->capabilities & AP_CONTENT_CAP_RELIC) || !pkg->has_relic_targets))
        return ap_xvenue_no(why, size, "has no Relic Race");
    if (!pkg->lev_bytes || !pkg->vrm_bytes || strlen(pkg->lev_sha256) != 64 || strlen(pkg->vrm_sha256) != 64 ||
        (relic && (!pkg->relic_lev_bytes || !pkg->relic_vrm_bytes || strlen(pkg->relic_lev_sha256) != 64 ||
                   strlen(pkg->relic_vrm_sha256) != 64)))
        return ap_xvenue_no(why, size, "has no exact file pins");
    return 1;
}

int ap_xvenue_plan_supported(char *why, size_t size)
{
    int id, i;
    if (!ap_content_plan_active() || !ap_content_plan_room_identity() || !ap_content_plan_epoch())
        return ap_xvenue_no(why, size, "no bound room");
    for (i = 0; ap_content_plan_package(i); ++i) {
        const ctr_content_package *pkg = ap_content_plan_package(i);
        const unsigned main = ap_xvenue_uses(ap_xvenue_source(i, 0)), relic = ap_xvenue_uses(ap_xvenue_source(i, 1));
        char reason[64];
        if (!ap_xvenue_package_supported(pkg, main, relic, reason, sizeof reason)) {
            if (why && size) snprintf(why, size, "%s %s", ap_xvenue_title(ap_xvenue_source(i, 0)), reason);
            return 0;
        }
    }
    for (id = 0; id <= AP_HUB_CUP_PAD_LAST; ++id) {
        const ctr_content_pad *pad = ap_content_plan_pad(id);
        if (!pad || !pad->occupied || pad->cup || pad->crystal || pad->retail_id >= 0) continue;
        if (!pad->cortex && !ap_content_plan_package(pad->package_index))
            return ap_xvenue_no(why, size, "a custom track has no package");
        if (pad->placed_letters && !ap_xvenue_letter_anchors(pad))
            return ap_xvenue_no(why, size, "a custom track needs letters this client cannot place");
    }
    return 1;
}

const int16_t (*ap_xvenue_letter_anchors(const ctr_content_pad *pad))[4]
{
    const ctr_content_package *pkg = pad && pad->placed_letters && pad->retail_id < 0 && !pad->cortex
                                         ? ap_content_plan_package(pad->package_index) : NULL;
    if (!pkg) return NULL;
    if (pkg->fill_letter_count) return pkg->fill_letters;
    const struct AP_PlacedLetterSet *set = AP_PlacedLetters_Find(NULL, pkg->lev_sha256, pkg->vrm_sha256);
    return set ? set->anchors : NULL;
}

const char *ap_xvenue_title(int source)
{
    const ctr_content_package *pkg;
    if (source >= AP_XVENUE_CORTEX) return source == AP_XVENUE_CORTEX ? "Cortex Vortex" : "Cortex Vortex (Relic Race)";
    pkg = source >= 0 ? ap_content_plan_package(source / 2) : NULL;
    return !pkg ? "Custom track" : pkg->display_name[0] ? pkg->display_name : pkg->content_id;
}

int ap_xvenue_fallback_music(int source, int oxide_final)
{
    ap_xvenue_pin pin;
    if (!ap_xvenue_pin_of(source, &pin)) return -1;
    // A separate Relic pair shares the key of its track, and so its song.
    if (source < AP_XVENUE_CORTEX) return CustomMusic_FallbackPick(pin.room_identity, ap_content_plan_package(source / 2)->id);
    return oxide_final ? CustomMusic_FallbackPick(0, CTR_CFG_CORTEX_LEV_SHA256)
                       : CustomMusic_FallbackPick(pin.room_identity, "cortex_vortex");
}

int ap_xvenue_offline_music(const char *key)
{
    return key && *key ? CustomMusic_FallbackPick(0, key) : -1;
}

int ap_xvenue_pin_of(int source, ap_xvenue_pin *pin)
{
    const ctr_content_package *pkg = NULL;
    if (!pin) return 0;
    memset(pin, 0, sizeof *pin);
    pin->source = -1;
    if (source < 0 || source >= AP_XVENUE_SOURCES || !ap_content_plan_active() || !ap_content_plan_room_identity() ||
        !ap_content_plan_epoch()) return 0;
    if (source < AP_XVENUE_CORTEX && (!(pkg = ap_content_plan_package(source / 2)) || (source % 2 && !pkg->has_relic_files)))
        return 0;
    pin->source = source;
    pin->room_identity = ap_content_plan_room_identity();
    pin->plan_epoch = ap_content_plan_epoch();
    if (!pkg) {
        const int relic = source == AP_XVENUE_CORTEX_RELIC;
        snprintf(pin->lev_sha256, sizeof pin->lev_sha256, "%s", relic ? CTR_CFG_CORTEX_RELIC_LEV_SHA256 : CTR_CFG_CORTEX_LEV_SHA256);
        snprintf(pin->vrm_sha256, sizeof pin->vrm_sha256, "%s", relic ? CTR_CFG_CORTEX_RELIC_VRM_SHA256 : CTR_CFG_CORTEX_VRM_SHA256);
        pin->lev_bytes = relic ? 2494240 : 2484904;
        pin->vrm_bytes = 458808;
        return 1;
    }
    memcpy(pin->lev_sha256, source % 2 ? pkg->relic_lev_sha256 : pkg->lev_sha256, sizeof pin->lev_sha256);
    memcpy(pin->vrm_sha256, source % 2 ? pkg->relic_vrm_sha256 : pkg->vrm_sha256, sizeof pin->vrm_sha256);
    pin->lev_bytes = source % 2 ? pkg->relic_lev_bytes : pkg->lev_bytes;
    pin->vrm_bytes = source % 2 ? pkg->relic_vrm_bytes : pkg->vrm_bytes;
    return 1;
}

/* A reconnect checks every installed track again inside one frame. Files the
 * file system says are untouched keep the report of their last full reading;
 * the caller still holds that report against the pin of the room. The loader
 * hashes the bytes it hands to the game either way (ap_xvenue_check_bytes). */
static int ap_xvenue_read_files(int source, const char *lev, const char *vrm, struct CustomContentVerification *report, char *error, size_t size)
{
    static struct {
        int valid;
        char path[2][512];
        struct CustomContentFileStamp stamp[2];
        struct CustomContentVerification report;
    } known[AP_XVENUE_SOURCES];
    struct CustomContentFileStamp before[2], after[2];
    const int stamped = CustomContentVerify_Stamp(lev, &before[0]) && CustomContentVerify_Stamp(vrm, &before[1]);
    if (stamped && known[source].valid && !strcmp(known[source].path[0], lev) && !strcmp(known[source].path[1], vrm) &&
        !memcmp(known[source].stamp, before, sizeof before)) {
        *report = known[source].report;
        return 1;
    }
    known[source].valid = 0;
    if (!CustomContentVerify_Files(lev, vrm, report, error, size)) return 0;
    if (stamped && before[0].settled && before[1].settled && strlen(lev) < sizeof known[source].path[0] &&
        strlen(vrm) < sizeof known[source].path[1] && CustomContentVerify_Stamp(lev, &after[0]) &&
        CustomContentVerify_Stamp(vrm, &after[1]) && !memcmp(before, after, sizeof before)) {
        strcpy(known[source].path[0], lev);
        strcpy(known[source].path[1], vrm);
        memcpy(known[source].stamp, before, sizeof before);
        known[source].report = *report;
        known[source].valid = 1;
    }
    return 1;
}

int ap_xvenue_check_files(const ap_xvenue_pin *pin, const char *lev, const char *vrm, char *why, size_t size)
{
    struct CustomContentVerification report, supplied;
    const ctr_content_package *pkg = pin && pin->source >= 0 && pin->source < AP_XVENUE_CORTEX
                                         ? ap_content_plan_package(pin->source / 2) : NULL;
    char error[160] = "";
    if (!pin || !lev || !vrm || pin->source < 0 || pin->source >= AP_XVENUE_SOURCES ||
        (!pkg && pin->source < AP_XVENUE_CORTEX) || !ap_content_plan_active() || pin->plan_epoch != ap_content_plan_epoch() ||
        pin->room_identity != ap_content_plan_room_identity())
        return ap_xvenue_no(why, size, "the room changed");
    memset(&report, 0, sizeof report);
    if (!ap_xvenue_read_files(pin->source, lev, vrm, &report, error, sizeof error))
        return ap_xvenue_no(why, size, error[0] ? error : "the track files failed the structural check");
    if (report.levBytes != pin->lev_bytes || report.vrmBytes != pin->vrm_bytes ||
        !NativeSha256_HexEquals(pin->lev_sha256, report.levSha256) ||
        !NativeSha256_HexEquals(pin->vrm_sha256, report.vrmSha256))
        return ap_xvenue_no(why, size, "a different edition of the track is installed");
    if (!pkg) // compiled pins: the room makes no claim about it
        return AP_ContentCapabilitiesHold(pin->source == AP_XVENUE_CORTEX ? AP_CONTENT_CAP_ARCADE : AP_CONTENT_CAP_RELIC, &report, why, size);
    // As in the native client, a separate Relic pair carries only the timed modes.
    if (pin->source % 2)
        return AP_ContentCapabilitiesHoldMasked(pkg->capabilities, AP_CONTENT_RELIC_PAIR_CAPS, &report, why, size);
    // Pickups the room adds stand in for the ones the files lack, never beside them.
    if ((pkg->fill_crate_count && (report.measured.relicCrates || !report.measured.checkpoints)) ||
        (pkg->fill_letter_count && (report.measured.letterC || report.measured.letterT || report.measured.letterR)) ||
        (pkg->fill_fruit_count && report.measured.fruitCrates))
        return ap_xvenue_no(why, size, "the track already has pickups the room adds");
    supplied = report;
    supplied.measured.fruitCrates += pkg->fill_fruit_count;
    if (pkg->fill_crate_count) {
        supplied.measured.relicCrates = pkg->fill_crate_count;
        supplied.fileAnalysis[CTR_CCV_RELIC_RACE].result = CTR_CCV_DETECTED;
    }
    // The hash proves the edition; this proves the room described it truly.
    return AP_ContentCapabilitiesHoldMasked(pkg->capabilities, pkg->has_relic_files
               ? AP_CONTENT_CAP_ALL & ~AP_CONTENT_RELIC_PAIR_CAPS : AP_CONTENT_CAP_ALL, &supplied, why, size) &&
           AP_ContentSuperTurboPadsHold(pkg->super_turbo_pads, &report, why, size) &&
           AP_ContentWeaponCratesHold(pkg->weapon_crates, &report, why, size) &&
           AP_ContentSanityCountsHold(pkg, &report, why, size) &&
           AP_ContentBossVenueFactsHold(pkg->checkpoints, pkg->ai_nav, &report, why, size);
}

long ap_xvenue_weapon_crates(int source, const char *lev, const char *vrm, short (*rows)[4], long max)
{
    struct CustomContentOwnedPair pair;
    ap_xvenue_pin pin;
    char error[160];
    long found = -1;
    if (!lev || !vrm || !ap_xvenue_pin_of(source, &pin) || !CustomContentVerify_ReadPair(lev, vrm, &pair, error, sizeof error)) return -1;
    if (NativeSha256_HexEquals(pin.lev_sha256, pair.report.levSha256) && NativeSha256_HexEquals(pin.vrm_sha256, pair.report.vrmSha256))
        found = CustomContentVerify_WeaponCrates(&pair, rows, max);
    CustomContentVerify_FreePair(&pair);
    return found;
}

int ap_xvenue_check_bytes(const ap_xvenue_pin *pin, int role, const void *data, size_t bytes)
{
    unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
    char hex[NATIVE_SHA256_HEX_BYTES];
    if (!pin || !data || (role != AP_XVENUE_LEV && role != AP_XVENUE_VRM)) return 0;
    if (!bytes || bytes != (role == AP_XVENUE_LEV ? pin->lev_bytes : pin->vrm_bytes)) return 0;
    NativeSha256_Buffer(data, bytes, digest);
    NativeSha256_ToHex(digest, hex);
    return NativeSha256_HexEquals(role == AP_XVENUE_LEV ? pin->lev_sha256 : pin->vrm_sha256, hex);
}
#endif // CTR_AP
