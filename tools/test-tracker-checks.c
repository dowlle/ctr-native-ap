// cc -m32 -std=gnu99 -ffunction-sections -fdata-sections -Wl,--gc-sections -Wno-unused-function -DCTR_AP -DCTR_NATIVE -DCTR_CUSTOM_TRACKS -DBUILD=926 -Iinclude -I. -Iap -Iexternals/SDL/include tools/test-tracker-checks.c -o /tmp/test-tracker-checks -lm
/* Exercise the production gatherer, including the garage path that used to
 * omit Reach 10 Wumpa entirely. Optional capture uses the same draw function. */
#include <assert.h>
#ifndef CTR_AP_LAP_UPLOAD
#define CTR_AP_LAP_UPLOAD
#endif
#include <SDL3/SDL.h>
#include <common.h>
#include <platform/native_gpu.h>
#include <namespace_Decal.h>
#include "ap/ap_hooks.h"
#include "ap/ap_net.h"
#include "ap/ap_capability.h"
#include "ap/ap_goal_logic.h"
#include "ap/ap_boss_venue.h"
#include "ap/ap_trial_letters.h"
#include "ap/ap_charseat.h"
#include "ap/ap_hit_encounter.h"
#include "ap/ap_oxide_garage_advert.h"
int AP_ContentLetterItemReceived(int64_t code);
#define AP_GOAL_BIT_OXIDE_FIRST 114
#include "ap/ap_tracker.c"

struct sData sdata_static;
struct Data data;
ctr_seed_config ctr_cfg;
static ctr_content_pad pads[2];
static ctr_content_bosses bosses;
static ctr_content_checks families;
static ctr_content_sanity sanity;
static int active=1;
static int64_t checked_code;
static int64_t absent_code;
static unsigned room_revision;
static int submitted, reported_code, reported_reason, accept_report;
unsigned int ctr_cfg_parse_revision(void) { return room_revision; }
int AP_LogicManual(int location, int reason) {
    ++submitted;
    reported_code = location;
    reported_reason = reason;
    return accept_report;
}
static int64_t pending_sanity_code;
static int64_t stat_gated_code;
static int cup_sanity_route;
static int held_boosts;
static int held_trophies;
static int held_keys;
static int held_stage2;
static int held_speed;
static int fixture_track_open;
static int fixture_oxide_lock;
static int fixture_missing_pad = -1;
AP_WumpaShopConfig ctr_wumpa_shop;
AP_WinLogic ctr_win_logic;
static int fixture_item_count(void *user, long id) {
    (void)user;
    if (id == AP_WL_PROGRESSIVE_BOOST_ID || id == AP_WL_BOOST_ITEM[0]) return held_boosts;
    if (id == 35010000L) return held_trophies;
    if (id == 35010014L) return held_keys;
    if (id == AP_WL_BOOST_ITEM[0] + 1) return held_speed;
    return 0;
}
AP_WinLogicEnv AP_LocationLogicEnv(void) {
    return (AP_WinLogicEnv){.item_count = fixture_item_count, .boost_mode = 1, .character_unlocks = 1};
}
int ap_net_location_exists(long long code) { return code>0 && code!=absent_code; }
int ap_net_location_checked(long long code) { return code == checked_code; }
int ap_net_is_connected(void) { return 1; }
int ap_net_hint_count(void) { return 2; }
int ap_net_hint(int i, APNetHint *out) {
    *out = (APNetHint){.found=i, .local_check=1, .local_item=1, .location=35016118,
                       .check="TURBO TRACK: REACH 10 WUMPA", .item="BOOST"};
    return 1;
}
const char *ap_content_plan_check_title(int64_t code) {
    assert(code==35016118);
    return "TURBO TRACK: REACH 10 WUMPA";
}
const int64_t *ap_content_plan_wumpa_checks(int *count) {
    static int64_t codes[] = {35016118};
    *count = 1;
    return codes;
}
const ctr_tracker_route *ap_content_plan_routes(int64_t code, int *count) {
    static const ctr_tracker_route path[] = {{5, 2}};
    assert(code==35016118);
    *count = 1;
    return path;
}
static ctr_content_pad yellow = {.physical=5, .cup=1, .hub=THE_LOST_RUINS, .display_name="YELLOW GEM CUP"};
static int shared_pending, cup_pickups_pending;
int AP_ContentPadSharedChecks(const ctr_content_pad *pad, unsigned modes, ap_pad_shared_check *out) {
    if (pad == &pads[1]) {
        assert(modes == 0 && !out);
        return shared_pending;
    }
    assert(pad == &pads[0] && modes == AP_CONTENT_PLAIN_MODES);
    if (shared_pending)
        out[0] = (ap_pad_shared_check){35016002, AP_PAD_SHARED_ITEMSANITY};
    return shared_pending;
}
int AP_ContentPadPickupsLeft(const ctr_content_pad *pad) {
    assert(pad == &pads[1]);
    return cup_pickups_pending;
}
int AP_ContentLetterItemReceived(int64_t code) { (void)code; return 0; }
int AP_ContentCupLegSharedChecks(const ctr_content_pad *pad, int leg, ap_pad_shared_check *out) {
    assert(pad == &pads[1]);
    if (!shared_pending || leg != 2) return 0;
    out[0] = (ap_pad_shared_check){35016002, AP_PAD_SHARED_ITEMSANITY};
    return 1;
}

int ap_content_plan_active(void) { return active; }
const ctr_content_pad *ap_content_plan_pad(int physical) {
    if (physical==5) return &yellow;
    if (physical==7) return &pads[0];
    if (physical==100 || physical==1000) return &pads[1];
    return NULL;
}
const ctr_content_bosses *ap_content_plan_bosses(void) { return &bosses; }
const ctr_content_checks *ap_content_plan_checks(void) { return &families; }
const ctr_content_package *ap_content_plan_package(int i) { (void)i; return NULL; }
const ctr_content_sanity *ap_content_plan_sanity(const char *id) {
    return !strcmp(id,"retail:7") ? &sanity : NULL;
}
const ctr_content_sanity *ap_content_plan_sanity_boss(int boss) { return boss==0 ? &sanity : NULL; }
int AP_ContentCodeChecked(int64_t code) { return code==checked_code; }
int AP_LocationLogicState(long long code) {
    int index = AP_WinLogicFindCheck(&ctr_win_logic, (long)code);
    AP_WinLogicEnv env = AP_LocationLogicEnv();
    return index < 0 ? code%3 : AP_WinLogicInLogic(&ctr_win_logic, &env, index, 0);
}
int AP_ContentPadOpen(const ctr_content_pad *pad) { return pad == &pads[1] || fixture_track_open; }
int AP_ContentPadReady(int physical) { return physical != fixture_missing_pad; }
int AP_BossGarageOpen(int boss) { return boss == 0; }
int AP_OxideGarageOpen(void) { return 0; }
int AP_BossGateTrackerAdvert(int boss, int page, char *out, int cap) {
    if (boss == 4 && page < 0)
        return snprintf(out, (size_t)cap, "FINAL CHALLENGE\rNEEDS 4 RELICS\rNEEDS 2 GEMS");
    if (boss == 4) {
        out[0] = '\0';
        if (!fixture_oxide_lock) return 0;
        if (page == 1) snprintf(out, (size_t)cap, "FINAL CHALLENGE\rRELICS 2/4\rBOSSES 2/4\rGEMS 1/3");
        return AP_OxideTrackerAdvertExtra(out, cap, page == 1, 1, 1200, 2500, page == 1);
    }
    return snprintf(out, (size_t)cap, "2 OF 8 Trophies");
}
int AP_GateCount(int index) { return index == AP_IDX_KEY ? held_keys : 0; }
int AP_ContentPadRuleOwned(const ctr_content_pad *pad) { (void)pad; return held_trophies; }
int AP_ContentPadRacerMet(const ctr_content_pad *pad) { return pad->racer_lock <= 0; }
int AP_ContentStage2Owned(const ctr_content_pad *pad) { (void)pad; return held_stage2; }
int AP_GateCountGemColour(int colour) { return colour == 0; }
int AP_GateCountTokenColour(int colour) { return colour == 0 ? 2 : 0; }
int AP_CharacterUnlocked(int racer) { return racer == 0; }
int ctr_cfg_racer_lock(int physical) { (void)physical; return -1; }
int ctr_cfg_warp_dest(int physical) { return physical; }
const char *CustomTrack_CupDisplayName(int cup, int adventure) { (void)cup; (void)adventure; return NULL; }
int AP_CapabilityBoostTierForCharacter(int racer) { return racer == 0 ? held_boosts : 0; }
int AP_CapabilityStatRankForCharacter(int chain, int racer) { (void)chain; (void)racer; return -1; }
int AP_HitEncounterEnabled(void) { return 1; }
const ctr_hit_encounters *ap_seedcfg_hit_encounters(void) { return NULL; }
int AP_ItemsanityWeaponAvailable(int weapon) { return weapon == 0; }
int ap_content_plan_check_boost(int64_t code) { (void)code; return 0; }
int ap_content_plan_check_requires_stats(int64_t code) { return code == stat_gated_code; }
const int64_t *ap_content_plan_tracker_locations(int node, int *count) {
    static const int64_t codes[] = {103, 106, 108, 111, 112};
    static int64_t sanity_codes[] = {103, 0};
    if (pending_sanity_code && (node == 7 || node == 100)) {
        sanity_codes[1] = pending_sanity_code;
        *count = node == 7 || cup_sanity_route ? 2 : 1;
        return sanity_codes;
    }
    *count = node == 7 ? (int)(sizeof codes / sizeof codes[0]) : node == 100 ? 1 : 0;
    return codes;
}
char *NativeMenu_Labels(const char *text) { return (char *)text; }

static void expect(AP_TrackerCheckCount *r,int total,int done,int in,int out,int unknown) {
    assert(r->total==total && r->done==done && r->in_logic==in && r->out_logic==out && r->unknown==unknown);
}
static void capture_panel(const char *prefix, const char *name, void (*draw)(void)) {
    char path[1024];
    snprintf(path,sizeof path,"%s-%s.rgba",prefix,name);
    FILE *f=fopen(path,"wb"); assert(f);
    ap_tracker_draw.count = 0;
    AP_TrackerRect(0,0,TRACKER_W,TRACKER_H,AP_TrackerRGBA(20,27,35,255));
    draw();
    AP_TrackerRepaint();
    assert(fwrite(ap_tracker.canvas,4,TRACKER_W*TRACKER_H,f)==TRACKER_W*TRACKER_H);
    fclose(f);
}
static void capture(const char *prefix, const char *name) {
    capture_panel(prefix, name, AP_TrackerDrawChecks);
}

static int panel_has_colour(int x, int y, uint32_t colour) {
    AP_TrackerRepaint();
    for (int dy = 0; dy < 18; ++dy)
        for (int dx = 0; dx < 20; ++dx)
            if (ap_tracker.canvas[(y + dy) * TRACKER_W + x + dx] == colour) return 1;
    return 0;
}

static void marker_tests(void) {
    ap_tracker_draw.count = 0;
    ap_tracker.canvas = calloc(TRACKER_W * TRACKER_H, 4);
    assert(ap_tracker.canvas);
    for (int state = 0; state < 3; ++state) {
        const uint32_t colours[] = {TRACKER_RED, TRACKER_GREEN, TRACKER_UNKNOWN};
        AP_TrackerProgressMark(state * 24, 0, AP_TRACKER_PROGRESS_PENDING, 6 + state);
        assert(panel_has_colour(state * 24, 0, colours[state]));
    }
    AP_TrackerProgressMark(0, 24, AP_TRACKER_PROGRESS_ABSENT, 7);
    assert(panel_has_colour(0, 24, TRACKER_GRAY));
    AP_TrackerProgressMark(24, 24, AP_TRACKER_PROGRESS_DONE, 6);
    assert(panel_has_colour(24, 24, TRACKER_GREEN));
    free(ap_tracker.canvas);
    ap_tracker.canvas = NULL;
}

static void wumpa_mark_test(void) {
    ap_tracker_draw.count = 0;
    ap_tracker.canvas = calloc(TRACKER_W * TRACKER_H, 4);
    assert(ap_tracker.canvas);
    /* Drawing with no room location must leave even the tick area untouched. */
    absent_code = 100;
    AP_TrackerDrawWumpaMark(0,0,100,0);
    AP_TrackerDrawWumpaMark(0,0,0,1);
    AP_TrackerRepaint();
    for (int i=0;i<TRACKER_W*TRACKER_H;i++) assert(!ap_tracker.canvas[i]);
    absent_code = 0;
    checked_code = 100;
    AP_TrackerDrawWumpaMark(0,0,100,1);
    AP_TrackerRepaint();
    int pixels=0;
    for (int i=0;i<TRACKER_W*TRACKER_H;i++) pixels += ap_tracker.canvas[i] != 0;
    assert(pixels);
    free(ap_tracker.canvas);
    ap_tracker.canvas=NULL;
}

static void cup_card_test(void) {
    AP_TrackerNode node = {.kind = 2, .physical = 100};
    ap_tracker.canvas = calloc(TRACKER_W * TRACKER_H, 4);
    assert(ap_tracker.canvas);
    pads[1].cup = 1;
    pads[1].trophy_location = checked_code = 100;
    for (int i=0;i<AP_CONTENT_CUP_LEGS;i++) pads[1].legs[i].track_pad=-1;
    for (int mask=0;mask<4;mask++) {
        shared_pending = mask & 1;
        cup_pickups_pending = (mask >> 1) & 1;
        ap_tracker_draw.count = 0;
        AP_TrackerRect(0,0,376,126,0);
        AP_TrackerDrawContentNode(&node,0,0);
        AP_TrackerRepaint();
        int green=0, white=0;
        for (int y=62;y<83;y++) for (int x=312;x<338;x++) {
            uint32_t pixel = ap_tracker.canvas[y*TRACKER_W+x];
            green += pixel == TRACKER_GREEN;
            white += pixel == TRACKER_WHITE;
        }
        assert(mask ? (!green && white) : (green && !white));
    }
    shared_pending = cup_pickups_pending = 0;
    memset(&pads[1],0,sizeof pads[1]);
    free(ap_tracker.canvas);
    ap_tracker.canvas=NULL;
}
static void pictures(const char *font, const char *prefix) {
    char *strings[]={"ROO'S TUBES"}; sdata->lngStrings=strings;
    FILE *f=fopen(font,"rb"); assert(f);
    for(int face=0;face<2;face++) for(int ch=0;ch<96;ch++) {
        AP_TrackerSprite *g=&ap_tracker.glyphs[face][ch];
        assert(fread(&g->w,4,1,f)==1 && fread(&g->h,4,1,f)==1);
        assert(g->w>=0 && g->w<=128 && g->h>=0 && g->h<=128);
        int count=g->w*g->h; g->pixels=malloc(count*4);
        assert(fread(g->pixels,4,count,f)==(size_t)count);
    }
    fclose(f); ap_tracker.canvas=calloc(TRACKER_W*TRACKER_H,4);
    AP_TrackerNode *n=&ap_tracker.nodes[0]; memset(n,0,sizeof *n);
    strcpy(n->title,"ROO'S TUBES"); n->physical=7;
    pads[0].wumpa_modes=1; pads[0].wumpa_location=100;
    sanity.locations[0][0]=102; sanity.locations[0][1]=103; sanity.locations[0][2]=104;
    sanity.locations[1][0]=105; sanity.locations[1][1]=106;
    sanity.locations[2][0]=107; checked_code=102;
    ap_tracker.hub=1; ap_tracker.checks_page=0;
    capture(prefix,"track");
    pads[0].box_count=1; pads[0].box_locations[0]=201;
    pads[0].letter_locations[1]=202;
    AP_TrackerReportOpen(n);
    AP_TrackerReportInput(BTN_RIGHT);
    AP_TrackerReportInput(BTN_RIGHT);
    AP_TrackerReportInput(BTN_DOWN);
    capture(prefix,"report-pick");
    AP_TrackerReportInput(BTN_CROSS);
    capture(prefix,"report-reason");
    AP_TrackerReportInput(BTN_CROSS);
    capture(prefix,"report-confirm");
    tracker_report.stage=REPORT_CLOSED;
    pads[0].box_count=0; pads[0].box_locations[0]=pads[0].letter_locations[1]=0;
    n->kind=3; n->physical=-1; strcpy(n->title,"RIPPER ROO"); strcpy(n->pad,"ROO'S TUBES");
    bosses.wumpa[0]=100; capture(prefix,"boss");
    n->kind=2; n->physical=100; strcpy(n->title,"RED GEM CUP");
    pads[1].legs[2].retail_id=7;
    ap_tracker.checks_page=2; capture(prefix,"cup-leg");
    n->kind=0; n->physical=7; strcpy(n->title,"ROO'S TUBES");
    ap_tracker.checks_page=0; memset(&sanity,0,sizeof sanity); checked_code=100;
    capture(prefix,"done");
    families.wumpa=0; pads[0].wumpa_modes=0;
    capture(prefix,"off");
    shared_pending=1; capture(prefix,"shared-use"); shared_pending=0;
    /* Production reward rows with explicit mixed server/logic state. */
    pads[0].trophy_location=201; pads[0].ctr_location=202;
    for(int i=0;i<3;i++) pads[0].relic_locations[i]=203+i;
    for(int i=0;i<5;i++) pads[0].rung_locations[i]=206+i;
    pads[0].perfect_location=211; pads[0].lap_location=212;
    checked_code=201; ap_tracker.checks_detail=0;
    capture(prefix,"rewards-race-1");
    ap_tracker.checks_detail=1; capture(prefix,"rewards-race-2");
    n->physical=100; n->kind=2; strcpy(n->title,"RED GEM CUP");
    pads[1].trophy_location=300; pads[1].sweep_location=301; pads[1].gem_cup=100;
    for(int i=0;i<4;i++) {
        pads[1].legs[i].victory=302+i;
        snprintf(pads[1].legs[i].room_title,sizeof pads[1].legs[i].room_title,"CUSTOM TRACK %d",i+1);
    }
    pads[1].legs[2].lap=306;
    pads[1].legs[2].rungs[0]=307;
    ap_tracker.checks_page=2; ap_tracker.checks_detail=0; checked_code=303;
    capture(prefix,"rewards-cup");
    n->physical=-1; n->kind=3; ap_tracker.hub=0; strcpy(n->title,"N. OXIDE"); n->pad[0]=0;
    ap_tracker.checks_page=1; bosses.lap[5]=309;
    capture(prefix,"rewards-final");
    checked_code=35011105; capture(prefix,"rewards-final-done");
    absent_code=35011105; bosses.lap[5]=0;
    capture(prefix,"rewards-final-absent");

    /* Use the production panels with a controlled inventory and location graph. */
    *n = (AP_TrackerNode){.physical = 7, .title = "YOSHI CIRCUIT"};
    pads[0] = (ctr_content_pad){
        .occupied = 1, .physical = 7, .has_rule = 1, .rule_mask = 1, .rule_count = 4,
        .has_stage2 = 1, .stage2_mask = 1u << 9, .stage2_count = 3, .racer_lock = 6,
        .trophy_location = 35216600, .ctr_location = 35216609,
        .relic_locations = {35216620}, .lap_location = 35216640
    };
    held_trophies = 2; held_stage2 = 1; held_boosts = 1;
    ap_tracker.acts = (ap_padact_list){0};
    AP_PadActivityRow(&ap_tracker.acts, AP_PADACT_TROPHY, AP_PADACT_LOCK_PAD, 1, 0);
    AP_PadActivityRow(&ap_tracker.acts, AP_PADACT_CTR, AP_PADACT_LOCK_STAGE2, 1, 0);
    ap_tracker.acts.mask[1] |= AP_PADACT_BIT(AP_PADACT_LOCK_PAD) | AP_PADACT_BIT(AP_PADACT_LOCK_RACER);
    capture_panel(prefix, "tw1-pad", AP_TrackerDrawActivities);
    *n = (AP_TrackerNode){.kind = 2, .physical = 100, .title = "GREEN GEM CUP"};
    pads[1].rule_count = 4; pads[1].rule_mask = 0x01f0u; pads[1].has_rule = pads[1].rule_distinct = 1;
    ap_tracker.acts.count = 0;
    AP_PadActivityRow(&ap_tracker.acts, AP_PADACT_CUP, AP_PADACT_LOCK_PAD, 1, 0);
    capture_panel(prefix, "tw1-cup", AP_TrackerDrawActivities);
    *n = (AP_TrackerNode){.kind = 3, .physical = -1, .title = "KOMODO JOE"};
    ap_tracker.hub = 3;
    ap_tracker.acts.count = 0;
    AP_PadActivityRow(&ap_tracker.acts, AP_PADACT_BOSS, AP_PADACT_LOCK_BOSS, 1, -1);
    capture_panel(prefix, "tw1-boss", AP_TrackerDrawActivities);

    *n = (AP_TrackerNode){.physical = 7, .title = "YOSHI CIRCUIT"};
    ctr_win_logic.state = AP_WL_VALID;
    ctr_win_logic.node_count = 4;
    ctr_win_logic.region_count = 1;
    ctr_win_logic.check_count = 4;
    ctr_win_logic.nodes[0] = (AP_WinLogicNode){AP_WL_T_TRUE};
    ctr_win_logic.nodes[1] = (AP_WinLogicNode){AP_WL_T_CAP, 2, -1, 0};
    ctr_win_logic.nodes[2] = (AP_WinLogicNode){AP_WL_T_CAP, 1, 6, 0};
    ctr_win_logic.nodes[3] = (AP_WinLogicNode){AP_WL_T_STATCAP, 1, -1, 1};
    ctr_win_logic.checks[0] = (AP_WinLogicCheck){35216600, AP_WL_KIND_TROPHY, 0, 2};
    ctr_win_logic.checks[1] = (AP_WinLogicCheck){35216609, AP_WL_KIND_CTR, 0, 1};
    ctr_win_logic.checks[2] = (AP_WinLogicCheck){35216620, AP_WL_KIND_SAPPHIRE, 0, 3};
    ctr_win_logic.checks[3] = (AP_WinLogicCheck){35216640, AP_WL_KIND_HINT, 0, 0};
    pads[0].lap_location = 103;
    pads[1].trophy_location = 115;
    pads[1].legs[2].track_pad = 7;
    strcpy(pads[1].room_title, "GREEN GEM CUP");
    checked_code = 0; absent_code = 0;
    ap_tracker.checks_page = ap_tracker.checks_detail = 0;
    pads[0].mode_count = 2;
    pads[0].first_race_rule = 1;
    pads[0].modes[0] = AP_CONTENT_MODE_TROPHY;
    pads[0].modes[1] = AP_CONTENT_MODE_CTR;
    capture(prefix, "tw1-checks");
    pads[0].modes[0] = AP_CONTENT_MODE_CTR;
    pads[0].modes[1] = AP_CONTENT_MODE_TROPHY;
    capture(prefix, "tw1-shuffled-ctr-first");
    pads[0].modes[0] = AP_CONTENT_MODE_TROPHY;
    pads[0].modes[1] = AP_CONTENT_MODE_CTR;
    pads[0].racer_lock = -1;
    held_keys = 4; held_trophies = 4;
    fixture_track_open = 1;
    capture(prefix, "tw1-stage2");
    held_stage2 = 3;
    checked_code = pads[0].trophy_location;
    capture(prefix, "tw1-open");
    fixture_track_open = 0;
    *n = (AP_TrackerNode){.kind = 3, .physical = -1, .title = "N. OXIDE"};
    ap_tracker.hub = 0;
    ap_tracker.checks_page = 1;
    fixture_oxide_lock = 1;
    capture(prefix, "tw1-oxide");
    fixture_oxide_lock = 0;
    ap_tracker.hub = 3;
    ctr_cfg.itemsanity = 1;
    checked_code = 35016001;
    ap_tracker.tab = AP_TRACKER_TAB_ITEMS;
    capture_panel(prefix, "tw1-items", AP_TrackerDrawListTab);
    checked_code = 35025000;
    absent_code = 35025005;
    ap_tracker.tab = AP_TRACKER_TAB_RACERS;
    capture_panel(prefix, "tw1-racers", AP_TrackerDrawListTab);
    ap_tracker.tab = AP_TRACKER_TAB_HINTS;
    capture_panel(prefix, "hints", AP_TrackerDrawListTab);
    ap_tracker.tab = AP_TRACKER_TAB_WUMPA;
    capture_panel(prefix, "wumpa-routes", AP_TrackerDrawListTab);
    ctr_wumpa_shop.state = AP_WUMPA_SHOP_VALID;
    ctr_wumpa_shop.slots = 4;
    strings[0] = "GLACIER PARK";
    int hub = AP_WumpaShopHubOfLevel(GEM_STONE_VALLEY + ap_tracker.hub);
    for (int i = 0; i < 4; ++i) ctr_wumpa_shop.slot[hub][i].code = 35017000 + i;
    ctr_win_logic.check_count = 1;
    ctr_win_logic.nodes[1] = (AP_WinLogicNode){AP_WL_T_REQ, 2, 5, 0};
    ctr_win_logic.checks[0] = (AP_WinLogicCheck){35017002, AP_WL_KIND_HINT, 0, 1};
    checked_code = 35017003;
    capture_panel(prefix, "tw1-shop", AP_TrackerDrawShop);
}
static void partial_and_pickup_tests(void) {
    AP_TrackerNode n = {.physical = 7};
    AP_TrackerRewards rows;
    pads[0].occupied = 1;
    pads[0].physical = 7;
    pads[0].rung_locations[0] = 103;
    pads[0].box_count = 2;
    pads[0].box_spots = 1;
    pads[0].box_number[0] = 13;
    pads[0].box_number[1] = 21;
    pads[0].box_locations[0] = 106;
    pads[0].box_locations[1] = 108;
    pads[0].letter_locations[0] = 111;
    pads[0].letter_glyphs[0] = 'X';
    pads[0].crystal_count = 1;
    pads[0].crystal_locations[0] = 112;
    checked_code = 106;
    AP_TrackerRewardsBuild(&n, 0, &rows);
    assert(rows.count == 5);
    assert(!strcmp(rows.rows[1].name, "CRYSTAL 1"));
    assert(!strcmp(rows.rows[2].name, "LETTER X"));
    assert(!strcmp(rows.rows[3].name, "ITEM BOX 13"));
    assert(!strcmp(rows.rows[4].name, "ITEM BOX 21"));
    AP_TrackerCheckCount total = AP_TrackerNodeChecks(&n);
    assert(AP_TrackerCheckNodeState(total, 0) == AP_TRACKER_NODE_IN);
    assert(AP_TrackerCheckNodeState(total, 1) == AP_TRACKER_NODE_PARTIAL);
    /* A closed pad is never green. Pad 7 is closed: 103 and 112 are in logic
     * (a shared check, or an own-track check reached through a cup), 106 is
     * done, 108 and 111 are out. */
    assert(!AP_TrackerNodeOpen(&n));
    assert(AP_TrackerNodeState(AP_TrackerNodeOpen(&n), total, 0) == AP_TRACKER_NODE_OUT);
    assert(AP_TrackerNodeState(AP_TrackerNodeOpen(&n), total, 1) == AP_TRACKER_NODE_OUT);
    /* Every check collected: DONE. No checks: EMPTY. */
    { AP_TrackerCheckCount all = {.total = 5, .done = 5}, none = {0}, unk = {.total = 2, .unknown = 2};
      assert(AP_TrackerNodeState(0, all, 0) == AP_TRACKER_NODE_DONE);
      assert(AP_TrackerNodeState(0, none, 0) == AP_TRACKER_NODE_EMPTY);
      assert(AP_TrackerNodeState(0, unk, 0) == AP_TRACKER_NODE_OUT);
      assert(AP_TrackerNodeState(1, unk, 0) == AP_TRACKER_NODE_UNKNOWN); }
    /* An open node keeps its colour. Cup pad 100 is open and carries one leg
     * track check (103) in logic, so the cup dot is green. */
    n.physical = 100; n.kind = 2;
    assert(AP_TrackerNodeOpen(&n));
    total = AP_TrackerNodeChecks(&n);
    expect(&total, 1, 0, 1, 0, 0);
    assert(AP_TrackerNodeState(AP_TrackerNodeOpen(&n), total, 0) == AP_TRACKER_NODE_IN);
    n.physical = 7; n.kind = 0;

    strcpy(pads[1].room_title, "YELLOW GEM CUP");
    pads[1].cup = 1;
    pads[1].physical = 100;
    pads[1].trophy_location = 115;
    for (int i = 0; i < AP_CONTENT_CUP_LEGS; ++i) pads[1].legs[i].track_pad = -1;
    pads[1].legs[2].track_pad = 7;
    strcpy(pads[1].legs[2].track_id, "retail:7");
    char route[128] = "";
    AP_TrackerCupRoute(&pads[0], 0, route, sizeof route);
    assert(!strcmp(route, "SOME SHARED CHECKS VIA YELLOW GEM CUP, LEG 3"));
    AP_TrackerCupRoute(&pads[0], 103, route, sizeof route);
    assert(!strcmp(route, "VIA YELLOW GEM CUP, LEG 3"));
    fixture_track_open = 1;
    route[0] = '\0';
    AP_TrackerCupRoute(&pads[0], 103, route, sizeof route);
    assert(!strcmp(route, "VIA YELLOW GEM CUP, LEG 3"));
    fixture_track_open = 0;
    strcpy(route, "UNCHANGED");
    AP_TrackerCupRoute(&pads[0], 106, route, sizeof route);
    assert(!strcmp(route, "UNCHANGED")); // A box is not one of the shared reward rows.
    pads[1].trophy_location = 114;
    AP_TrackerCupRoute(&pads[0], 0, route, sizeof route);
    assert(!strcmp(route, "SHARED CHECK STATES INCLUDE ANY ROUTE"));
    route[0] = '\0';
    AP_TrackerCupRoute(&pads[0], 103, route, sizeof route);
    assert(!route[0]);
    assert(AP_TrackerCupBoxesInLogic(&pads[1]) == 0);
    checked_code = 0;
    assert(AP_TrackerCupBoxesInLogic(&pads[1]) == 1);

    /* R2 Coco Park: the standalone pad is locked, the shared race rewards
     * are done, and the only remaining in-logic check is a crate or fruit. */
    strcpy(pads[1].room_title, "PURPLE GEM CUP");
    pads[1].legs[2].track_pad = -1;
    pads[1].legs[0].track_pad = 7;
    pads[0].wumpa_location = 0;
    checked_code = 103;
    const int slots[] = {15, 2, 9};
    for (int family = 0; family < 3; ++family) {
        pending_sanity_code = sanity.locations[family][slots[family]] = 118 + 3 * family;
        cup_sanity_route = 1;
        pads[1].trophy_location = 115;
        assert(!AP_ContentPadOpen(&pads[0]));
        total = AP_TrackerNodeChecks(&n);
        expect(&total, 2, 1, 1, 0, 0);
        assert(AP_TrackerCheckNodeState(total, 0) == AP_TRACKER_NODE_IN);
        strcpy(route, "THIS PAD'S RACE MODES");
        AP_TrackerCupRoute(&pads[0], 0, route, sizeof route);
        assert(!strcmp(route, "SOME SHARED CHECKS VIA PURPLE GEM CUP, LEG 1"));
        ctr_cfg.stats_mode = AP_CAP_MODE_PER_CHARACTER;
        stat_gated_code = pending_sanity_code;
        AP_TrackerCupRoute(&pads[0], 0, route, sizeof route);
        assert(!strcmp(route, "SHARED CHECK STATES INCLUDE ANY ROUTE"));
        ctr_cfg.stats_mode = 0;
        stat_gated_code = 0;
        cup_sanity_route = 0;
        AP_TrackerCupRoute(&pads[0], 0, route, sizeof route);
        assert(!strcmp(route, "SHARED CHECK STATES INCLUDE ANY ROUTE"));
        sanity.locations[family][slots[family]] = 0;
    }
    pending_sanity_code = 0;
    strcpy(route, "THIS PAD'S RACE MODES");
    AP_TrackerCupRoute(&pads[0], 0, route, sizeof route);
    assert(!strcmp(route, "THIS PAD'S RACE MODES"));

    memset(pads, 0, sizeof pads);
    strcpy(pads[0].track_id, "retail:7");
    checked_code = 0;
    puts("tracker parity: cup route, partial colour, sparse box labels, crystals, letters and cup box logic pass");
}

static void activity_reason_tests(void) {
    AP_TrackerNode node = {.physical = 7};
    ctr_content_pad pad = {
        .keys = 4, .has_rule = 1, .rule_count = 4, .rule_mask = 1,
        .has_stage2 = 1, .stage2_count = 3, .stage2_mask = 1u << 9
    };
    char line[160];
    ap_tracker.hub = 3;
    held_keys = 2; held_trophies = 2; held_stage2 = 1;
    AP_TrackerActivityReason(&node, &pad, AP_PADACT_LOCK_HUB, line, sizeof line);
    assert(!strcmp(line, "2 OF 4 Keys"));
    AP_TrackerActivityReason(&node, &pad, AP_PADACT_LOCK_PAD, line, sizeof line);
    assert(!strcmp(line, "2 OF 4 Trophies"));
    pad.rule_mask = 0x01f0u;
    pad.rule_distinct = 1;
    node.kind = 2;
    AP_TrackerActivityReason(&node, &pad, AP_PADACT_LOCK_PAD, line, sizeof line);
    assert(!strcmp(line, "2 OF 4 Any CTR Tokens, DIFFERENT COLOURS"));
    node.kind = 0;
    AP_TrackerActivityReason(&node, &pad, AP_PADACT_LOCK_STAGE2, line, sizeof line);
    assert(!strcmp(line, "1 OF 3 Red Gems"));
    node.kind = 3;
    AP_TrackerActivityReason(&node, NULL, AP_PADACT_LOCK_BOSS, line, sizeof line);
    assert(!strcmp(line, "2 OF 8 Trophies"));
    ap_tracker.hub = 0;
    held_keys = 0;
    int mask = AP_PADACT_BIT(AP_PADACT_LOCK_HUB) | AP_PADACT_BIT(AP_PADACT_LOCK_BOSS);
    assert(AP_TrackerActivityDetails(&node, NULL, mask, line, sizeof line) == 4);
    assert(!strcmp(line, "0 OF 1 Key\rFINAL CHALLENGE\rNEEDS 4 RELICS\rNEEDS 2 GEMS"));
    node.kind = 0;
    pad.occupied = 1;
    pad.mode_count = 2;
    pad.first_race_rule = 1;
    pad.modes[0] = AP_CONTENT_MODE_TROPHY;
    pad.modes[1] = AP_CONTENT_MODE_CTR;
    pad.trophy_location = 123;
    pad.ctr_location = 124;
    pad.racer_lock = 6;
    held_keys = 2;
    const char *label = AP_TrackerChecksGate(&node, &pad, line, sizeof line);
    assert(!strcmp(label, "PAD LOCKED"));
    assert(!strcmp(line, "2 OF 4 Any CTR Tokens, DIFFERENT COLOURS\r2 OF 4 Keys\rNEEDS RACER POLAR\r"
        "STAGE 2   1 OF 3 Red Gems\rWIN TROPHY RACE FIRST"));
    pad.modes[0] = AP_CONTENT_MODE_CTR;
    pad.modes[1] = AP_CONTENT_MODE_TROPHY;
    label = AP_TrackerChecksGate(&node, &pad, line, sizeof line);
    assert(!strcmp(label, "PAD LOCKED") && strstr(line, "WIN CTR CHALLENGE FIRST"));
    AP_TrackerActivityReason(&node, &pad, AP_PADACT_LOCK_TROPHY, line, sizeof line);
    assert(!strcmp(line, "WIN CTR CHALLENGE FIRST"));
    pad.ctr_first = 1;
    pad.modes[1] = AP_CONTENT_MODE_RELIC;
    label = AP_TrackerChecksGate(&node, &pad, line, sizeof line);
    assert(!strcmp(label, "PAD LOCKED") && strstr(line, "PLACE FIRST IN CTR CHALLENGE"));
    AP_TrackerActivityReason(&node, &pad, AP_PADACT_LOCK_CTRCHAL, line, sizeof line);
    assert(!strcmp(line, "PLACE FIRST IN CTR CHALLENGE"));
    pad.ctr_first = 0;
    pad.modes[0] = AP_CONTENT_MODE_TROPHY;
    pad.modes[1] = AP_CONTENT_MODE_CTR;
    pad.racer_lock = -1;
    held_keys = held_trophies = 4;
    label = AP_TrackerChecksGate(&node, &pad, line, sizeof line);
    assert(!strcmp(label, "STAGE 2 LOCKED"));
    assert(!strcmp(line, "1 OF 3 Red Gems\rWIN TROPHY RACE FIRST"));
    held_stage2 = 3;
    label = AP_TrackerChecksGate(&node, &pad, line, sizeof line);
    assert(!strcmp(label, "LATER MODES LOCKED") && !strcmp(line, "WIN TROPHY RACE FIRST"));
    checked_code = 123;
    assert(!AP_TrackerChecksGate(&node, &pad, line, sizeof line));
    fixture_missing_pad = node.physical;
    label = AP_TrackerChecksGate(&node, &pad, line, sizeof line);
    assert(!strcmp(label, "PAD LOCKED") && !strcmp(line, AP_PadActivityReasonName(AP_PADACT_LOCK_CONTENT)));
    node.physical = fixture_missing_pad = 100;
    node.kind = 2;
    pad.cup = 1;
    label = AP_TrackerChecksGate(&node, &pad, line, sizeof line);
    assert(!strcmp(label, "PAD LOCKED") && !strcmp(line, AP_PadActivityReasonName(AP_PADACT_LOCK_CONTENT)));
    fixture_missing_pad = -1;
    node.physical = -1;
    node.kind = 3;
    fixture_oxide_lock = 1;
    ap_tracker.checks_page = 0;
    label = AP_TrackerChecksGate(&node, NULL, line, sizeof line);
    assert(!strcmp(label, "BOSS LOCKED") && !strcmp(line, "WUMPA BANKED 1200/2500"));
    ap_tracker.checks_page = 1;
    label = AP_TrackerChecksGate(&node, NULL, line, sizeof line);
    assert(!strcmp(label, "BOSS LOCKED") && strstr(line, "WIN OXIDE'S FIRST CHALLENGE") &&
        strstr(line, "NEEDS FINAL TRACK FILES"));
    fixture_oxide_lock = 0;
    checked_code = 0;
    held_keys = 0;
    held_trophies = held_stage2 = 0;
}

static void logic_reason_tests(void) {
    AP_WinLogic *wl = &ctr_win_logic;
    AP_WinLogicEnv env = AP_LocationLogicEnv();
    char reason[160];
    const long code = 35216609L;
    wl->state = AP_WL_VALID;
    wl->node_count = 6;
    wl->region_count = 1;
    wl->check_count = 2;
    wl->checks[0] = (AP_WinLogicCheck){code, AP_WL_KIND_CTR, 0, 1};
    wl->checks[1] = (AP_WinLogicCheck){code + 1, AP_WL_KIND_HINT, 0, 5};
    wl->nodes[0] = (AP_WinLogicNode){AP_WL_T_TRUE};
    wl->nodes[1] = (AP_WinLogicNode){AP_WL_T_CAP, 2, -1, 0};
    held_boosts = 1;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "NEEDS 2 BOOSTS"));
    env.boost_mode = 2;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "NEEDS A DRIVEABLE RACER WITH 2 BOOSTS"));
    held_boosts = 2;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!reason[0]);
    wl->nodes[1].b = 6;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "UNLOCK POLAR"));
    wl->nodes[1] = (AP_WinLogicNode){AP_WL_T_STATCAP, 2, -1, 2};
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "CRASH NEEDS SPEED, ACCEL AND TURNING UPGRADES"));
    held_speed = 1;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "CRASH NEEDS ACCEL AND TURNING UPGRADES"));
    wl->nodes[1].b = 0;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "CRASH NEEDS ACCEL AND TURNING UPGRADES"));
    held_speed = 0;
    wl->nodes[1] = (AP_WinLogicNode){AP_WL_T_ITEMS_SUM, 1, 0, 1};
    wl->ids[0] = AP_WL_UNLOCK_ITEM[6];
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "UNLOCK POLAR"));
    {
        // One playable racer of the room, then one who is only a rival.
        const long items[] = {35150000L, 35190000L};
        const char *names[AP_CUSTOM_RACER_FIRST + 2];
        AP_WinLogicEnv room = env;
        memcpy(names, AP_TRACKER_RACER_NAME, AP_CUSTOM_RACER_FIRST * sizeof names[0]);
        names[AP_CUSTOM_RACER_FIRST] = "VELO";
        names[AP_CUSTOM_RACER_FIRST + 1] = "TIGER";
        room.custom_racer_item = items;
        room.custom_racers = room.custom_rivals = 1;
        wl->ids[0] = items[0] + AP_CUSTOM_RACER_ITEM_UNLOCK;
        AP_TrackerLogicReason(wl, &room, code, names, NULL, reason, sizeof reason);
        assert(!strcmp(reason, "UNLOCK VELO"));
        wl->ids[0] = items[1] + AP_CUSTOM_RACER_ITEM_RIVAL;
        AP_TrackerLogicReason(wl, &room, code, names, NULL, reason, sizeof reason);
        assert(!strcmp(reason, "NEEDS RIVAL: TIGER"));
    }
    wl->ids[0] = 35010000L + AP_TIZI_MASK_ITEM_INDEX;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "NEEDS MASK"));
    const int64_t letters[] = {35012600L, 35012601L, 35012602L};
    wl->ids[0] = (long)letters[0]; wl->ids[1] = (long)letters[2];
    wl->nodes[1] = (AP_WinLogicNode){AP_WL_T_ITEMS_DISTINCT, 2, 0, 2};
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, letters, reason, sizeof reason);
    assert(!strcmp(reason, "0 OF 2 CTR LETTER ITEMS"));

    wl->nodes[2] = (AP_WinLogicNode){AP_WL_T_REQ, 1, 4, 0};
    wl->nodes[3] = (AP_WinLogicNode){AP_WL_T_FALSE};
    wl->nodes[4] = (AP_WinLogicNode){AP_WL_T_ANY, 0, 2, 0};
    wl->nodes[5] = (AP_WinLogicNode){AP_WL_T_REF, code, 0, 0};
    wl->kids[0] = 3;
    wl->kids[1] = 2;
    wl->checks[0].rule = 4;
    held_trophies = 2;
    AP_TrackerLogicReason(wl, &env, code + 1, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "ONE ROUTE: 2 OF 4 Trophies"));
    wl->nodes[4].tag = AP_WL_T_ALL;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!strcmp(reason, "2 OF 4 Trophies"));
    env.unreliable = 1;
    AP_TrackerLogicReason(wl, &env, code, AP_TRACKER_RACER_NAME, NULL, reason, sizeof reason);
    assert(!reason[0]);
    held_trophies = held_boosts = 0;
    memset(wl, 0, sizeof *wl);
    puts("tracker explanations: boosts, racer, stats, gates, alternatives, references and unknown state pass");
}

static void reward_tests(void) {
    AP_TrackerNode n={0}; AP_TrackerRewards r;
    n.physical=7; ap_tracker.checks_page=0;
    pads[0].trophy_location=201; pads[0].ctr_location=202;
    for(int i=0;i<3;i++) pads[0].relic_locations[i]=203+i;
    for(int i=0;i<5;i++) pads[0].rung_locations[i]=206+i;
    pads[0].perfect_location=211; pads[0].lap_location=212;
    AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==12 && AP_TrackerChecksDetails(&n)==3);
    assert(!strcmp(r.rows[5].name,"HELD 1ST") && !strcmp(r.rows[10].name,"RELIC RACE PERFECT"));
    absent_code=211; AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==11); absent_code=0;
    /* Older supported plans omit optional families. No invented rows. */
    memset(pads[0].rung_locations,0,sizeof pads[0].rung_locations);
    pads[0].perfect_location=pads[0].lap_location=0;
    AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==5 && AP_TrackerChecksDetails(&n)==2);
    n.kind=2; n.physical=100; pads[1].trophy_location=300; pads[1].sweep_location=301;
    for(int i=0;i<4;i++) { pads[1].legs[i].victory=302+i; pads[1].legs[i].track_pad=-1; }
    strcpy(pads[1].legs[2].room_title,"DISTINCT ROOM TITLE");
    pads[1].legs[2].rungs[0]=310; pads[1].legs[2].lap=311;
    ap_tracker.checks_page=2;
    AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==8);
    assert(r.rows[0].code==300 && r.rows[1].code==301);
    assert(r.rows[4].code==304 && strstr(r.rows[4].name,"LEG 3 WIN: DISTINCT ROOM TITLE"));
    /* Pre-title-field rooms retain their retail title in the leg reward. */
    char *strings[]={"OLD ROOM RETAIL TITLE"}; sdata->lngStrings=strings;
    pads[1].legs[0].retail_id=7;
    AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(strstr(r.rows[2].name,"OLD ROOM RETAIL TITLE"));
    pads[1].legs[0].retail_id=-1;
    ap_tracker.checks_page=1; AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==6);
    /* Shared track rungs are deduplicated by code, never by their label. */
    pads[1].legs[2].track_pad=7; pads[0].rung_locations[0]=310;
    ap_tracker.checks_page=2; AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==8);
    n.kind=3; n.physical=-1; ap_tracker.hub=1; bosses.cup[0]=1;
    AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==8);
    /* A real boss cup (garage pad) whose leg track has a standalone Trophy
     * Race with enabled rungs: the race's held and finish rows belong to that
     * race alone. Cup win, leg lap and the rest stay. Ordinary cup control. */
    {
        int old_phys=pads[1].physical, i, held=0;
        pads[1].legs[2].rungs[0]=0; pads[1].legs[2].lap=330;
        pads[0].rung_locations[0]=331; pads[0].rung_locations[3]=332;
        n.kind=2; n.physical=100; ap_tracker.checks_page=2;
        AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r);
        for(i=0;i<r.count;i++) held|=r.rows[i].code==331 || r.rows[i].code==332;
        assert(held);
        pads[1].physical=AP_CONTENT_GARAGE_CUP_PAD; pads[1].legs[2].rungs[1]=333;
        AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r);
        assert(r.rows[0].code==300 && r.rows[1].code==301);
        for(i=0;i<r.count;i++)
            assert(r.rows[i].code!=331 && r.rows[i].code!=332 && r.rows[i].code!=333);
        assert(r.rows[r.count-1].code==330 && !strcmp(r.rows[r.count-1].name,"COMPLETE ONE LAP"));
        pads[1].physical=old_phys; pads[1].legs[2].rungs[1]=0; pads[1].legs[2].lap=311;
        pads[1].legs[2].rungs[0]=310; pads[0].rung_locations[0]=310; pads[0].rung_locations[3]=0;
        n.kind=3; n.physical=-1;
    }
    bosses.cup[0]=0; bosses.lap[0]=320;
    AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==2 && r.rows[0].code==35011100);
    ap_tracker.hub=0; ap_tracker.checks_page=1; bosses.lap[5]=321;
    AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(r.count==2 && r.rows[0].code==35011105);
    assert(strstr(r.rows[0].name,"FINAL CHALLENGE"));
    absent_code=35011105; bosses.lap[5]=0;
    AP_TrackerRewardsBuild(&n,ap_tracker.checks_page,&r); assert(!r.count && AP_TrackerChecksDetails(&n)==1); absent_code=0;
    /* These are display reads; checked always wins over location logic. */
    AP_TrackerCheckCount c={0}; AP_TrackerCheckSource src={AP_ContentCodeChecked,AP_TrackerChecksLogic};
    checked_code=321; AP_TrackerCheckAdd(&c,321,src); expect(&c,1,1,0,0,0);
    memset(pads[0].rung_locations,0,sizeof pads[0].rung_locations);
    pads[0].trophy_location=pads[0].ctr_location=0;
    memset(pads[0].relic_locations,0,sizeof pads[0].relic_locations);
    memset(pads[1].legs[2].rungs,0,sizeof pads[1].legs[2].rungs);
    pads[1].legs[2].lap=0; pads[1].legs[2].track_pad=-1;
    pads[1].trophy_location=pads[1].sweep_location=0;
    for(int i=0;i<4;i++) pads[1].legs[i].victory=0;
    memset(bosses.lap,0,sizeof bosses.lap);
    puts("tracker rewards: named race families, absent membership, old optional fields, distinct cup legs, shared codes, boss cups and Final Challenge pass");
}
static void report_tests(AP_TrackerNode *node) {
    pads[0].box_count=2; pads[0].box_spots=1;
    pads[0].box_locations[0]=201; pads[0].box_number[0]=14;
    pads[0].box_locations[1]=202; pads[0].box_number[1]=32;
    pads[0].letter_locations[2]=203; pads[0].letter_glyphs[2]='X';
    absent_code=202;
    AP_TrackerReportOpen(node);
    assert(tracker_report.count==7 && tracker_report.picks[0].number==14);
    assert(tracker_report.picks[1].number=='X' && tracker_report.picks[1].code==203);
    assert(tracker_report.picks[2].code==checked_code && tracker_report.picks[4].number==80);
    assert(tracker_report.picks[5].number==2 && tracker_report.picks[6].number==32);
    AP_TrackerReportInput(BTN_UP); assert(tracker_report.index==6);
    AP_TrackerReportInput(BTN_LEFT); assert(tracker_report.index==5);
    AP_TrackerReportInput(BTN_RIGHT); assert(tracker_report.index==6);
    AP_TrackerReportInput(BTN_DOWN); assert(tracker_report.index==0);
    AP_TrackerReportInput(BTN_R1); assert(tracker_report.index==1);
    AP_TrackerReportInput(BTN_L1); assert(tracker_report.index==0);
    AP_TrackerReportInput(BTN_DOWN);
    AP_TrackerReportInput(BTN_CROSS);
    AP_TrackerReportInput(BTN_UP); assert(tracker_report.reason==3);
    AP_TrackerReportInput(BTN_UP); assert(tracker_report.reason==2);
    AP_TrackerReportInput(BTN_CIRCLE);
    AP_TrackerReportInput(BTN_CROSS);
    assert(tracker_report.stage==REPORT_CONFIRM && !submitted);
    AP_TrackerReportInput(BTN_SQUARE|BTN_TRIANGLE);
    assert(tracker_report.stage==REPORT_REASON && !submitted);
    AP_TrackerReportInput(BTN_CROSS);
    ++room_revision;
    AP_TrackerReportInput(BTN_SQUARE);
    assert(tracker_report.stage==REPORT_CLOSED && !submitted);
    for (accept_report=0;accept_report<2;++accept_report) {
        AP_TrackerReportOpen(node);
        AP_TrackerReportInput(BTN_DOWN);
        AP_TrackerReportInput(BTN_CROSS);
        AP_TrackerReportInput(BTN_DOWN);
        AP_TrackerReportInput(BTN_CROSS);
        AP_TrackerReportInput(BTN_SQUARE);
        AP_TrackerReportInput(BTN_SQUARE);
        assert(submitted==1+accept_report && reported_code==203 && reported_reason==2);
        assert(tracker_report.stage==(accept_report?REPORT_QUEUED:REPORT_FAILED));
        AP_TrackerReportInput(BTN_START);
        assert(!tracker_report.stage);
    }
    pads[0].box_count=pads[0].box_spots=0;
    pads[0].box_locations[0]=pads[0].box_locations[1]=pads[0].letter_locations[2]=0;
    pads[0].letter_glyphs[2]=0; absent_code=0;
    for (int i=0;i<6;++i) sanity.locations[2][i]=301+i;
    AP_TrackerReportOpen(node);
    AP_TrackerReportInput(BTN_R1); assert(tracker_report.index==10);
    AP_TrackerReportInput(BTN_L1); assert(tracker_report.index==0);
    for (int i=0;i<6;++i) sanity.locations[2][i]=0;
    tracker_report.stage=REPORT_CLOSED;
    puts("tracker logic reports: five families, sparse IDs, explicit confirmation, cancel, stale room and queue result pass");
}

int main(int argc,char **argv) {
    AP_TrackerNode node={0}; AP_TrackerCheckCount rows[AP_TRACKER_PICKUP_ROWS + AP_TRACKER_SHARED_ROWS];
    char title[160],route[256];
    char *strings[] = {"PAPU'S PYRAMID", "LOST RUINS"};
    sdata->lngStrings = strings;
    data.metaDataLEV[THE_LOST_RUINS].name_LNG = 1;
    AP_TrackerRouteText(5, 2, route, sizeof route);
    assert(!strcmp(route, "LOST RUINS  /  PAPU'S PYRAMID PAD  /  YELLOW GEM CUP  /  LEG 2 OF 4"));
    data.metaDataLEV[THE_LOST_RUINS].name_LNG = 0;
    assert(AP_TrackerListPages(-1)==1 && AP_TrackerListPages(6)==1 && AP_TrackerListPages(7)==2);
    wumpa_mark_test();
    cup_card_test();
    node.physical=7; strcpy(node.title,"ROO'S TUBES");
    strcpy(pads[0].track_id,"retail:7"); strcpy(pads[0].room_title,"ROO'S TUBES");
    pads[0].wumpa_modes=1; pads[0].wumpa_location=100;
    /* Sparse selected ordinals, deliberately unrelated to the LEV totals. */
    sanity.counts[0]=80;
    sanity.locations[0][0]=102; sanity.locations[0][2]=103; sanity.locations[0][79]=104;
    sanity.locations[1][1]=105; sanity.locations[2][31]=106;
    checked_code=102;
    report_tests(&node);
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],1,0,1,0,0); expect(&rows[1],3,1,1,0,1);
    expect(&rows[2],1,0,0,1,0); expect(&rows[3],1,0,1,0,0);
    checked_code=100;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],1,1,0,0,0);
    families.wumpa=1; families.wumpa_global=107;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],1,0,0,0,1);
    pads[0].wumpa_modes=0;
    shared_pending=1;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],0,0,0,0,0);
    expect(&rows[4],1,0,0,0,1);
    shared_pending=0;
    families.wumpa=2;
    /* Cup-only track, no standalone pad. Every leg gets its own counts. */
    node.physical=100; pads[1].cup=1;
    for(int i=0;i<4;i++) { pads[1].legs[i].track_pad=-1; pads[1].legs[i].retail_id=-1; }
    strcpy(pads[1].legs[2].track_id,"retail:7"); pads[1].legs[2].wumpa=100;
    ap_tracker.checks_page=2;
    shared_pending=1;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],1,1,0,0,0); expect(&rows[1],3,0,1,1,1);
    expect(&rows[4],1,0,0,0,1);
    assert(strstr(route,"RACE 3 OF 4") && AP_TrackerChecksPages(&node)==4);
    /* A cup-only custom leg keeps the accepted room title, not its package name. */
    strcpy(pads[1].legs[2].room_title,"CRASH COVE (CUSTOM)");
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    assert(!strcmp(title,"CRASH COVE (CUSTOM)"));
    AP_TrackerReportOpen(&node);
    assert(tracker_report.count==5 && !strcmp(tracker_report.title,title));
    tracker_report.stage=REPORT_CLOSED;
    pads[1].legs[2].room_title[0]=0;
    ap_tracker.checks_page=1;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],0,0,0,0,0); expect(&rows[1],0,0,0,0,0);
    expect(&rows[4],0,0,0,0,0);
    shared_pending=0;
    /* Ripper Roo's garage has no physical track pad. */
    node.kind=3; node.physical=-1; ap_tracker.hub=1; ap_tracker.checks_page=0;
    strcpy(node.title,"RIPPER ROO"); bosses.wumpa[0]=100;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],1,1,0,0,0); expect(&rows[1],3,0,1,1,1);
    assert(strstr(route,"BOSS RACE"));
    AP_TrackerReportOpen(&node);
    assert(tracker_report.count==5 && tracker_report.picks[4].code==106);
    tracker_report.stage=REPORT_CLOSED;
    bosses.cup[0]=1; ap_tracker.checks_page=2;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],1,1,0,0,0); assert(AP_TrackerChecksPages(&node)==4);
    bosses.cup[0]=0; ap_tracker.hub=0; ap_tracker.checks_page=1; bosses.wumpa[5]=108;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    expect(&rows[0],1,0,0,1,0); assert(strstr(route,"REMATCH"));
    /* Zero locations and null records are absent rather than complete. */
    memset(&sanity,0,sizeof sanity); bosses.wumpa[5]=0;
    AP_TrackerChecksBuild(&node,ap_tracker.checks_page,rows,title,sizeof title,route,sizeof route);
    for(int i=0;i<4;i++) expect(&rows[i],0,0,0,0,0);
    puts("tracker checks: production track, cup-only legs, boss, boss cup, rematch, sparse ordinals, done and unknown pass");
    reward_tests();
    if(argc==3) pictures(argv[1],argv[2]);
    else {
        partial_and_pickup_tests();
        activity_reason_tests();
        logic_reason_tests();
        marker_tests();
    }
    return 0;
}
