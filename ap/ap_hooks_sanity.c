// Ordinary pickup checks. Included by game_unity after the race route helpers.
// An Expanded host compiles this file on its own (ap_sanity_host.h).
#ifdef CTR_AP

#ifdef CTR_EXPANDED_AP
#include <common.h>
#include "ap_sanity_host.h"
#endif

#include "ap_sanity_colour.h"
#if defined(CTR_NATIVE) || defined(CTR_EXPANDED_AP)
#include "ap_world_number.h"
#endif
#if defined(CTR_NATIVE) && !defined(CTR_EXPANDED_AP)
#include <platform/native_config.h>
#endif
#include "ap_class_check_policy.h"

static struct InstDef *ap_sanity_defs;
static int ap_sanity_defs_count, ap_sanity_ready, ap_sanity_size;
static uint64_t ap_sanity_epoch;
static uintptr_t ap_sanity_route_id;
static unsigned ap_sanity_visual_revision;
static struct {
    struct Instance *inst;
    long code;
    unsigned color;
    short alpha;
    unsigned char family;
    unsigned char ordinal, open;
    unsigned short recolour;
} ap_sanity_objects[512];
// Built once per accepted LEV. The draw path sees every model instance, most
// of which have no pickup check. Zero denotes an empty slot, never a pointer.
// Twice the object capacity guarantees an empty slot even at the hard limit.
static unsigned short ap_sanity_index[1024];

static unsigned AP_SanityIndexSlot(const struct Instance *inst)
{
    unsigned slot = ((uintptr_t)inst >> 2) & 1023u;
    while (ap_sanity_index[slot] &&
           ap_sanity_objects[ap_sanity_index[slot] - 1].inst != inst)
        slot = (slot + 1) & 1023u;
    return slot;
}

static long ap_sanity_sent[16384];
static int ap_sanity_sent_count;

void AP_SanityLevelInstances(struct InstDef *defs, int count)
{
    ap_sanity_defs = defs;
    ap_sanity_defs_count = count;
    ap_sanity_ready = ap_sanity_size = 0;
}

#ifndef CTR_EXPANDED_AP
static const ctr_content_sanity *AP_SanityRoute(struct GameTracker *gt)
{
#ifdef CTR_CUSTOM_TRACKS
    const struct CustomTrackRaceContext *c;
    const ctr_content_pad *cup;
    if (!gt || !ctr_cfg_active() || !ap_content_plan_active() || !(gt->gameMode1 & ADVENTURE_MODE) ||
        gt->boolDemoMode || (gt->gameMode1 & (ADVENTURE_ARENA | ARCADE_MODE | BATTLE_MODE | CRYSTAL_CHALLENGE | MAIN_MENU | RELIC_RACE | TIME_TRIAL)))
        return 0;
#ifdef CTR_CUSTOM_PACKAGES
    if (MainRaceTrack_OfflineCustomLoad()) return 0;
#endif
    c = CustomTrack_StandaloneContext(gt->levelID);
    if (c && c->cup) {
        if (c->seedEpoch != ap_content_plan_epoch()) return 0;
        cup = AP_ContentCupPad();
        if (!cup || c->leg < 0 || c->leg >= 4) return 0;
        return ap_content_plan_sanity(cup->legs[c->leg].track_id);
    }
    // A boss venue owns its pickups even when a standalone context exists
    // on the same borrowed host, as for the shared lap and Wumpa routes.
    if (IS_BOSS_RACE(gt->gameMode1)) return ap_content_plan_sanity_boss(gt->bossID);
    if (c && c->seedEpoch == ap_content_plan_epoch()) {
        if (AP_StandaloneRoutePad(c) && (c->retail || CustomTrack_ServingLoad(gt->levelID, 0, 0)))
            return ap_content_plan_sanity(c->trackID);
        return 0;
    }
#else
    (void)gt;
#endif
    return 0;
}
#endif // CTR_EXPANDED_AP

static int AP_SanitySentIndex(long code)
{
    int low = 0, high = ap_sanity_sent_count;
    while (low < high) {
        int mid = low + (high - low) / 2;
        if (ap_sanity_sent[mid] < code) low = mid + 1; else high = mid;
    }
    return low;
}

static int AP_SanityAlreadySent(long code)
{
    int i = AP_SanitySentIndex(code);
    if (i < ap_sanity_sent_count && ap_sanity_sent[i] == code) return 1;
    if (!ap_net_location_checked(code)) return 0;
    // Keep observed server checks for this seed too. A stopped retry cycle
    // discards network caches, but must not make a checked object open again.
    if (ap_sanity_sent_count < 16384) {
        memmove(&ap_sanity_sent[i + 1], &ap_sanity_sent[i], (ap_sanity_sent_count - i) * sizeof(long));
        ap_sanity_sent[i] = code;
        ++ap_sanity_sent_count;
    }
    return 1;
}

static int AP_SanityEnsure(struct GameTracker *gt)
{
    const ctr_content_sanity *row = AP_SanityRoute(gt);
    int counts[3] = {0, 0, 0}, i, f;
    uint64_t epoch = ap_content_plan_epoch();
    if (epoch != ap_sanity_epoch) {
        if (ap_sanity_ready > 0) for (i = 0; i < ap_sanity_size; ++i) {
            ap_sanity_objects[i].inst->colorRGBA = ap_sanity_objects[i].color;
            ap_sanity_objects[i].inst->alphaScale = ap_sanity_objects[i].alpha;
        }
        ap_sanity_epoch = epoch;
        ap_sanity_ready = ap_sanity_sent_count = 0;
    }
    // A LEV without instances (Arabian Heights Day) can still carry filled
    // weapon crates (WF1), so only a nonempty table needs its pointer.
    if (!row || (!ap_sanity_defs && ap_sanity_defs_count) || ap_sanity_defs_count < 0 || ap_sanity_defs_count > 512) return 0;
    // The same engine host can serve a standalone race, a leg or a boss.
    // A row belongs to one track in the immutable admitted plan. Keep an
    // integer identity only, never dereference a pointer from an old plan.
    if (ap_sanity_ready && ap_sanity_route_id == (uintptr_t)row) return ap_sanity_ready > 0;
    ap_sanity_route_id = (uintptr_t)row;
    ap_sanity_visual_revision = 0;
    ap_sanity_size = 0;
    for (i = 0; i < ap_sanity_defs_count; ++i) {
        struct InstDef *d = &ap_sanity_defs[i];
        if (!d->model) continue;
        f = d->model->id == PU_RANDOM_CRATE ? 0 : d->model->id == PU_FRUIT_CRATE ? 1 : d->model->id == PU_WUMPA_FRUIT ? 2 : -1;
        if (f < 0) continue;
        ++counts[f];
        if (counts[f] > (f == 0 ? 80 : f == 1 ? 16 : 32) || !d->ptrInstance) continue;
        if (row->locations[f][counts[f] - 1] > 0) {
            int n = ap_sanity_size++;
            ap_sanity_objects[n].inst = d->ptrInstance;
            ap_sanity_objects[n].code = (long)row->locations[f][counts[f] - 1];
            ap_sanity_objects[n].family = (unsigned char)f;
            // Count every object in this family, including unselected checks.
            // This is the permanent LEV ordinal used in the location name.
            ap_sanity_objects[n].ordinal = (unsigned char)counts[f];
            ap_sanity_objects[n].open = 0;
            ap_sanity_objects[n].color = d->ptrInstance->colorRGBA;
            ap_sanity_objects[n].alpha = d->ptrInstance->alphaScale;
        }
    }
#if defined(CTR_CUSTOM_TRACKS) || defined(CTR_EXPANDED_AP)
    // WF1: a seed's filled weapon crates follow the LEV's own ordinals.
    for (i = 0, f = AP_TrackFillWeaponCount(gt); i < f; ++i) {
        struct Instance *inst = AP_TrackFillWeaponOrdinal(gt, i);
        ++counts[0];
        if (!inst) {
            // A partial set would leave checks that cannot be reached here.
            AP_AppendLog("[AP SANITY] filled weapon crates are missing; sanity disabled on this track\n");
            ap_sanity_size = 0; ap_sanity_ready = -1; return 0;
        }
        if (counts[0] > 80) continue;
        if (row->locations[0][counts[0] - 1] > 0 && ap_sanity_size < 512) {
            int n = ap_sanity_size++;
            ap_sanity_objects[n].inst = inst;
            ap_sanity_objects[n].code = (long)row->locations[0][counts[0] - 1];
            ap_sanity_objects[n].family = 0;
            ap_sanity_objects[n].ordinal = (unsigned char)counts[0];
            ap_sanity_objects[n].open = 0;
            ap_sanity_objects[n].color = inst->colorRGBA;
            ap_sanity_objects[n].alpha = inst->alphaScale;
        }
    }
#endif
    if (memcmp(counts, row->counts, sizeof counts)) {
        AP_AppendLog("[AP SANITY] pickup counts differ from the room; sanity disabled on this track\n");
        ap_sanity_size = 0; ap_sanity_ready = -1; return 0;
    }
    memset(ap_sanity_index, 0, sizeof ap_sanity_index);
    for (i = 0; i < ap_sanity_size; ++i) {
        unsigned slot = AP_SanityIndexSlot(ap_sanity_objects[i].inst);
        if (!ap_sanity_index[slot]) ap_sanity_index[slot] = (unsigned short)(i + 1);
        ap_sanity_objects[i].recolour = 0;
    }
    ap_sanity_ready = 1;
    return 1;
}

// Returns 0 only when a bot must pass through an open loose-fruit check.
int AP_SanityPickup(struct Instance *inst, struct Driver *driver)
{
    int i, bot;
    struct GameTracker *gt = sdata ? sdata->gGT : 0;
    if (!driver || !AP_SanityEnsure(gt)) return 1;
    bot = (driver->actionsFlagSet & ACTION_BOT) != 0;
    i = ap_sanity_index[AP_SanityIndexSlot(inst)] - 1;
    if (i >= 0) {
        long code = ap_sanity_objects[i].code;
        // The bound plan already verified this code against the room. A
        // stopped socket clears network membership, but offline pickups still
        // belong in the same room's held-check queue.
        if (AP_SanityAlreadySent(code)) return 1;
        if (bot) return ap_sanity_objects[i].family != 2;
        if (driver->driverID != 0 || driver != gt->drivers[0] || ap_sanity_sent_count >= 16384) return 1;
        if (AP_EmitClassCheck(code, 0, -1, -1, AP_SANITY_TOAST_SENT_ITEM, "[AP CHECK] sanity location=%ld\n", code)) {
            int at = AP_SanitySentIndex(code);
            memmove(&ap_sanity_sent[at + 1], &ap_sanity_sent[at], (ap_sanity_sent_count - at) * sizeof(long));
            ap_sanity_sent[at] = code;
            ++ap_sanity_sent_count;
            ap_sanity_objects[i].open = 0;
            ap_sanity_visual_revision = 0; // also when the check was held offline
            inst->colorRGBA = ap_sanity_objects[i].color;
            inst->alphaScale = ap_sanity_objects[i].alpha;
            ap_sanity_objects[i].recolour = AP_SanityTag(AP_PAD_LOOK_DONE, AP_SANITY_VISIBILITY);
        }
        return 1;
    }
    return 1;
}

void AP_SanityTick(struct GameTracker *gt)
{
    int i, active = AP_SanityEnsure(gt);
    if (!active) return;
    unsigned revision = AP_PadRedrawGen();
    if (ap_sanity_visual_revision == revision) return;
    for (i = 0; i < ap_sanity_size; ++i) {
        int open = !AP_SanityAlreadySent(ap_sanity_objects[i].code);
        ap_sanity_objects[i].open = (unsigned char)open;
        int look = open ? AP_SanityLook(0, AP_LocationLogicState(ap_sanity_objects[i].code))
                        : AP_PAD_LOOK_DONE;
        ap_sanity_objects[i].recolour = AP_SanityTag(look, AP_SANITY_VISIBILITY);
    }
    ap_sanity_visual_revision = revision;
}

// The open check this pickup holds on the running route, or 0.
long AP_SanityCode(struct Instance *inst)
{
    int i = AP_SanityRecolourTag(inst) ? ap_sanity_index[AP_SanityIndexSlot(inst)] - 1 : -1;
    return i >= 0 ? ap_sanity_objects[i].code : 0;
}

unsigned AP_SanityRecolourTag(struct Instance *inst)
{
    int i;
    struct GameTracker *gt = sdata ? sdata->gGT : 0;
    if (ap_sanity_ready <= 0 || !inst) return 0;
    i = ap_sanity_index[AP_SanityIndexSlot(inst)] - 1;
    if (i < 0 || !ap_sanity_objects[i].recolour ||
        ap_sanity_epoch != ap_content_plan_epoch() ||
        ap_sanity_route_id != (uintptr_t)AP_SanityRoute(gt)) return 0;
    return ap_sanity_objects[i].recolour;
}

#if defined(CTR_NATIVE) || defined(CTR_EXPANDED_AP)
#ifndef AP_SANITY_NUMBERS_ON
#define AP_SANITY_NUMBERS_ON g_config.sanityNumbers
#endif
void AP_SanityDrawNumbers(void)
{
    struct GameTracker *gt;
    MATRIX *view;
    int i;
    if (!AP_SANITY_NUMBERS_ON || !sdata || !(gt = sdata->gGT) ||
        sdata->Loading.stage != LOAD_IDLE || gt->numPlyrCurrGame != 1 ||
        (gt->gameMode1 & PAUSE_ALL) || ap_sanity_ready <= 0 ||
        ap_sanity_epoch != ap_content_plan_epoch() ||
        ap_sanity_route_id != (uintptr_t)AP_SanityRoute(gt))
        return;
    view = &gt->pushBuffer[0].matrix_ViewProj;
    gte_SetRotMatrix(view);
    gte_SetTransMatrix(view);
    for (i = 0; i < ap_sanity_size; ++i) {
        struct Instance *inst = ap_sanity_objects[i].inst;
        SVECTOR world;
        char number[4];
        // Retail hides a broken crate or collected fruit with zero scale.
        if (!ap_sanity_objects[i].open || !inst || inst->scale.x == 0 ||
            (inst->flags & (DRAW_INSTANCE | HIDE_MODEL)) != DRAW_INSTANCE) continue;
        snprintf(number, sizeof number, "%u", (unsigned)ap_sanity_objects[i].ordinal);
        world.vx = (s16)inst->matrix.t[0];
        world.vy = (s16)(inst->matrix.t[1] + 100);
        world.vz = (s16)inst->matrix.t[2];
        world.pad = 0;
        AP_WorldNumber_Draw(&world, number);
    }
}
#endif

#ifndef CTR_EXPANDED_AP // ap_expanded_route.c counts these for its pads
int AP_SanityPadPending(int physical, int family)
{
    int64_t codes[320];
    int i, n = ap_content_plan_sanity_pad(physical, family, codes, 320), pending = 0;
    for (i = 0; i < n; ++i) pending += !AP_ContentCodeChecked(codes[i]);
    return pending;
}
#endif
#endif // CTR_AP
