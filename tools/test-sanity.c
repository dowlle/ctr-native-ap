// cc -std=c11 -Wall -Wextra -DCTR_AP -Iap tools/test-sanity.c -o /tmp/test-sanity
// Exercises the production runtime against a synthetic LEV instance table.
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ap_content_plan.h"
#include "ap_class_check_policy.h"
#include "ap_feed_lines_logic.h"
#define CTR_CUSTOM_TRACKS
#define PU_RANDOM_CRATE 8
#define PU_FRUIT_CRATE 7
#define PU_WUMPA_FRUIT 2
#define ACTION_BOT 1
#define ADVENTURE_MODE 1
#define ADVENTURE_ARENA 2
#define ARCADE_MODE 4
#define BATTLE_MODE 8
#define CRYSTAL_CHALLENGE 16
#define MAIN_MENU 32
#define RELIC_RACE 64
#define TIME_TRIAL 256
#define IS_BOSS_RACE(m) ((m) & 128)
struct Model { int id; };
struct Instance { unsigned colorRGBA; short alphaScale; };
struct InstDef { struct Model *model; struct Instance *ptrInstance; };
struct Driver { int actionsFlagSet, driverID; };
struct GameTracker { int levelID, gameMode1, boolDemoMode, bossID; struct Driver *drivers[2]; };
struct CustomTrackRaceContext { uint64_t seedEpoch; int cup, leg, retail; char trackID[65]; };
static struct GameTracker gt;
static struct { struct GameTracker *gGT; } globals = { &gt }, *sdata = &globals;
static ctr_content_sanity record;
static ctr_content_sanity boss_record;
static ctr_content_pad pad;
static struct CustomTrackRaceContext context;
static uint64_t epoch = 1;
static int sent, checked, route_valid = 1, notices;
static int scout_known = 1, own_slot, sent_toasts;
static AP_FeedLines feed;
static int logic_state = 1, logic_calls;
static unsigned revision = 1;
unsigned AP_PadRedrawGen(void) { return revision; }
static int AP_LocationLogicState(long long code) { (void)code; ++logic_calls; return logic_state; }
int ctr_cfg_active(void) { return 1; }
int ap_content_plan_active(void) { return 1; }
uint64_t ap_content_plan_epoch(void) { return epoch; }
const ctr_content_sanity *ap_content_plan_sanity(const char *id) { return strcmp(id, "retail:3") ? NULL : &record; }
const ctr_content_sanity *ap_content_plan_sanity_boss(int boss) { return boss == 0 || boss == 4 ? &boss_record : NULL; }
int ap_content_plan_sanity_pad(int physical, int family, int64_t *out, int capacity) {
    (void)physical; (void)family; if (capacity && out) out[0] = 123; return capacity > 0;
}
static const struct CustomTrackRaceContext *CustomTrack_StandaloneContext(int level) { (void)level; return &context; }
static const ctr_content_pad *AP_ContentCupPad(void) { return &pad; }
static const ctr_content_pad *AP_StandaloneRoutePad(const struct CustomTrackRaceContext *c) { (void)c; return route_valid ? &pad : NULL; }
static int CustomTrack_ServingLoad(int a, int b, int c) { (void)a; (void)b; (void)c; return 1; }
static int ap_net_location_checked(long code) { (void)code; return checked; }
static int AP_ContentCodeChecked(int64_t code) { (void)code; return checked; }
static void AP_AppendLog(const char *line) { (void)line; }
void AP_FeedNoticeLine(const char *line) {
    (void)line;
    ++notices;
}
static int AP_EmitClassCheck(long code, int ledger, int bit, int tag, int toast, const char *fmt, ...) {
    assert(code > 0 && !ledger && bit == -1 && tag == -1);
    assert(!strcmp(fmt, "[AP CHECK] sanity location=%ld\n"));
    if (!AP_ClassCheckShouldSendPure(code, checked)) return 0;
    ++sent;
    /* Use the argument from the production pickup call, not a simulated flag.
       Model only the common emitter and scout guard; engine/network stay stubbed. */
    if (toast && AP_LocationSentShouldToastPure(scout_known, own_slot)) {
        ++sent_toasts;
        AP_FeedLinesEnqueue(&feed, "WUMPA FRUIT TO PLAYER", 0, 0);
    }
    return 1;
}
/* WF1 filled weapon crates: none in these cases. */
int AP_TrackFillWeaponCount(struct GameTracker *g) { (void)g; return 0; }
struct Instance *AP_TrackFillWeaponOrdinal(struct GameTracker *g, int index) { (void)g; (void)index; return 0; }
#include "ap_hooks_sanity.c"
int main(void) {
    struct Model models[] = {{8}, {8}, {7}, {2}};
    struct Instance objects[4] = {{0}};
    struct InstDef defs[4];
    struct Driver player = {0, 0}, bot = {ACTION_BOT, 1}, second = {0, 1};
    int i;
    gt.gameMode1 = ADVENTURE_MODE; gt.drivers[0] = &player;
    context.seedEpoch = 1; context.retail = 1; strcpy(context.trackID, "retail:3");
    record.counts[0] = 2; record.counts[1] = record.counts[2] = 1;
    record.locations[0][1] = 101; record.locations[1][0] = 102; record.locations[2][0] = 103;
    for (i = 0; i < 4; ++i) { defs[i].model = &models[i]; defs[i].ptrInstance = &objects[i]; }
    AP_SanityLevelInstances(defs, 4); AP_SanityTick(&gt);
    assert(AP_SanityRecolourTag(&objects[0]) == 0 && objects[1].colorRGBA == 0);
    assert(AP_SanityRecolourTag(&objects[1]) == AP_SanityTag(AP_PAD_LOOK_OPEN, AP_SANITY_VISIBILITY));
    logic_calls = 0;
    for (i = 0; i < 120; ++i) AP_SanityTick(&gt);
    assert(logic_calls == 0);
    logic_state = 0; ++revision; AP_SanityTick(&gt);
    assert(logic_calls == 3);
    for (i = 1; i < 4; ++i) assert(AP_SanityRecolourTag(&objects[i]) == AP_SanityTag(AP_PAD_LOOK_CLOSED, AP_SANITY_VISIBILITY));
    logic_state = 2; ++revision; AP_SanityTick(&gt);
    assert(AP_SanityRecolourTag(&objects[1]) == AP_SanityTag(AP_PAD_LOOK_OPEN, AP_SANITY_VISIBILITY));
    logic_state = 1; ++revision;
    assert(AP_SanityPickup(&objects[3], &bot) == 0 && !sent);
    assert(AP_SanityPickup(&objects[1], &bot) == 1 && !sent);
    AP_SanityPickup(&objects[1], &second); assert(!sent);
    AP_SanityPickup(&objects[1], &player); assert(sent == 1 && objects[1].colorRGBA == 0);
    AP_SanityPickup(&objects[1], &player); assert(sent == 1);
    AP_SanityTick(&gt);
    assert(AP_SanityRecolourTag(&objects[1]) == 0); /* A5-2: checked means no tint, as retail. */
    assert(AP_SanityTag(AP_PAD_LOOK_DONE, AP_SANITY_VISIBILITY) == 0);
    AP_SanityPickup(&objects[3], &player); assert(sent == 2);
    assert(AP_SanityPickup(&objects[3], &bot) == 1);
    AP_SanityLevelInstances(defs, 4); AP_SanityPickup(&objects[1], &player); assert(sent == 2);
    gt.gameMode1 |= RELIC_RACE; assert(AP_SanityRecolourTag(&objects[1]) == 0); AP_SanityPickup(&objects[2], &player); assert(sent == 2);
    gt.gameMode1 = ADVENTURE_MODE | TIME_TRIAL; AP_SanityPickup(&objects[2], &player); assert(sent == 2);
    gt.gameMode1 = ADVENTURE_MODE; route_valid = 0; AP_SanityPickup(&objects[2], &player); assert(sent == 2);
    route_valid = 1; AP_SanityPickup(&objects[2], &player); assert(sent == 3);
    for (i = 0; i < 480; ++i) AP_SanityTick(&gt);
    assert(notices == 0);
    gt.gameMode1 = ADVENTURE_MODE | 128; gt.bossID = 0;
    assert(AP_SanityRoute(&gt) == &boss_record); /* Boss identity wins over a standalone host context. */
    gt.gameMode1 = ADVENTURE_MODE;
    ++epoch; context.seedEpoch = epoch; checked = 1;
    AP_SanityLevelInstances(defs, 4); AP_SanityTick(&gt);
    checked = 0; /* The socket's checked-state cache disappeared after a retry stop. */
    assert(AP_SanityPickup(&objects[3], &bot) == 1);
    AP_SanityPickup(&objects[1], &player); assert(sent == 3);
    ++epoch; context.seedEpoch = epoch; record.counts[0] = 3;
    AP_SanityLevelInstances(defs, 4); AP_SanityPickup(&objects[2], &player); assert(sent == 3 && ap_sanity_ready == -1);
    AP_SanityLevelInstances(defs, 513); AP_SanityPickup(&objects[2], &player); assert(sent == 3);
    /* A4-52: an eligible physical crate with no selected check stays ordinary,
       without a recolour or network send. Other selected families still work. */
    ++epoch; context.seedEpoch = epoch; record.counts[0] = 2;
    record.locations[1][0] = 0;
    AP_SanityLevelInstances(defs, 4); AP_SanityTick(&gt);
    assert(AP_SanityRecolourTag(&objects[2]) == 0);
    assert(AP_SanityPickup(&objects[2], &player) == 1 && sent == 3);
    assert(AP_SanityRecolourTag(&objects[1]) != 0);
    /* Each selected family: foreign, own-slot, unknown scout, and retouch.
       A burst stays as separate sends even for identical filler text. */
    AP_FeedLinesReset(&feed);
    sent_toasts = 0;
    record.locations[1][0] = 102;
    for (int recipient = 0; recipient < 3; ++recipient) {
        int before = sent, toast_before = sent_toasts;
        ++epoch; context.seedEpoch = epoch;
        scout_known = recipient != 2; own_slot = recipient == 1;
        AP_SanityLevelInstances(defs, 4);
        for (i = 1; i < 4; ++i) {
            AP_SanityPickup(&objects[i], &player);
            AP_SanityPickup(&objects[i], &player);
        }
        assert(sent == before + 3);
        assert(sent_toasts == toast_before + (recipient == 0 ? 3 : 0));
    }
    scout_known = 1; own_slot = 0;
    for (int burst = 0; burst < 3; ++burst) {
        ++epoch; context.seedEpoch = epoch;
        AP_SanityLevelInstances(defs, 4);
        for (i = 1; i < 4; ++i) AP_SanityPickup(&objects[i], &player);
    }
    assert(sent_toasts == 12 && feed.qcount == 12 && !feed.receiptWindow);
    for (i = 0; i < 12; ++i) {
        int pending = feed.qcount;
        while (feed.qcount == pending) {
            AP_FeedLinesAge(&feed);
            assert(!AP_FeedLinesPromote(&feed));
        }
        assert(!strcmp(feed.vis[feed.vcount - 1].text, "WUMPA FRUIT TO PLAYER"));
        assert(feed.vis[feed.vcount - 1].framesLeft == AP_FEED_LIFETIME_FRAMES);
    }
    assert(feed.qcount == 0);
    /* A6-16c: an enabled pickup still dispatches early in Oxide 1 while
       its repeatable cup/pad route is out of logic. No replay is needed. */
    ++epoch;
    context.seedEpoch = epoch;
    gt.gameMode1 = ADVENTURE_MODE | 128;
    gt.bossID = 4;
    boss_record = record;
    logic_state = 0;
    AP_SanityLevelInstances(defs, 4);
    {
        const int before = sent;
        AP_SanityPickup(&objects[1], &player);
        AP_SanityPickup(&objects[1], &player);
        assert(sent == before + 1);
        /* An omitted location has no code, and cannot dispatch. */
        ++epoch;
        boss_record.locations[0][1] = 0;
        AP_SanityLevelInstances(defs, 4);
        AP_SanityPickup(&objects[1], &player);
        assert(sent == before + 1);
    }
    /* Two objects in one probe chain. Rebuild without the first, then
       invalidate the seed before the next tick. */
    {
        struct Instance pool[1025] = {{0}};
        defs[1].ptrInstance = &pool[0];
        defs[2].ptrInstance = &pool[1024];
        gt.gameMode1 = ADVENTURE_MODE;
        context.seedEpoch = ++epoch;
        AP_SanityLevelInstances(defs, 4);
        AP_SanityTick(&gt);
        assert(AP_SanityRecolourTag(&pool[0]) && AP_SanityRecolourTag(&pool[1024]));
        boss_record = record;
        boss_record.locations[0][1] = 0;
        gt.gameMode1 |= 128;
        assert(!AP_SanityRecolourTag(&pool[0]));
        AP_SanityTick(&gt);
        assert(!AP_SanityRecolourTag(&pool[0]) && AP_SanityRecolourTag(&pool[1024]));
        gt.gameMode1 = ADVENTURE_MODE;
        AP_SanityTick(&gt);
        assert(AP_SanityRecolourTag(&pool[0]));
        assert(!AP_SanityRecolourTag(&objects[1]) && !AP_SanityRecolourTag(NULL));
        record.locations[0][1] = 0;
        AP_SanityLevelInstances(defs, 4);
        AP_SanityTick(&gt);
        assert(!AP_SanityRecolourTag(&pool[0]) && AP_SanityRecolourTag(&pool[1024]));
        context.seedEpoch = ++epoch;
        assert(!AP_SanityRecolourTag(&pool[1024]));
    }
    puts("sanity runtime: ordinal pick, AI, local player, dedup, reload, race mode, route, feed and mismatch pass");
    return 0;
}
