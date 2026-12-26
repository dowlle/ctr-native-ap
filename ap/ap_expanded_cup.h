#ifndef AP_EXPANDED_CUP_H
#define AP_EXPANDED_CUP_H
/* AP cup bridge for an Expanded host (0.4.0 private pilot, EX6).
 *
 * A thin layer over ap_expanded_route.h for the Adventure cup path. It keeps
 * the host's copy of the live cup route and answers one question per Expanded
 * call site, so the engine needs only small CTR_AP blocks:
 *
 *   AH_WarpPad_StartCup              ap_xcup_enter
 *   MainRaceTrack_RequestLoad        ap_xcup_on_load_requested
 *   MainInit, after numLaps          ap_xcup_level_start
 *   LOAD_RESTART sites               ap_xcup_restart
 *   UI_CupStandings_Finish, page 1   ap_xcup_leg_result (after the points)
 *   UI_CupStandings_Finish, page 2   ap_xcup_advance or ap_xcup_return
 *   Exit to map during a cup         ap_xcup_exit
 *
 * Sequencing it enforces:
 *   - one leg result per leg, read on standings page one after the leg's
 *     points are added (Expanded adds them when page one ends, and the final
 *     page rewrites driverRank to cup ranks before its reward block);
 *   - the cup decision (Win, sweep, garage) on the last leg's page one, so a
 *     quit between the pages cannot drop the Win;
 *   - every load other than the staged leg or the return ends the route;
 *   - a level start that is not the route's leg and host (quick load, foreign
 *     load, wrong track index) ends the route;
 *   - one human seat only: AP_LocationChecksAllowed already refuses checks
 *     with two players, so a co-op cup is refused at entry instead of racing
 *     for nothing.
 *
 * It sends nothing and writes no engine state. The host emits award codes
 * with its normal emitter and sends garage_won through the boss reward path.
 * Plain C, no engine headers. Compiled only with CTR_AP. */
#ifdef CTR_AP
#include "ap_expanded_route.h"
#ifdef __cplusplus
extern "C" {
#endif

enum {
    AP_XCUP_OK = 0,
    AP_XCUP_E_SEATS = 100, /* not exactly one human seat */
    AP_XCUP_E_NONE,        /* no cup route armed */
    AP_XCUP_E_ORDER,       /* call out of sequence for the armed leg */
    AP_XCUP_E_MISMATCH,    /* engine level or track index is not the route's */
    AP_XCUP_E_ABORT        /* the route ended; *ret says where to go */
};

typedef struct ap_xcup_stage {
    int level;      /* engine LevelID to load */
    int laps;       /* laps to force at level start */
    int engine_cup; /* gGT->cup.cupID selects Expanded's field */
    int leg;        /* gGT->cup.trackIndex, 0..3 */
} ap_xcup_stage;

typedef struct ap_xcup_dest {
    int hub;    /* hub LevelID to load (25..29) */
    int spawn;  /* value for gGT->levelID so the hub spawns at the pad, -1 keep the host default */
    int garage; /* 0..3: return to this garage (SPAWN_AT_BOSS path), else -1 */
} ap_xcup_dest;

typedef struct ap_xcup {
    ap_xroute_session *session; /* shared with the standalone path: one live route at a time */
    ap_xroute route;            /* host copy of the live cup route */
    int armed;                  /* a cup route is live or its return is staged */
    int started;                /* this attempt reached the expected level start */
    int staged_level;           /* the one load the cup expects next, -1 none */
    int result_taken;           /* this leg's page-one result was consumed */
    int finished;               /* the last leg was consumed; only the return is left */
    int aborted;                /* the route ended early; page two returns to ret */
    int returning;              /* the return hub is the one load still allowed */
    ap_xcup_dest ret;           /* where the route returns, fixed at entry */
} ap_xcup;

/* Bind the bridge to the session the standalone path uses. */
void ap_xcup_init(ap_xcup *c, ap_xroute_session *session);

/* Cup pad entry. `seats` is gGT->numPlyrCurrGame. On OK the host sets
 * cup.cupID = out->engine_cup, trackIndex = 0, clears points and requests
 * out->level. Any other value: the pad does nothing (no fallback to the
 * Expanded cup table). */
int ap_xcup_enter(ap_xcup *c, const ap_xroute_io *io, int physical, int seats, ap_xcup_stage *out);

/* Every MainRaceTrack_RequestLoad while a cup is armed. The staged leg is
 * consumed once; the return hub after ap_xcup_return/exit is allowed; any other
 * load clears the route. Returns 1 when this call ended the route. */
int ap_xcup_on_load_requested(ap_xcup *c, int level);

/* First frame of a race. Returns the laps to force (> 0) for the live leg, 0
 * when no cup is armed, or -1 when the start does not belong to the route,
 * which is then cleared. */
int ap_xcup_level_start(ap_xcup *c, int level, int track_index, int seats);

/* A LOAD_RESTART of the live leg: new attempt, the sweep attempt ends. */
int ap_xcup_restart(ap_xcup *c);

/* Page-one result of the leg on `level` at `track_index`. `rank` is
 * drivers[0]->driverRank of the race, `leader_is_local` is
 * cupPositionPerPlayer[0] == drivers[0]->driverID after the points and
 * UpdateCupRanks (only read on the last leg), `forced_loss` the DeathLink latch.
 * On OK `award` holds the unchecked codes to emit and garage_won. */
int ap_xcup_leg_result(ap_xcup *c, const ap_xroute_io *io, int level, int track_index, int rank,
                       int leader_is_local, int forced_loss, ap_xroute_award *award);

/* Page two of a non-final leg, after gGT->cup.trackIndex++. On OK load
 * out->level. On AP_XCUP_E_ABORT end the cup at *ret instead of racing
 * another track. */
int ap_xcup_advance(ap_xcup *c, const ap_xroute_io *io, int next_track_index, ap_xcup_stage *out, ap_xcup_dest *ret);

/* Page two of the last leg: where to go. Only valid after the last leg's
 * result; the route stays armed until the hub load is requested. */
int ap_xcup_return(ap_xcup *c, ap_xcup_dest *ret);

/* Exit to map (pause or end menu) during a cup: no credit, fills *ret. */
int ap_xcup_exit(ap_xcup *c, ap_xcup_dest *ret);

/* 1 while a cup route is armed (the host's AP branch applies). */
int ap_xcup_armed(const ap_xcup *c);

#ifdef __cplusplus
}
#endif
#endif /* CTR_AP */
#endif
