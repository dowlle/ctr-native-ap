// AP cup bridge for an Expanded host (0.4.0 private pilot, EX6). See
// ap_expanded_cup.h. Every credit decision is ap_xroute_finish; this file only
// orders the Expanded call sites and fails closed when one is skipped.
#ifdef CTR_AP
#include "ap_expanded_cup.h"
#include <string.h>

static void ap_xcup_drop_session(ap_xcup *c)
{
    // Only the cup's own route: the standalone path shares the session.
    if (c->armed && c->session && c->route.kind == AP_XROUTE_CUP_LEG &&
        ap_xroute_is_live(c->session, &c->route))
        ap_xroute_clear(c->session);
}

static void ap_xcup_disarm(ap_xcup *c)
{
    ap_xroute_session *s = c->session;
    ap_xcup_drop_session(c);
    memset(c, 0, sizeof *c);
    c->session = s;
    c->staged_level = -1;
    c->ret.hub = c->ret.spawn = c->ret.garage = -1;
}

// End the route now; only the return hub load remains allowed.
static void ap_xcup_begin_return(ap_xcup *c, ap_xcup_dest *ret)
{
    ap_xcup_drop_session(c);
    c->returning = 1;
    c->staged_level = c->ret.hub;
    if (ret) *ret = c->ret;
}

void ap_xcup_init(ap_xcup *c, ap_xroute_session *session)
{
    if (!c) return;
    memset(c, 0, sizeof *c);
    c->session = session;
    ap_xcup_disarm(c);
}

int ap_xcup_armed(const ap_xcup *c)
{
    return c && c->armed;
}

int ap_xcup_enter(ap_xcup *c, const ap_xroute_io *io, int physical, int seats, ap_xcup_stage *out)
{
    ap_xroute r;
    int status;
    if (out) memset(out, 0, sizeof *out);
    if (!c || !c->session || !out) return AP_XROUTE_E_ARG;
    if (seats != 1) return AP_XCUP_E_SEATS;
    if (c->armed) {
        if (!c->returning && ap_xroute_is_live(c->session, &c->route)) return AP_XROUTE_E_BUSY;
        ap_xcup_disarm(c);
    }
    status = ap_xroute_enter(c->session, io, physical, -1, &r);
    if (status != AP_XROUTE_OK) return status;
    if (r.kind != AP_XROUTE_CUP_LEG || r.host_level < 0 || r.laps <= 0) {
        ap_xroute_clear(c->session);
        return AP_XROUTE_E_KIND;
    }
    c->route = r;
    c->armed = 1;
    c->staged_level = r.host_level;
    c->ret.hub = r.hub;
    c->ret.garage = r.garage;
    c->ret.spawn = r.garage >= 0 ? -1 : r.physical;
    out->level = r.host_level;
    out->laps = r.laps;
    out->engine_cup = r.engine_cup;
    out->leg = r.leg;
    return AP_XCUP_OK;
}

int ap_xcup_on_load_requested(ap_xcup *c, int level)
{
    if (!c || !c->armed) return 0;
    if (c->staged_level >= 0 && level == c->staged_level) {
        c->staged_level = -1;
        if (c->returning) ap_xcup_disarm(c); // the hub load closes the route
        return 0;
    }
    ap_xcup_disarm(c);
    return 1;
}

int ap_xcup_level_start(ap_xcup *c, int level, int track_index, int seats)
{
    if (!c || !c->armed) return 0;
    if (c->returning || c->aborted || c->finished || c->staged_level >= 0 || c->result_taken || seats != 1 ||
        level != c->route.host_level || track_index != c->route.leg || !ap_xroute_is_live(c->session, &c->route)) {
        ap_xcup_disarm(c);
        return -1;
    }
    c->started = 1;
    return c->route.laps;
}

int ap_xcup_restart(ap_xcup *c)
{
    ap_xroute r;
    if (!c || !c->armed) return AP_XCUP_E_NONE;
    if (!c->started || c->returning || c->aborted || c->finished || c->result_taken) return AP_XCUP_E_ORDER;
    if (!ap_xroute_is_live(c->session, &c->route) || ap_xroute_restart(c->session, &r) != AP_XROUTE_OK) {
        c->aborted = 1;
        ap_xcup_drop_session(c);
        return AP_XROUTE_E_STALE;
    }
    c->route = r;
    c->started = 0;
    return AP_XCUP_OK;
}

int ap_xcup_leg_result(ap_xcup *c, const ap_xroute_io *io, int level, int track_index, int rank,
                       int leader_is_local, int forced_loss, ap_xroute_award *award)
{
    ap_xroute_result res;
    int status;
    if (award) { memset(award, 0, sizeof *award); award->garage_won = -1; }
    if (!c || !award) return AP_XROUTE_E_ARG;
    if (!c->armed || c->returning) return AP_XCUP_E_NONE;
    if (!c->started || c->aborted || c->finished || c->result_taken) return AP_XCUP_E_ORDER;
    c->result_taken = 1;
    if (level != c->route.host_level || track_index != c->route.leg) {
        c->aborted = 1;
        ap_xcup_drop_session(c);
        return AP_XCUP_E_MISMATCH;
    }
    memset(&res, 0, sizeof res);
    res.rank = rank;
    res.forced_loss = forced_loss;
    res.cup_final = c->route.leg == AP_CONTENT_CUP_LEGS - 1;
    res.cup_won = res.cup_final && leader_is_local;
    status = ap_xroute_finish(c->session, io, &c->route, &res, award);
    if (status != AP_XROUTE_OK) {
        c->aborted = 1;
        ap_xcup_drop_session(c);
        return status;
    }
    if (res.cup_final) c->finished = 1; // the adapter already ended its route
    return AP_XCUP_OK;
}

int ap_xcup_advance(ap_xcup *c, const ap_xroute_io *io, int next_track_index, ap_xcup_stage *out, ap_xcup_dest *ret)
{
    ap_xroute r;
    if (out) memset(out, 0, sizeof *out);
    if (ret) ret->hub = ret->spawn = ret->garage = -1;
    if (!c || !out || !ret) return AP_XROUTE_E_ARG;
    if (!c->armed) return AP_XCUP_E_NONE;
    if (c->returning) return AP_XCUP_E_ORDER;
    if (c->aborted || c->finished || !c->result_taken || !ap_xroute_is_live(c->session, &c->route) ||
        next_track_index != c->route.leg + 1 || ap_xroute_next_leg(c->session, io, &r) != AP_XROUTE_OK) {
        ap_xcup_begin_return(c, ret);
        return AP_XCUP_E_ABORT;
    }
    c->route = r;
    if (r.host_level < 0 ||
        r.laps <= 0) {
        ap_xcup_begin_return(c, ret);
        return AP_XCUP_E_ABORT;
    }
    c->started = 0;
    c->staged_level = r.host_level;
    c->result_taken = 0;
    out->level = r.host_level;
    out->laps = r.laps;
    out->engine_cup = r.engine_cup;
    out->leg = r.leg;
    return AP_XCUP_OK;
}

int ap_xcup_return(ap_xcup *c, ap_xcup_dest *ret)
{
    int status;
    if (ret) ret->hub = ret->spawn = ret->garage = -1;
    if (!c || !ret) return AP_XROUTE_E_ARG;
    if (!c->armed) return AP_XCUP_E_NONE;
    if (c->returning) { *ret = c->ret; return AP_XCUP_E_ORDER; }
    status = c->finished ? AP_XCUP_OK : c->aborted ? AP_XCUP_E_ABORT : AP_XCUP_E_ORDER;
    ap_xcup_begin_return(c, ret);
    return status;
}

int ap_xcup_exit(ap_xcup *c, ap_xcup_dest *ret)
{
    if (ret) ret->hub = ret->spawn = ret->garage = -1;
    if (!c || !ret) return AP_XROUTE_E_ARG;
    if (!c->armed) return AP_XCUP_E_NONE;
    ap_xcup_begin_return(c, ret);
    return AP_XCUP_OK;
}
#endif // CTR_AP
