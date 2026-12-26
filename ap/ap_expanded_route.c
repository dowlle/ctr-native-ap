// AP route adapter for an Expanded host (0.4.0 private pilot, EX3). See
// ap_expanded_route.h. Every decision below calls an existing AP plan helper;
// this file only carries the route value and checks that a result belongs to it.
#ifdef CTR_AP
#include "ap_expanded_route.h"
#include "ap_content_modes.h"
#include "ap_pad_state.h"
#include "ap_lettersanity.h"
#include "ap_progression_ids.h"
#include "ap_cortex_track.h"
#include "ap_boss_venue.h"
#include "ap_arena_content.h"
#include "ap_win_logic.h"
#include "ap_seedcfg.h"
#include "ap_boss_won_flags.h"
#include "ap_oxide_encounter.h"
#include "ap_relic_goal.h"
#include "ap_expanded_venue.h"
#include <stdio.h>
#include <string.h>

#define AP_XROUTE_SANITY_CAP 320 /* as AP_SanityPadPending */
#define AP_XROUTE_FIRST_BOSS_HUB 26 /* N. Sanity Beach, garage 0 */
#define AP_XROUTE_OXIDE_HUB 25      /* Gem Stone Valley */
#define AP_XROUTE_OXIDE_STATION 13
#define AP_XROUTE_OXIDE_FIRST_CODE 35011104
#define AP_XROUTE_OXIDE_FINAL_CODE 35011105

static int ap_xroute_racer_met(const ap_xroute_io *io, const ctr_content_pad *pad)
{
    return pad->racer_lock < 0 || (io->racer_unlocked && io->racer_unlocked(pad->racer_lock));
}

// The pad's ordinary pickup checks (AP_SanityPadPending) and the host's shared
// ones, as AP_ContentPadPlainLeft.
int ap_xroute_plain_left(const ap_xroute_io *io, const ctr_content_pad *pad)
{
    int64_t codes[AP_XROUTE_SANITY_CAP];
    for (int family = 0; family < 3; ++family) {
        const int n = ap_content_plan_sanity_pad(pad->physical, family, codes, AP_XROUTE_SANITY_CAP);
        for (int i = 0; i < n; ++i) if (!io->checked(codes[i])) return 1;
    }
    return io->plain_left ? io->plain_left(pad) != 0 : 0;
}

// Unchecked codes behind a cup pad, the set AP_PadState's cup branch reads:
// the cup's Win, sweep and leg victories, every leg track's lap, Wumpa, rungs
// and boxes (openOnly 0, as AP_PadUncollectedGlowBits), and the pad's
// ordinary pickup checks (AP_SanityPadPending).
static int ap_xroute_cup_unchecked(const ap_xroute_io *io, const ctr_content_pad *pad)
{
    int64_t codes[6];
    int slots[6], i, n, left = 0;
    ap_content_cup_track_check rows[AP_CONTENT_CUP_TRACK_CHECKS];
    n = ap_content_cup_codes(pad, codes, slots);
    for (i = 0; i < n; ++i) left += !io->checked(codes[i]);
    n = ap_content_cup_track_checks(pad, ap_content_plan_pad, rows);
    for (i = 0; i < n; ++i) left += !io->checked(rows[i].code);
    return left + ap_xroute_plain_left(io, pad);
}

// The completion check, every crystal check and the pad's ordinary ones.
static int ap_xroute_arena_unchecked(const ap_xroute_io *io, const ctr_content_pad *pad)
{
    int left = !io->checked(pad->trophy_location);
    for (int i = 0; i < pad->crystal_count; ++i) left += !io->checked(pad->crystal_locations[i]);
    return left + ap_xroute_plain_left(io, pad);
}

static int ap_xroute_arena_ok(const ap_xroute_io *io, const ctr_content_pad *pad)
{
    return io->arenas && AP_ArenaName(pad->retail_id) && pad->trophy_location > 0 && pad->target == 20 &&
           pad->time_limit_ticks > 0 && (pad->crystal_count == 0 || pad->crystal_count == 20);
}

static int ap_xroute_garage_met(const ap_xroute_io *io, const ctr_content_bosses *b, int garage);

static int ap_xroute_state_of(const ap_xroute_io *io, const ctr_content_pad *pad)
{
    if (pad->physical >= AP_CONTENT_GARAGE_CUP_PAD) {
        // Without the engine's own answer the garage opens on its requirement.
        int garage = pad->physical - AP_CONTENT_GARAGE_CUP_PAD;
        if (garage >= AP_BOSS_VENUE_GARAGES) return 1;
        if (io->garage_open ? io->garage_open(garage) != 1
                            : !io->may_load || io->may_load(pad->physical) != 1 ||
                              !ap_xroute_garage_met(io, ap_content_plan_bosses(), garage)) return 1;
    } else if (!io->may_load || io->may_load(pad->physical) != 1) return 1;
    const int open = ap_content_pad_open(pad, io->counts) && ap_xroute_racer_met(io, pad);
    if (!open) return 1; // AP_PadState asks AP_ContentPadOpen before anything else
    if (pad->crystal) return AP_PadStateDecide(0, 1, 1, 0, 1, ap_xroute_arena_unchecked(io, pad), 0);
    if (pad->cup)        // reduced lifecycle of ap_pad_state.h: open while a check is left
        return AP_PadStateDecide(0, 1, 1, 0, 1, ap_xroute_cup_unchecked(io, pad), 0);
    return ap_content_track_pad_state(pad, io->counts, io->checked, ap_xroute_plain_left(io, pad));
}

static int ap_xroute_io_ok(const ap_xroute_io *io)
{
    return io && io->counts && io->checked;
}

static int ap_xroute_custom_host(const ap_xroute_io *io, int source)
{
    return source >= 0 && io->custom_host ? io->custom_host(source) : -1;
}

static int ap_xroute_pad_host(const ap_xroute_io *io, const ctr_content_pad *pad, int mode)
{
    return pad->retail_id >= 0 ? pad->retail_id : ap_xroute_custom_host(io, ap_xvenue_pad_source(pad, mode));
}

static int ap_xroute_leg_host(const ap_xroute_io *io, const ctr_content_leg *leg)
{
    return leg->retail_id >= 0 ? leg->retail_id : ap_xroute_custom_host(io, ap_xvenue_leg_source(leg));
}

static int ap_xroute_garage_host(const ap_xroute_io *io, const ctr_content_bosses *b, int garage)
{
    return b->venue_package[garage] < 0 && !b->venue_cortex[garage] ? b->venues[garage]
               : ap_xroute_custom_host(io, ap_xvenue_garage_source(garage));
}

void ap_xroute_session_init(ap_xroute_session *s)
{
    // Like plan binding, session initialization runs on the game thread.
    static uint64_t generation;
    if (!s) return;
    memset(s, 0, sizeof *s);
    if (++generation == 0) ++generation;
    s->session_id = generation;
    AP_CupSweepReset(&s->sweep);
}

int ap_xroute_pad_state(const ap_xroute_io *io, int physical)
{
    const ctr_content_pad *pad;
    if (!ap_content_plan_present()) return 0;
    if (!ap_xroute_io_ok(io) || !ap_content_plan_active()) return 1;
    pad = ap_content_plan_pad(physical);
    if (!pad || !pad->occupied) return 5;
    if (pad->crystal && !ap_xroute_arena_ok(io, pad)) return 1;
    return ap_xroute_state_of(io, pad);
}

static uint32_t ap_xroute_new_attempt(ap_xroute_session *s)
{
    if (++s->next_attempt == 0) ++s->next_attempt;
    return s->next_attempt;
}

static void ap_xroute_copy(char dst[65], const char src[65])
{
    memcpy(dst, src, 65);
    dst[64] = 0;
}

int ap_xroute_enter(ap_xroute_session *s, const ap_xroute_io *io, int physical, int mode, ap_xroute *out)
{
    const ctr_content_pad *pad;
    ap_xroute r;
    int state;
    if (!s || !out || !ap_xroute_io_ok(io)) return AP_XROUTE_E_ARG;
    memset(out, 0, sizeof *out);
    if (!ap_content_plan_active()) return AP_XROUTE_E_NO_PLAN;
    pad = ap_content_plan_pad(physical);
    if (!pad || !pad->occupied) return AP_XROUTE_E_NO_PAD;
    if (s->active) {
        if (!ap_xroute_is_live(s, &s->current)) ap_xroute_clear(s);
        else return AP_XROUTE_E_BUSY;
    }
    if (pad->hub < 25 || pad->hub > 29 || (pad->crystal && !ap_xroute_arena_ok(io, pad))) return AP_XROUTE_E_KIND;
    if (pad->cup || pad->crystal ? mode != -1 : ap_content_mode_slot(pad, mode) < 0) return AP_XROUTE_E_KIND;
    state = ap_xroute_state_of(io, pad);
    if (state == 1) return AP_XROUTE_E_LOCKED;
    /* A finished check is not an entry gate. The host can replay an open
     * event. Keep the actual mode gate below, including for a pad whose
     * only remaining checks belong to a later stage. */
    if ((state == 3 || state == 5) && !io->allow_replay) return AP_XROUTE_E_DONE;
    if (!pad->cup && !pad->crystal && !ap_content_mode_open(pad, mode, io->counts, io->checked)) return AP_XROUTE_E_LOCKED;

    memset(&r, 0, sizeof r);
    r.room_identity = ap_content_plan_room_identity();
    r.session_id = s->session_id;
    r.plan_epoch = ap_content_plan_epoch();
    r.physical = physical;
    r.hub = pad->hub;
    ap_xroute_copy(r.entry_id, pad->entry_id);
    if (pad->cup) {
        r.kind = AP_XROUTE_CUP_LEG;
        r.mode = -1;
        r.leg = 0;
        // Expanded selects the four-boss roster from cup ID 4. A shuffled
        // Purple Gem Cup keeps its field even on an ordinary race pad.
        r.engine_cup = pad->gem_cup == 104 ? 4 : 0;
        r.garage = physical >= AP_CONTENT_GARAGE_CUP_PAD ? physical - AP_CONTENT_GARAGE_CUP_PAD : -1;
        r.host_level = ap_xroute_leg_host(io, &pad->legs[0]);
        if (r.host_level < 0) return AP_XROUTE_E_LOCKED;
        r.laps = pad->legs[0].laps;
        r.route_code = pad->trophy_location;
        ap_xroute_copy(r.track_id, pad->legs[0].track_id);
        AP_CupSweepEnter(&s->sweep, 0);
        AP_CupSweepStartLeg(&s->sweep, 0, 0, 1);
    } else if (pad->crystal) {
        r.kind = AP_XROUTE_ARENA;
        r.mode = r.leg = r.engine_cup = r.garage = -1;
        r.host_level = pad->retail_id;
        r.laps = pad->laps;
        r.route_code = pad->trophy_location;
        ap_xroute_copy(r.track_id, pad->track_id);
        AP_CupSweepReset(&s->sweep);
    } else {
        r.kind = AP_XROUTE_STANDALONE;
        r.mode = mode;
        r.leg = -1;
        r.engine_cup = -1;
        r.garage = -1;
        r.host_level = ap_xroute_pad_host(io, pad, mode);
        if (r.host_level < 0) return AP_XROUTE_E_LOCKED;
        r.laps = ap_content_mode_laps(pad, mode);
        r.route_code = ap_content_mode_route(pad, mode);
        ap_xroute_copy(r.track_id, pad->track_id);
        AP_CupSweepReset(&s->sweep);
    }
    if (!r.room_identity || !r.plan_epoch) return AP_XROUTE_E_NO_PLAN;
    r.attempt = ap_xroute_new_attempt(s);
    s->current = r;
    s->active = 1;
    s->leg_taken = 0;
    *out = r;
    return AP_XROUTE_OK;
}

static int ap_xroute_req_count(void *user, long id)
{
    const long index = id - 35010000L; // the 15 AP_IDX tallies
    return index >= 0 && index < 15 ? ((const ap_xroute_io *)user)->counts[index] : 0;
}

// The garage roll through the shared Req table. It fails closed on a type or
// colour it does not know.
static int ap_xroute_req_met(const ap_xroute_io *io, int type, int count, int colour)
{
    AP_WinLogicEnv env;
    memset(&env, 0, sizeof env);
    env.user = (void *)io;
    env.item_count = ap_xroute_req_count;
    env.item_count_includes_start = 1; // the tallies are the whole receipt stream
    return AP_WinLogicReq(NULL, &env, type, count, colour);
}

static int ap_xroute_garage_met(const ap_xroute_io *io, const ctr_content_bosses *b, int garage)
{
    return ap_xroute_req_met(io, b->garage_req_type[garage], b->garage_req_count[garage], b->garage_req_colour[garage]);
}

// The encounter this host can race exactly as the plan states it, or NULL.
static const ctr_content_bosses *ap_xroute_boss_plan(int garage)
{
    const ctr_content_bosses *b;
    if (garage < 0 || garage >= AP_BOSS_VENUE_GARAGES || !ap_content_plan_active()) return NULL;
    b = ap_content_plan_bosses();
    if (!b->present || b->cup[garage] ||
        (b->venue_package[garage] < 0 && !b->venue_cortex[garage] && !AP_BossVenueCertified(garage, b->venues[garage])) ||
        b->opponent[garage] < 0 || b->opponent[garage] >= AP_RACER_MAX)
        return NULL;
    return b;
}

// N. Oxide's two races, or NULL when this host cannot stage them.
static const ctr_content_bosses *ap_xroute_oxide_plan(void)
{
    const ctr_content_bosses *b;
    if (!ap_content_plan_active()) return NULL;
    b = ap_content_plan_bosses();
    if (!b->present || b->oxide_goal == AP_OXIDE_GOAL_DISABLED ||
        b->final_opponent < 0 || b->final_opponent >= AP_RACER_MAX || b->final.leg_count < 1 || b->final.rival_count < 1)
        return NULL;
    return b;
}

// The inputs of AP_OxideInputs in ap_hooks_gates.c. 0 while the personal wins
// are unknown: offering the first race again would be a guess.
static int ap_xroute_oxide_state(const ap_xroute_io *io, const ctr_content_bosses *b, AP_OxideGarageState *out)
{
    AP_OxideGarageInputs in;
    const int won = io->bosses_won ? io->bosses_won() : -1;
    if (won < 0) return 0;
    memset(&in, 0, sizeof in);
    in.garageReqMet = ap_xroute_req_met(io, ctr_cfg.boss_req[AP_XROUTE_OXIDE].type, ctr_cfg.boss_req[AP_XROUTE_OXIDE].count,
                                        ctr_cfg.boss_req[AP_XROUTE_OXIDE].colour);
    in.goalOxide = b->oxide_goal;
    in.firstCleared = (won & AP_BOSS_WON_OXIDE_FIRST) != 0;
    in.finalRelicMet = AP_RelicGoalMet(b->final_unlock, b->final_count, io->counts[1], io->counts[2], io->counts[3]);
    in.goalBosses = b->bosses_required;
    in.bossesWon = AP_BossWonCount((unsigned)won);
    in.goalGems = ctr_cfg.goal_gems;
    in.gemsHeld = ap_content_plan_gems_held(&io->counts[9]);
    in.firstOptional = b->oxide_1_optional;
    in.wumpaShort = ap_content_plan_wumpa()->goal > 0 && (!io->wumpa_met || !io->wumpa_met());
    *out = AP_OxideGarageEvaluate(&in);
    return 1;
}

static int ap_xroute_final_host(const ap_xroute_io *io, const ctr_content_bosses *b, int leg)
{
    return b->final.legs[leg].retail >= 0 ? b->final.legs[leg].retail : ap_xroute_custom_host(io, ap_xvenue_final_source(leg));
}

static int ap_xroute_oxide_host(const ap_xroute_io *io, const ctr_content_bosses *b, int final)
{
    if (!final) return b->first.retail >= 0 ? b->first.retail : ap_xroute_custom_host(io, ap_xvenue_first_source());
    // Without its second track an attempt could not be finished.
    for (int leg = 1; leg < b->final.leg_count; ++leg)
        if (ap_xroute_final_host(io, b, leg) < 0) return -1;
    return ap_xroute_final_host(io, b, 0);
}

// The track identity the plan's pads and pickup records use for a garage's venue.
static void ap_xroute_garage_track(int garage, char out[65])
{
    const ctr_content_bosses *b = ap_content_plan_bosses();
    const int source = ap_xvenue_garage_source(garage);
    if (source < 0) snprintf(out, 65, "retail:%d", b->venues[garage]);
    else if (source == AP_XVENUE_CORTEX) snprintf(out, 65, "cortex_vortex");
    else {
        const ctr_content_package *pkg = ap_content_plan_package(source / 2);
        snprintf(out, 65, "custom/%s/%s", pkg->content_id, pkg->revision);
    }
}

int ap_xroute_enter_boss(ap_xroute_session *s, const ap_xroute_io *io, int garage, ap_xroute *out)
{
    const ctr_content_bosses *b;
    ap_xroute r;
    if (!s || !out || !ap_xroute_io_ok(io)) return AP_XROUTE_E_ARG;
    memset(out, 0, sizeof *out);
    if (!ap_content_plan_active()) return AP_XROUTE_E_NO_PLAN;
    b = garage == AP_XROUTE_OXIDE ? ap_xroute_oxide_plan() : ap_xroute_boss_plan(garage);
    if (!b) return AP_XROUTE_E_KIND;
    if (s->active) {
        if (ap_xroute_is_live(s, &s->current)) return AP_XROUTE_E_BUSY;
        ap_xroute_clear(s);
    }
    AP_OxideGarageState oxide = {0};
    int host;
    if (garage == AP_XROUTE_OXIDE) {
        if (!ap_xroute_oxide_state(io, b, &oxide) || !oxide.open) return AP_XROUTE_E_LOCKED;
        host = ap_xroute_oxide_host(io, b, oxide.encounter == AP_OXIDE_ENCOUNTER_FINAL);
        if (host < 0) return AP_XROUTE_E_LOCKED;
    } else {
        if (!ap_xroute_garage_met(io, b, garage)) return AP_XROUTE_E_LOCKED;
        host = ap_xroute_garage_host(io, b, garage);
        if (host < 0) return AP_XROUTE_E_LOCKED;
    }

    memset(&r, 0, sizeof r);
    r.room_identity = ap_content_plan_room_identity();
    r.plan_epoch = ap_content_plan_epoch();
    if (!r.room_identity || !r.plan_epoch) return AP_XROUTE_E_NO_PLAN;
    r.session_id = s->session_id;
    r.kind = AP_XROUTE_BOSS;
    r.physical = r.mode = r.leg = r.engine_cup = -1;
    r.garage = garage;
    r.host_level = host;
    r.laps = AP_CONTENT_RETAIL_LAPS;
    if (garage == AP_XROUTE_OXIDE) {
        const int final = oxide.encounter == AP_OXIDE_ENCOUNTER_FINAL;
        r.hub = AP_XROUTE_OXIDE_HUB;
        r.route_code = final ? AP_XROUTE_OXIDE_FINAL_CODE : AP_XROUTE_OXIDE_FIRST_CODE;
        snprintf(r.entry_id, sizeof r.entry_id, "entry/boss:4/%d", final);
        if (final && b->final.leg_count > 1) r.leg = 0;
        ap_xroute_copy(r.track_id, (final ? &b->final.legs[0] : &b->first)->track_id);
    } else {
        r.hub = AP_XROUTE_FIRST_BOSS_HUB + garage;
        r.route_code = AP_BOSS_VENUE_LOCATION_BASE + garage;
        snprintf(r.entry_id, sizeof r.entry_id, "entry/boss:%d/0", garage);
        ap_xroute_garage_track(garage, r.track_id);
    }
    AP_CupSweepReset(&s->sweep);
    r.attempt = ap_xroute_new_attempt(s);
    s->current = r;
    s->active = 1;
    s->leg_taken = 0;
    *out = r;
    return AP_XROUTE_OK;
}

// A garage that holds a boss cup. Its four legs are the plan's cup pad.
static int ap_xroute_boss_cup_view(const ap_xroute_session *s, const ap_xroute_io *io, const ctr_content_bosses *b,
                                   int garage, int hub, int coop, ap_xroute_boss_view *out)
{
    const int physical = AP_CONTENT_GARAGE_CUP_PAD + garage;
    const ctr_content_pad *pad = ap_content_plan_pad(physical);
    ap_xroute_session dry = *s;
    ap_xroute leg;
    if (!pad || !pad->occupied || !pad->cup || b->opponent[garage] < 0 || b->opponent[garage] >= AP_RACER_MAX ||
        !io->may_load || io->may_load(physical) != 1) return out->refusal = AP_XROUTE_E_KIND;
    if (hub != AP_XROUTE_FIRST_BOSS_HUB + garage) return out->refusal = AP_XROUTE_E_HUB;
    out->cup = 1;
    out->complete = io->checked(AP_BOSS_VENUE_LOCATION_BASE + garage) != 0;
    out->host_level = ap_xroute_leg_host(io, &pad->legs[0]);
    out->opponent = b->opponent[garage];
    out->available = 1;
    if (coop) return out->refusal = AP_XROUTE_E_COOP;
    out->refusal = ap_xroute_enter(&dry, io, physical, -1, &leg);
    out->enterable = out->refusal == AP_XROUTE_OK;
    return out->refusal;
}

int ap_xroute_boss_view_of(const ap_xroute_session *s, const ap_xroute_io *io, int garage, int hub, int coop,
                           ap_xroute_boss_view *out)
{
    const ctr_content_bosses *b;
    ap_xroute_session dry;
    ap_xroute ignored;
    if (!out) return AP_XROUTE_E_ARG;
    memset(out, 0, sizeof *out);
    out->host_level = out->opponent = -1;
    out->refusal = AP_XROUTE_E_ARG;
    if (!s || !ap_xroute_io_ok(io)) return out->refusal;
    if (garage == AP_XROUTE_OXIDE) {
        AP_OxideGarageState oxide;
        b = ap_xroute_oxide_plan();
        if (!b) return out->refusal = AP_XROUTE_E_KIND;
        if (hub != AP_XROUTE_OXIDE_HUB) return out->refusal = AP_XROUTE_E_HUB;
        out->final = ap_xroute_oxide_state(io, b, &oxide) && oxide.encounter == AP_OXIDE_ENCOUNTER_FINAL;
        out->host_level = ap_xroute_oxide_host(io, b, out->final);
        out->complete = io->checked(AP_XROUTE_OXIDE_FIRST_CODE) != 0 && io->checked(AP_XROUTE_OXIDE_FINAL_CODE) != 0;
        out->opponent = b->final_opponent;
    } else {
        if (garage >= 0 && garage < AP_BOSS_VENUE_GARAGES && ap_content_plan_active()) {
            b = ap_content_plan_bosses();
            if (b->present && b->cup[garage]) return ap_xroute_boss_cup_view(s, io, b, garage, hub, coop, out);
        }
        b = ap_xroute_boss_plan(garage);
        if (!b) return out->refusal = AP_XROUTE_E_KIND;
        if (hub != AP_XROUTE_FIRST_BOSS_HUB + garage) return out->refusal = AP_XROUTE_E_HUB;
        out->complete = io->checked(AP_BOSS_VENUE_LOCATION_BASE + garage) != 0;
        out->host_level = ap_xroute_garage_host(io, b, garage);
        out->opponent = b->opponent[garage];
    }
    out->available = 1;
    if (coop) return out->refusal = AP_XROUTE_E_COOP;
    dry = *s; // the same function the commit runs, on a copy
    out->refusal = ap_xroute_enter_boss(&dry, io, garage, &ignored);
    out->enterable = out->refusal == AP_XROUTE_OK;
    return out->refusal;
}

int ap_xroute_is_live(ap_xroute_session *s, const ap_xroute *route)
{
    const ap_xroute *c;
    if (!s || !route || !s->active) return 0;
    c = &s->current;
    if (!ap_content_plan_active() || c->room_identity != ap_content_plan_room_identity() ||
        c->plan_epoch != ap_content_plan_epoch()) {
        ap_xroute_clear(s); // the room or plan changed under the route
        return 0;
    }
    return route->session_id == s->session_id && route->room_identity == c->room_identity &&
           route->plan_epoch == c->plan_epoch &&
           route->attempt == c->attempt && route->kind == c->kind && route->physical == c->physical &&
           route->mode == c->mode && route->leg == c->leg && route->garage == c->garage &&
           route->route_code == c->route_code && route->host_level == c->host_level &&
           route->hub == c->hub && route->laps == c->laps && route->engine_cup == c->engine_cup &&
           !strncmp(route->entry_id, c->entry_id, sizeof c->entry_id) &&
           !strncmp(route->track_id, c->track_id, sizeof c->track_id);
}

int ap_xroute_restart(ap_xroute_session *s, ap_xroute *out)
{
    if (!s || !out) return AP_XROUTE_E_ARG;
    if (!ap_xroute_is_live(s, &s->current) || s->leg_taken) return AP_XROUTE_E_STALE;
    if (s->current.kind == AP_XROUTE_BOSS && s->current.leg > 0) {
        // Another try starts at the first race.
        const ctr_content_venue *first = &ap_content_plan_bosses()->final.legs[0];
        if (s->final_first_host < 0) return AP_XROUTE_E_LOCKED;
        s->current.leg = 0;
        s->current.host_level = s->final_first_host;
        ap_xroute_copy(s->current.track_id, first->track_id);
    }
    s->current.attempt = ap_xroute_new_attempt(s);
    s->leg_taken = 0;
    if (s->current.kind == AP_XROUTE_CUP_LEG) AP_CupSweepReset(&s->sweep);
    *out = s->current;
    return AP_XROUTE_OK;
}

int ap_xroute_final_next(ap_xroute_session *s, const ap_xroute_io *io, ap_xroute *out)
{
    const ctr_content_bosses *b;
    ap_xroute *c;
    int host;
    if (!s || !out || !io) return AP_XROUTE_E_ARG;
    if (!ap_xroute_is_live(s, &s->current)) return AP_XROUTE_E_STALE;
    c = &s->current;
    b = ap_content_plan_bosses();
    if (c->kind != AP_XROUTE_BOSS || c->leg < 0 || !s->leg_taken || c->leg + 1 >= b->final.leg_count) return AP_XROUTE_E_LEG;
    host = ap_xroute_final_host(io, b, c->leg + 1);
    if (host < 0) return AP_XROUTE_E_LOCKED;
    if (c->leg == 0) s->final_first_host = c->host_level;
    c->leg++;
    c->host_level = host;
    ap_xroute_copy(c->track_id, b->final.legs[c->leg].track_id);
    c->attempt = ap_xroute_new_attempt(s);
    s->leg_taken = 0;
    *out = *c;
    return AP_XROUTE_OK;
}

int ap_xroute_cup_leg_host(const ap_xroute_io *io, const ap_xroute *route, int leg)
{
    const ctr_content_pad *pad;
    if (!io || !route || route->kind != AP_XROUTE_CUP_LEG || leg < 0 || leg >= AP_CONTENT_CUP_LEGS) return -1;
    if (route->plan_epoch != ap_content_plan_epoch() || route->room_identity != ap_content_plan_room_identity())
        return -1;
    pad = ap_content_plan_pad(route->physical);
    return pad && pad->cup ? ap_xroute_leg_host(io, &pad->legs[leg]) : -1;
}

int ap_xroute_next_leg(ap_xroute_session *s, const ap_xroute_io *io, ap_xroute *out)
{
    const ctr_content_pad *pad;
    ap_xroute *c;
    if (!s || !out || !io) return AP_XROUTE_E_ARG;
    if (!ap_xroute_is_live(s, &s->current)) return AP_XROUTE_E_STALE;
    c = &s->current;
    if (c->kind != AP_XROUTE_CUP_LEG || !s->leg_taken || c->leg >= AP_CONTENT_CUP_LEGS - 1) return AP_XROUTE_E_LEG;
    pad = ap_content_plan_pad(c->physical);
    if (!pad || !pad->cup) return AP_XROUTE_E_STALE;
    if (ap_xroute_leg_host(io, &pad->legs[c->leg + 1]) < 0) return AP_XROUTE_E_LOCKED;
    c->leg++;
    c->host_level = ap_xroute_leg_host(io, &pad->legs[c->leg]);
    c->laps = pad->legs[c->leg].laps;
    ap_xroute_copy(c->track_id, pad->legs[c->leg].track_id);
    c->attempt = ap_xroute_new_attempt(s);
    s->leg_taken = 0;
    AP_CupSweepStartLeg(&s->sweep, 0, c->leg, 1);
    *out = *c;
    return AP_XROUTE_OK;
}

static void ap_xroute_push(const ap_xroute_io *io, ap_xroute_award *a, int64_t code)
{
    if (code > 0 && a->count < AP_XROUTE_AWARD_MAX && !io->checked(code)) a->codes[a->count++] = code;
}

// Same ownership as AP_StandaloneRelicTarget. A borrowed host level must
// never supply another track's targets.
int ap_xroute_relic_target(const ap_xroute_io *io, const ctr_content_pad *pad, int tier)
{
    if (pad->retail_id >= 0)
        return pad->retail_id < 18 && io->retail_target ? io->retail_target(pad->retail_id, tier) : -1;
    if (pad->cortex)
        return AP_CortexRelicTimeForLaps(tier, ap_content_mode_laps(pad, AP_CONTENT_MODE_RELIC));
    const ctr_content_package *pkg = ap_content_plan_package(pad->package_index);
    return pkg && pkg->has_relic_targets ? pkg->relic_targets[tier] : -1;
}

static int ap_xroute_letter_is(int64_t index, const ctr_content_pad *pad, int slot)
{
    int track, letter;
    return index >= 0 && index <= INT32_MAX && AP_LetterItemIndexToIdentityPure((int)index, &track, &letter) &&
           track == pad->retail_id && letter == slot;
}

// The letters this room drew for the pad's track: checks in modes 1 and 2,
// items in modes 2 and 3, each under its own track and slot. Mode 3 needs all
// three items. Anything else would leave a token that cannot be won here.
static int ap_xroute_letters_ok(const ap_xroute_io *io, const ctr_content_pad *pad, const ctr_content_checks *checks)
{
    const int mode = checks->lettersanity;
    int locations = 0, items = 0;
    if (mode < 0 || mode > 3 || (mode >= 2 && !io->letter_received)) return 0;
    for (int i = 0; i < 3; ++i) {
        const int64_t location = pad->letter_locations[i], item = pad->letter_items[i];
        if (location > 0) {
            // A custom track's codes were bound to it by the plan parser.
            if (location > INT32_MAX || (pad->retail_id >= 0 && !ap_xroute_letter_is(AP_LetterLocationToItemIndexPure((long)location), pad, i))) return 0;
            ++locations;
        }
        if (item > 0) {
            if (pad->retail_id >= 0 && !ap_xroute_letter_is(item - AP_ITEM_BASE, pad, i)) return 0;
            ++items;
        }
        if (mode == 2 && (location > 0) != (item > 0)) return 0;
    }
    const int drawn = mode == 1 || mode == 2 ? checks->letters_per_track : 0;
    return (!drawn == (mode == 0 || mode == 3)) && locations == drawn && items == (mode == 2 ? drawn : mode == 3 ? 3 : 0);
}

static int ap_xroute_challenge_rules(const ap_xroute_io *io, const ctr_content_pad *pad, int mode)
{
    if (!pad || !pad->occupied || pad->cup || pad->crystal ||
        (mode != AP_CONTENT_MODE_CTR && mode != AP_CONTENT_MODE_RELIC) ||
        ap_content_mode_slot(pad, mode) < 0) return AP_XROUTE_E_KIND;
    if (pad->retail_id >= 18 || (pad->retail_id < 0 && ap_xvenue_pad_source(pad, mode) < 0)) return AP_XROUTE_E_PLACEMENTS;
    if (mode == AP_CONTENT_MODE_CTR) {
        // Slide Coliseum and Turbo Track have no letters of their own. The
        // host says whether it can place them.
        if (((pad->retail_id >= 16 || pad->placed_letters) && !io->trial_letters) || (pad->placed_letters && !ap_xvenue_letter_anchors(pad))) return AP_XROUTE_E_PLACEMENTS;
        const ctr_content_checks *checks = ap_content_plan_checks();
        if (!checks) return AP_XROUTE_E_LETTERS;
        if (!ap_xroute_letters_ok(io, pad, checks)) return AP_XROUTE_E_LETTERS;
    } else {
        int previous = 0;
        for (int i = 0; i < 3; ++i) {
            int target = ap_xroute_relic_target(io, pad, i);
            if (target <= 0 || (i && target > previous)) return AP_XROUTE_E_CLOCK;
            previous = target;
        }
    }
    return AP_XROUTE_OK;
}

int ap_xroute_probe_challenge(const ap_xroute_session *s, const ap_xroute_io *io, int physical,
                              int hub, int coop, int mode, ap_xroute *preview)
{
    if (!preview) return AP_XROUTE_E_ARG;
    memset(preview, 0, sizeof *preview);
    if (!s || !ap_xroute_io_ok(io)) return AP_XROUTE_E_ARG;
    if (!ap_content_plan_active()) return AP_XROUTE_E_NO_PLAN;
    const ctr_content_pad *pad = ap_content_plan_pad(physical);
    if (!pad || !pad->occupied) return AP_XROUTE_E_NO_PAD;
    if (pad->hub != hub) return AP_XROUTE_E_HUB;
    if (coop) return AP_XROUTE_E_COOP;
    int status = ap_xroute_challenge_rules(io, pad, mode);
    if (status != AP_XROUTE_OK) return status;
    ap_xroute_session dry = *s;
    status = ap_xroute_enter(&dry, io, physical, mode, preview);
    // A speculative route must never be accepted as the next live attempt.
    preview->attempt = 0;
    return status;
}

// The race_grid_v1 size belongs to the event's pad. A cup may borrow a
// track's check codes without borrowing its grid. Omitted sizes mean eight.
static int ap_xroute_grid_limit(const ctr_content_pad *pad)
{
    return pad && pad->karts ? pad->karts : 8;
}

int ap_xroute_finish_challenge(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route,
                               int mode, int level, const ap_xroute_result *result, ap_xroute_award *award)
{
    if (!award) return AP_XROUTE_E_ARG;
    memset(award, 0, sizeof *award);
    award->garage_won = -1;
    if (!s || !route || !result || !ap_xroute_io_ok(io)) return AP_XROUTE_E_ARG;
    if (!ap_xroute_is_live(s, route)) return AP_XROUTE_E_STALE;
    if (route->kind != AP_XROUTE_STANDALONE || route->mode != mode || route->host_level != level)
        return AP_XROUTE_E_KIND;
    const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
    int status = ap_xroute_challenge_rules(io, pad, mode);
    if (status != AP_XROUTE_OK) return status;
    if (result->cup_final || result->cup_won ||
        (mode == AP_CONTENT_MODE_CTR && (result->perfect || result->rank < 0 || result->rank >= ap_xroute_grid_limit(pad) ||
                                        result->letter_mask > 7 || result->race_time != 0)) ||
        (mode == AP_CONTENT_MODE_RELIC && (result->letter_mask || result->race_time <= 0)))
        return AP_XROUTE_E_ARG;
    return ap_xroute_finish(s, io, route, result, award);
}

int ap_xroute_finish(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route,
                     const ap_xroute_result *result, ap_xroute_award *award)
{
    const ctr_content_pad *pad;
    int t;
    if (award) { memset(award, 0, sizeof *award); award->garage_won = -1; }
    if (!s || !route || !result || !award || !ap_xroute_io_ok(io)) return AP_XROUTE_E_ARG;
    if (!ap_xroute_is_live(s, route)) return AP_XROUTE_E_STALE;
    if (route->kind == AP_XROUTE_BOSS) { // no pad behind it: the garage owns the check
        if (s->leg_taken) return AP_XROUTE_E_STALE;
        if (result->rank == 0 && !result->forced_loss && route->leg >= 0 && route->leg + 1 < ap_content_plan_bosses()->final.leg_count) {
            // Won, with a race to go. A lost one ends the attempt below.
            s->leg_taken = award->final_next = 1;
            return AP_XROUTE_OK;
        }
        if (result->rank == 0 && !result->forced_loss) {
            award->boss = route->route_code;
            if (route->route_code == AP_XROUTE_OXIDE_FIRST_CODE) award->oxide_first = route->route_code;
            if (route->route_code == AP_XROUTE_OXIDE_FINAL_CODE) {
                // As AP_NotifyGoal: an optional first challenge is collected by the final win.
                const ctr_content_bosses *b = ap_content_plan_bosses();
                award->oxide_final = route->route_code;
                if (b->oxide_goal == AP_OXIDE_GOAL_FINAL && b->oxide_1_optional)
                    award->oxide_first = AP_XROUTE_OXIDE_FIRST_CODE;
            }
        }
        ap_xroute_clear(s);
        ap_xroute_push(io, award, award->boss);
        if (award->oxide_final) ap_xroute_push(io, award, award->oxide_first);
        return AP_XROUTE_OK;
    }
    if (route->kind == AP_XROUTE_ARENA) return AP_XROUTE_E_KIND; // ap_xroute_finish_arena
    pad = ap_content_plan_pad(route->physical);
    if (!pad || !pad->occupied) { ap_xroute_clear(s); return AP_XROUTE_E_STALE; }

    if (route->kind == AP_XROUTE_STANDALONE) {
        if (!result->forced_loss) { // a forced loss blocks every finish producer (#286)
            if (route->mode == AP_CONTENT_MODE_TROPHY) {
                if (ap_content_race_award(AP_CONTENT_MODE_TROPHY, result->rank, 0))
                    award->trophy = pad->trophy_location;
            } else if (route->mode == AP_CONTENT_MODE_CTR) {
                long codes[3];
                unsigned char received[3] = {0};
                ap_content_letter_codes(pad, codes);
                const int mode = ap_content_plan_checks()->lettersanity;
                int collected = 0;
                for (int l = 0; l < 3; ++l) {
                    received[l] = io->letter_received && pad->letter_items[l] > 0 &&
                                  io->letter_received(pad->letter_items[l]);
                    if ((result->letter_mask & (1u << l)) && AP_LetterAvailablePure(1, mode, codes[l], received[l]))
                        ++collected;
                }
                if (AP_LetterTokenEarnedPure(result->rank == 0, collected, 1, mode, codes, received))
                    award->token = pad->ctr_location;
                if (result->rank == 0) // ctr_first: first place pays the Trophy, letters or not
                    award->trophy = ap_content_mode_paired_trophy(pad, AP_CONTENT_MODE_CTR);
            } else if (route->mode == AP_CONTENT_MODE_RELIC) {
                int targets[3];
                for (t = 0; t < 3; ++t) targets[t] = ap_xroute_relic_target(io, pad, t);
                const unsigned tiers = result->race_time > 0 ? ap_content_relic_tiers(result->race_time, targets) : 0;
                for (t = 0; t < 3; ++t)
                    if (tiers & (1u << t)) award->relic[t] = pad->relic_locations[t];
                // Every crate counts on its own, whatever the clock says.
                if (result->perfect && ap_content_plan_checks()->relic_perfect) award->perfect = pad->perfect_location;
            }
        }
        ap_xroute_clear(s);
    } else {
        if (s->leg_taken) return AP_XROUTE_E_STALE; // one result per leg attempt
        if (!!result->cup_final != (route->leg == AP_CONTENT_CUP_LEGS - 1)) return AP_XROUTE_E_LEG;
        AP_CupSweepRecord(&s->sweep, 0, route->leg, result->rank == 0, result->forced_loss);
        if (result->rank == 0 && !result->forced_loss) award->leg_victory = pad->legs[route->leg].victory;
        s->leg_taken = 1;
        if (result->cup_final) {
            if (route->garage >= 0) {
                if (result->cup_won) award->garage_won = route->garage;
            } else if (result->cup_won) {
                // The Win is the cup aggregate, paid after a forced final leg too;
                // the sweep needs four first places in this attempt.
                award->cup_win = pad->trophy_location;
                if (AP_CupSweepReady(&s->sweep, 0, AP_CONTENT_CUP_LEGS) && !result->forced_loss)
                    award->cup_sweep = pad->sweep_location;
            }
            ap_xroute_clear(s);
        }
    }
    ap_xroute_push(io, award, award->trophy);
    ap_xroute_push(io, award, award->token);
    for (t = 0; t < 3; ++t) ap_xroute_push(io, award, award->relic[t]);
    ap_xroute_push(io, award, award->perfect);
    ap_xroute_push(io, award, award->leg_victory);
    ap_xroute_push(io, award, award->cup_win);
    ap_xroute_push(io, award, award->cup_sweep);
    return AP_XROUTE_OK;
}

static const ctr_content_pad *ap_xroute_arena_of(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route,
                                                 ap_xroute_award *award, int *status)
{
    if (award) { memset(award, 0, sizeof *award); award->garage_won = -1; }
    *status = AP_XROUTE_E_ARG;
    if (!s || !route || !award || !ap_xroute_io_ok(io)) return NULL;
    *status = AP_XROUTE_E_KIND;
    if (route->kind != AP_XROUTE_ARENA) return NULL;
    *status = AP_XROUTE_E_STALE;
    if (!ap_xroute_is_live(s, route)) return NULL;
    const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
    if (!pad || !pad->occupied || !pad->crystal) return NULL;
    *status = AP_XROUTE_OK;
    return pad;
}

int ap_xroute_crystal(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route, int ordinal,
                      ap_xroute_award *award)
{
    int status;
    const ctr_content_pad *pad = ap_xroute_arena_of(s, io, route, award, &status);
    if (!pad) return status;
    if (ordinal < 0 || ordinal >= pad->target) return AP_XROUTE_E_ARG;
    if (ordinal < pad->crystal_count) ap_xroute_push(io, award, pad->crystal_locations[ordinal]);
    return AP_XROUTE_OK;
}

int ap_xroute_finish_arena(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route, int collected,
                           ap_xroute_award *award)
{
    int status;
    const ctr_content_pad *pad = ap_xroute_arena_of(s, io, route, award, &status);
    if (!pad) return status;
    if (collected < pad->target) return AP_XROUTE_E_ARG;
    award->crystal = pad->trophy_location;
    ap_xroute_clear(s);
    ap_xroute_push(io, award, award->crystal);
    return AP_XROUTE_OK;
}

// The race an open pad starts with. Arena and cup entry use mode -1.
static int ap_xroute_view_mode(const ctr_content_pad *pad)
{
    return !pad->cup && !pad->crystal && pad->mode_count > 0 ? pad->modes[0] : -1;
}

// The five rungs a race pays, in SLOT_ORDER, or NULL. Same ownership as
// AP_StandalonePodiumTrack: garage cups and boss races pay none.
static const int64_t *ap_xroute_rung_codes(const ap_xroute *route, const ctr_content_pad *pad)
{
    if (!pad || !pad->occupied) return NULL;
    if (route->kind == AP_XROUTE_STANDALONE)
        return route->mode == ap_content_rung_mode(pad) ? pad->rung_locations : NULL;
    if (route->kind != AP_XROUTE_CUP_LEG || route->garage >= 0 || !pad->cup ||
        route->leg < 0 || route->leg >= AP_CONTENT_CUP_LEGS) return NULL;
    const ctr_content_leg *leg = &pad->legs[route->leg];
    for (int k = 0; k < 5; ++k) if (leg->rungs[k] > 0) return leg->rungs;
    pad = leg->track_pad >= 0 ? ap_content_plan_pad(leg->track_pad) : NULL;
    return pad && pad->occupied && ap_content_rung_mode(pad) >= 0 ? pad->rung_locations : NULL;
}

int ap_xroute_rungs(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route, int place, int finished,
                    ap_xroute_award *award)
{
    if (award) { memset(award, 0, sizeof *award); award->garage_won = -1; }
    if (!s || !route || !award || !ap_xroute_io_ok(io) || place < 1) return AP_XROUTE_E_ARG;
    if (!ap_xroute_is_live(s, route) || s->leg_taken) return AP_XROUTE_E_STALE;
    const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
    const int limit = ap_xroute_grid_limit(pad);
    if (place > limit) return AP_XROUTE_E_ARG;
    // Held 1st, 3rd and 5th, finish on the podium, finish at all.
    const int worst[5] = {1, 3, 5, 3, limit};
    const int64_t *codes = ap_xroute_rung_codes(route, pad);
    for (int k = 0; codes && k < (finished ? 5 : 3); ++k)
        if (place <= worst[k]) ap_xroute_push(io, award, codes[k]);
    return AP_XROUTE_OK;
}

int ap_xroute_boss_id(const ap_xroute *route)
{
    if (route->garage != AP_XROUTE_OXIDE) return route->garage;
    return route->route_code == AP_XROUTE_OXIDE_FINAL_CODE ? 5 : 4;
}

// Same ownership as AP_LapCode and AP_StandaloneWumpaCode. The one global Wumpa
// check belongs to the boss races and to the standalone races whose mode the
// plan names; a cup leg pays a per-track check only.
static int64_t ap_xroute_track_code(const ap_xroute *route, int check)
{
    if (route->kind == AP_XROUTE_BOSS) {
        const ctr_content_bosses *b = ap_content_plan_bosses();
        const int boss = ap_xroute_boss_id(route);
        if (!b || boss < 0 || boss > 5) return 0;
        if (check == AP_XROUTE_CHECK_WUMPA && ap_content_plan_checks()->wumpa == 1) return ap_content_plan_checks()->wumpa_global;
        if (route->leg > 0) return check == AP_XROUTE_CHECK_LAP ? b->final.leg_lap : b->final.leg_wumpa;
        return check == AP_XROUTE_CHECK_LAP ? b->lap[boss] : b->wumpa[boss];
    }
    const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
    if (!pad || !pad->occupied) return 0;
    if (route->kind == AP_XROUTE_CUP_LEG) {
        if (!pad->cup || route->leg < 0 || route->leg >= AP_CONTENT_CUP_LEGS) return 0;
        return check == AP_XROUTE_CHECK_LAP ? pad->legs[route->leg].lap : pad->legs[route->leg].wumpa;
    }
    if (route->kind != AP_XROUTE_STANDALONE) return 0;
    return check == AP_XROUTE_CHECK_LAP ? pad->lap_location
                                        : ap_content_wumpa_code(ap_content_plan_checks(), pad, route->mode);
}

int ap_xroute_track_check(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route, int check,
                          ap_xroute_award *award)
{
    if (award) { memset(award, 0, sizeof *award); award->garage_won = -1; }
    if (!s || !route || !award || !ap_xroute_io_ok(io) ||
        (check != AP_XROUTE_CHECK_LAP && check != AP_XROUTE_CHECK_WUMPA)) return AP_XROUTE_E_ARG;
    if (!ap_xroute_is_live(s, route) || s->leg_taken) return AP_XROUTE_E_STALE;
    const int64_t code = ap_xroute_track_code(route, check);
    if (code <= INT32_MAX) ap_xroute_push(io, award, code);
    return AP_XROUTE_OK;
}

const ctr_content_sanity *ap_xroute_sanity(const ap_xroute *route)
{
    if (!route || !ap_content_plan_active()) return NULL;
    if (route->kind == AP_XROUTE_BOSS && route->leg > 0) return ap_content_plan_sanity(route->track_id);
    if (route->kind == AP_XROUTE_BOSS) return ap_content_plan_sanity_boss(ap_xroute_boss_id(route));
    const ctr_content_pad *pad = ap_content_plan_pad(route->physical);
    if (!pad || !pad->occupied) return NULL;
    if (route->kind == AP_XROUTE_CUP_LEG)
        return pad->cup && route->leg >= 0 && route->leg < AP_CONTENT_CUP_LEGS
                   ? ap_content_plan_sanity(pad->legs[route->leg].track_id) : NULL;
    return route->kind == AP_XROUTE_STANDALONE && ap_content_mode_plain(route->mode)
               ? ap_content_plan_sanity(pad->track_id) : NULL;
}

int ap_xroute_won_rungs(const ap_xroute_io *io, int physical, ap_xroute_award *award)
{
    if (award) { memset(award, 0, sizeof *award); award->garage_won = -1; }
    if (!award || !ap_xroute_io_ok(io)) return AP_XROUTE_E_ARG;
    if (!ap_content_plan_active()) return AP_XROUTE_E_NO_PLAN;
    const ctr_content_pad *pad = ap_content_plan_pad(physical);
    if (!pad || !pad->occupied || physical >= AP_CONTENT_GARAGE_CUP_PAD) return AP_XROUTE_E_NO_PAD;
    if (pad->cup) {
        for (int l = 0; l < AP_CONTENT_CUP_LEGS; ++l)
            if (pad->legs[l].victory > 0 && io->checked(pad->legs[l].victory))
                for (int k = 0; k < 5; ++k) ap_xroute_push(io, award, pad->legs[l].rungs[k]);
    } else if (ap_content_rung_mode(pad) >= 0 && pad->trophy_location > 0 && io->checked(pad->trophy_location))
        for (int k = 0; k < 5; ++k) ap_xroute_push(io, award, pad->rung_locations[k]);
    return AP_XROUTE_OK;
}

int ap_xroute_pad_view_of(const ap_xroute_session *s, const ap_xroute_io *io, int physical, int hub, int coop,
                          ap_xroute_pad_view *out)
{
    const ctr_content_pad *pad;
    ap_xroute_session dry;
    ap_xroute ignored;
    if (!out) return AP_XROUTE_E_ARG;
    memset(out, 0, sizeof *out);
    out->mode = out->host_level = -1;
    out->refusal = AP_XROUTE_E_ARG;
    if (!s || !ap_xroute_io_ok(io)) return out->refusal;
    out->state = ap_xroute_pad_state(io, physical);
    pad = ap_content_plan_active() ? ap_content_plan_pad(physical) : NULL;
    if (!pad || !pad->occupied) return out->refusal = AP_XROUTE_E_NO_PAD;
    out->complete = out->state == 5;
    for (int i = 0; i < pad->gate_count; ++i) {
        const AP_HubGate *gate = &pad->gate[i];
        if (AP_GateMet(gate, io->counts)) continue;
        ap_xroute_pad_row *r = &out->rows[out->row_count++];
        r->item = -1;
        for (int item = 0; item < 15; ++item) if (gate->mask == 1u << item) r->item = item;
        r->mask = gate->mask;
        r->owned = AP_GateOwned(gate, io->counts);
        r->needed = gate->count;
    }
    if (pad->keys > 0 && !pad->gate_count) {
        ap_xroute_pad_row *r = &out->rows[out->row_count++];
        r->item = 14;
        r->mask = 1u << 14;
        r->owned = io->counts[14];
        r->needed = pad->keys;
    }
    if (pad->has_rule && pad->rule_count > 0) {
        ap_xroute_pad_row *r = &out->rows[out->row_count++];
        int bits = 0, i;
        for (i = 0; i < 15; ++i) bits += (pad->rule_mask >> i) & 1u;
        r->item = -1;
        for (i = 0; bits == 1 && i < 15; ++i) if (pad->rule_mask & (1u << i)) r->item = i;
        r->mask = pad->rule_mask;
        r->owned = ap_content_rule_owned(pad, io->counts);
        r->needed = pad->rule_count;
    }
    out->mode = ap_xroute_view_mode(pad);
    if (pad->cup) out->host_level = ap_xroute_leg_host(io, &pad->legs[0]);
    if (pad->crystal) out->host_level = pad->retail_id;
    if (out->mode >= 0) out->host_level = ap_xroute_pad_host(io, pad, out->mode);
    if (pad->hub != hub) return out->refusal = AP_XROUTE_E_HUB;
    if (coop) return out->refusal = AP_XROUTE_E_COOP;
    if (out->mode < 0 && !pad->cup && !pad->crystal) return out->refusal = AP_XROUTE_E_KIND;
    if (out->mode == AP_CONTENT_MODE_CTR || out->mode == AP_CONTENT_MODE_RELIC) {
        out->refusal = ap_xroute_challenge_rules(io, pad, out->mode);
        if (out->refusal != AP_XROUTE_OK) return out->refusal;
    }
    dry = *s; // the same function the commit runs, on a copy
    out->refusal = ap_xroute_enter(&dry, io, physical, out->mode, &ignored);
    out->enterable = out->refusal == AP_XROUTE_OK;
    return out->refusal;
}

void ap_xroute_clear(ap_xroute_session *s)
{
    if (!s) return;
    s->active = 0;
    s->leg_taken = 0;
    AP_CupSweepReset(&s->sweep);
}

int ap_xroute_local_grant_allowed(int ap_session)
{
    return !ap_session && !ap_content_plan_present();
}

void ap_xroute_effective_bypass(int ap_session, const ap_xroute_bypass *user, ap_xroute_bypass *effective)
{
    if (!effective) return;
    if (!ap_xroute_local_grant_allowed(ap_session) || !user) memset(effective, 0, sizeof *effective);
    else *effective = *user;
}
#endif // CTR_AP
