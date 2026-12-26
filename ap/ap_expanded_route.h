#ifndef AP_EXPANDED_ROUTE_H
#define AP_EXPANDED_ROUTE_H
/* AP route adapter for an Expanded host (0.4.0 private pilot, EX3).
 *
 * The Expanded Adventure session guesses the pad from a level (PadOfLevel)
 * and indexes cupTracks[5][4] by a cup number. An AP room has up to 27 cups
 * sharing field presets, garage cups on pads 1000 + g, and the same track as a
 * standalone race and as a cup leg. This adapter gives the host one explicit
 * route value per race instead, and answers entry, leg and result questions
 * from the AP content plan only:
 *
 *   - pad state: ap_content_track_pad_state (track pads, as AP_PadState) and
 *     AP_PadStateDecide (cups, the reduced lifecycle), never a local rule;
 *   - mode gates: ap_content_mode_open;
 *   - credit: ap_content_race_award, AP_LetterTokenEarnedPure, ap_content_mode_paired_trophy,
 *     ap_content_relic_tiers and the cup sweep record of ap_cup_sweeps.h.
 *
 * A route carries the room identity, the plan epoch and an attempt number.
 * A result whose route does not match the live attempt, room and epoch earns
 * nothing (stale). The adapter sends nothing itself: the host sends the codes
 * of ap_xroute_award through its normal emitter.
 *
 * Plain C, no engine headers, so an Expanded host harness can call it.
 * Compiled only when CTR_AP is defined, like the rest of ap/. */
#ifdef CTR_AP
#include <stdint.h>
#include "ap_content_plan.h"
#include "ap_cup_sweeps.h"
#ifdef __cplusplus
extern "C" {
#endif

#define AP_XROUTE_NONE 0
#define AP_XROUTE_STANDALONE 1 /* one race of a track pad's mode */
#define AP_XROUTE_CUP_LEG 2    /* one leg of a four-leg cup, garage cups included */
#define AP_XROUTE_BOSS 3       /* the single boss race of a garage, N. Oxide's included */
#define AP_XROUTE_OXIDE 4      /* the garage index of N. Oxide */
#define AP_XROUTE_ARENA 4      /* the Crystal Challenge of a pad */

enum {
    AP_XROUTE_OK = 0,
    AP_XROUTE_E_ARG,     /* missing session, io or output */
    AP_XROUTE_E_NO_PLAN, /* no bound content plan */
    AP_XROUTE_E_NO_PAD,  /* the plan has no occupied pad with this id */
    AP_XROUTE_E_KIND,    /* unsupported kind or mode for this pad */
    AP_XROUTE_E_LOCKED,  /* pad state 1 or the mode gate is closed */
    AP_XROUTE_E_DONE,    /* pad state 3 or 5: no check behind the route */
    AP_XROUTE_E_BUSY,    /* a route is already live; finish or clear it first */
    AP_XROUTE_E_STALE,   /* not the live route, attempt, room or epoch */
    AP_XROUTE_E_LEG      /* no next leg to stage */
};

/* What the adapter needs from the AP runtime. Production passes
 * ap_recv_count, AP_ContentCodeChecked, AP_CharacterUnlocked and
 * AP_ContentPadPlainLeft; a harness passes its own. */
typedef struct ap_xroute_io {
    const int *counts;                             /* the 15 AP_IDX received tallies */
    ap_content_checked_fn checked;                 /* server checked state of a code */
    int (*racer_unlocked)(int character);          /* NULL: every racer lock is unmet */
    int (*plain_left)(const ctr_content_pad *pad); /* NULL: no shared check left */
    int (*letter_received)(int64_t item);          /* AP_ContentLetterItemReceived; fail closed if absent */
    /* The loader must still revalidate package identity. */
    int (*may_load)(int physical);
    int (*retail_target)(int retail_id, int tier); /* retail data only, no host fallback */
    int (*garage_open)(int garage); /* zero-based boss index for AP_BossGarageOpen. NULL asks the garage's requirement and may_load */
    /* Host level of a verified custom track by its ap_expanded_venue.h source,
     * -1 refuses. NULL refuses every custom track: the native client's borrowed
     * levels are other tracks on this host. */
    int (*custom_host)(int source);
    /* N. Oxide's garage. Fail closed: without them it never opens. */
    int (*bosses_won)(void);  /* the AP_BOSS_WON bits, -1 until the server has answered */
    int (*wumpa_met)(void);   /* the Wumpa goal is met, asked only when the plan has one */
    int arenas;        /* the host runs Crystal Challenges, also in the three arcade arenas */
    int trial_letters; /* the host places C, T and R on Slide Coliseum and Turbo Track */
    int allow_replay; /* Explicit host feature. Applies only after entry requirements. */
} ap_xroute_io;

/* 1 while the pad has an unchecked ordinary pickup or shared check, for its
 * race menu as well as its state. AP_ContentPadPlainLeft on the native client. */
int ap_xroute_plain_left(const ap_xroute_io *io, const ctr_content_pad *pad);

typedef struct ap_xroute {
    uint64_t room_identity; /* ap_content_plan_room_identity() at entry */
    uint64_t plan_epoch;    /* ap_content_plan_epoch() at entry */
    uint64_t session_id;    /* local host attachment, including same-room reinitialization */
    uint32_t attempt;       /* session attempt number, new on entry and restart */
    int kind;               /* AP_XROUTE_* */
    int physical;           /* plan pad: 0..110, or AP_CONTENT_GARAGE_CUP_PAD + g; -1 for a boss race */
    int hub;                /* return hub LevelID from the plan (25..29) */
    int mode;               /* AP_CONTENT_MODE_* for a standalone race, else -1 */
    int leg;                /* 0..3 for a cup leg, 0 or 1 in a final of two races, else -1 */
    int host_level;         /* engine LevelID to load for this race */
    int engine_cup;         /* 4 for Purple Gem, 0 for other cups, -1 standalone */
    int garage;             /* 0..3 for a garage cup or a boss race, AP_XROUTE_OXIDE, else -1 */
    int laps;
    int64_t route_code;     /* ap_content_mode_route, the cup's Win code or the Boss Race check */
    char entry_id[65], track_id[65];
} ap_xroute;

typedef struct ap_xroute_session {
    uint64_t session_id;
    uint32_t next_attempt;
    int active;          /* current holds the live route */
    int leg_taken;       /* the current cup leg's result was consumed */
    int final_first_host; /* where a final of two races starts again */
    ap_xroute current;
    AP_CupSweepAttempt sweep;
} ap_xroute_session;

/* The finish facts the host reads from its own result screens. */
typedef struct ap_xroute_result {
    int rank;              /* driverRank of the local player, 0 is first */
    unsigned letter_mask;  /* eligible pickups by slot, C=1, T=2, R=4. Never a count. */
    int perfect;           /* Relic Race with every time crate broken */
    int race_time;         /* Relic Race time after the crate bonus, in ticks */
    int forced_loss;       /* AP_RaceAttempt_IsForcedLoss, a received DeathLink */
    int cup_final;         /* this cup leg result is the last standings */
    int cup_won;           /* the cup was won on points (with cup_final) */
} ap_xroute_result;

#define AP_XROUTE_AWARD_MAX 20 /* four cup legs of five podium rungs */
typedef struct ap_xroute_award {
    int64_t trophy;        /* Trophy Race check, also a ctr_first CTR Challenge's paired Trophy */
    int64_t token;         /* CTR Token check, separate from the Trophy */
    int64_t relic[3];      /* reached relic tier checks */
    int64_t perfect;       /* Relic Race Perfect */
    int64_t leg_victory;   /* Cup Leg Victory */
    int64_t cup_win;       /* ordinary cup Win or Gem Cup Gem */
    int64_t cup_sweep;     /* Win All Legs */
    int64_t crystal;       /* Crystal Challenge */
    int final_next;        /* a final of two races goes on: ap_xroute_final_next */
    int garage_won;        /* garage index of a won garage cup, else -1: send through the boss reward path */
    int64_t boss;          /* Boss Race check of a won AP_XROUTE_BOSS route, listed in codes */
    int64_t oxide_first;   /* N. Oxide's Challenge, also when an optional one is skipped by the final win */
    int64_t oxide_final;   /* N. Oxide's Final Challenge */
    int count;
    int64_t codes[AP_XROUTE_AWARD_MAX]; /* every code above, unchecked only, in this order */
} ap_xroute_award;

void ap_xroute_session_init(ap_xroute_session *s);

/* 0 delegates to standalone play only without a plan. Unsupported kinds
 * stay locked (1), missing or empty pads stay closed (5). */
int ap_xroute_pad_state(const ap_xroute_io *io, int physical);

/* One answer for a hub pad, which the host's display and its entry both use.
 * `enterable` is the result of a dry run of ap_xroute_enter for `mode` on a
 * copy of the session, so the pad cannot look open and refuse, or look closed
 * and admit. `coop` is the profile's partner count above one: the pilot has
 * no co-op routing yet, so a co-op profile sees every AP pad closed. The
 * requirement rows are the pad's stage-1 rule and its hub Key floor (or each
 * drawn hub gate still closed) as
 * received tallies; `item` is an AP_IDX offset for a single-item row and -1
 * for a sum over `mask`. An unoccupied pad is closed with no rows. */
#define AP_XROUTE_VIEW_ROWS 3
typedef struct ap_xroute_pad_row {
    int item;          /* AP_IDX_* for one item, -1 for a sum over mask */
    unsigned mask;     /* item offsets counted */
    int owned, needed;
} ap_xroute_pad_row;
typedef struct ap_xroute_pad_view {
    int state;         /* ap_xroute_pad_state */
    int enterable;     /* ap_xroute_enter(mode) would arm a route now */
    int refusal;       /* AP_XROUTE_* code of the dry run, OK when enterable */
    int mode;          /* the mode an entry arms, -1 without one */
    int host_level;    /* engine LevelID named by the title and loaded on entry, -1 */
    int complete;      /* state 3: nothing left behind the pad */
    int row_count;
    ap_xroute_pad_row rows[AP_XROUTE_VIEW_ROWS];
} ap_xroute_pad_view;
#define AP_XROUTE_E_COOP 100   /* refused for a profile with a partner */
#define AP_XROUTE_E_HUB 101    /* the pad stands in another hub */
int ap_xroute_pad_view_of(const ap_xroute_session *s, const ap_xroute_io *io, int physical, int hub, int coop,
                          ap_xroute_pad_view *out);

/* Arm a route. A track pad needs `mode`; an arena or cup pad takes -1, and a
 * cup starts at leg 0. Fails without a live AP answer; never falls back to a level. */
int ap_xroute_enter(ap_xroute_session *s, const ap_xroute_io *io, int physical, int mode, ap_xroute *out);

/* Pilot challenge support. Probe resolves the selected mode on a copy.
 * A successful probe validates the room only. The host still needs its own
 * staging and finish hooks before offering a start. */
#define AP_XROUTE_E_PLACEMENTS 102
#define AP_XROUTE_E_LETTERS 103
#define AP_XROUTE_E_CLOCK 105
int ap_xroute_probe_challenge(const ap_xroute_session *s, const ap_xroute_io *io, int physical,
                              int hub, int coop, int mode, ap_xroute *preview);
/* mode and level must be observed from the actual race. Pass the original
 * attempt, never the latest session row in place of its identity. */
int ap_xroute_finish_challenge(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route,
                               int mode, int level, const ap_xroute_result *result, ap_xroute_award *award);

/* N. Oxide's garage (AP_XROUTE_OXIDE) asks AP_OxideGarageEvaluate which of his
 * two races it offers. `final` names the Final Challenge. Five rivals in one
 * race stay unavailable.
 *
 * The four ordinary garages (0..3), read from the plan's validated `bosses`
 * record. `available` says this host can stage the encounter with the
 * garage's inherited attack or its composed kit. A custom venue without its
 * verified files stays unavailable, never replaced by the retail race. `enterable` is a dry run of ap_xroute_enter_boss. A beaten garage stays
 * enterable, as AP_BossGarageOpen keeps it. `cup` says the garage holds a boss
 * cup: enter it with ap_xcup_enter on pad AP_CONTENT_GARAGE_CUP_PAD + garage. */
typedef struct ap_xroute_boss_view {
    int available;
    int enterable;
    int refusal;       /* AP_XROUTE_* code of the dry run, OK when enterable */
    int complete;      /* the server has the Boss Race check */
    int host_level;    /* venue LevelID or a cup's first leg, -1 when unavailable */
    int opponent;      /* engine character id, -1 when unavailable */
    int final;         /* the garage offers N. Oxide's Final Challenge */
    int cup;           /* four races on points */
} ap_xroute_boss_view;
int ap_xroute_boss_view_of(const ap_xroute_session *s, const ap_xroute_io *io, int garage, int hub, int coop,
                           ap_xroute_boss_view *out);
int ap_xroute_enter_boss(ap_xroute_session *s, const ap_xroute_io *io, int garage, ap_xroute *out);

/* A restart of the live race: same route, new attempt. A restarted cup leg
 * ends the sweep attempt, as AP_ContentCupOnLoadRequested does. */
int ap_xroute_restart(ap_xroute_session *s, ap_xroute *out);

/* The second race of a won first one. A restart from there goes back to the
 * first race, so the host loads the route's level again. */
int ap_xroute_final_next(ap_xroute_session *s, const ap_xroute_io *io, ap_xroute *out);

/* The next leg of the live cup, after the current leg's result. */
int ap_xroute_next_leg(ap_xroute_session *s, const ap_xroute_io *io, ap_xroute *out);

/* Engine LevelID of a leg of the route's cup, read from the AP pad. This is
 * what the host uses instead of AdventureSession_CupTrack. -1 when invalid. */
int ap_xroute_cup_leg_host(const ap_xroute_io *io, const ap_xroute *route, int leg);

/* 1 while `route` is the live route of the session and the bound room and
 * epoch still match. A changed room or epoch clears the session. */
int ap_xroute_is_live(ap_xroute_session *s, const ap_xroute *route);

/* Podium rungs of the live race for `place` (1 is first). A held position pays
 * the three held rungs, `finished` also the two finish rungs. The route stays
 * live, so call it before the result that ends it. */
int ap_xroute_rungs(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route, int place, int finished,
                    ap_xroute_award *award);
/* Rungs still owed for a Trophy Race or Cup Leg Victory the server already has. */
int ap_xroute_won_rungs(const ap_xroute_io *io, int physical, ap_xroute_award *award);

/* The live race's per-track checks: Complete One Lap for the player's first
 * completed lap, and Reach 10 Wumpa. A cup leg pays its own track's check and
 * a boss race its venue's. The route stays live, so call it before the result
 * that ends it. A race without the check gives an empty award. */
#define AP_XROUTE_CHECK_LAP 0
#define AP_XROUTE_CHECK_WUMPA 1
int ap_xroute_track_check(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route, int check,
                          ap_xroute_award *award);

/* The weapon crate, Wumpa crate and loose fruit checks of a race's track by
 * level order, or NULL without any. A Relic Race has none. */
const ctr_content_sanity *ap_xroute_sanity(const ap_xroute *route);

/* The pickup check of crystal `ordinal` (0..19). The route stays live. */
int ap_xroute_crystal(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route, int ordinal,
                      ap_xroute_award *award);
/* A completed Crystal Challenge ends the route. Fewer crystals than the target
 * are AP_XROUTE_E_ARG and keep it, so a retry can still win. */
int ap_xroute_finish_arena(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route, int collected,
                           ap_xroute_award *award);

/* The engine's bossID of a boss race: 0 to 3 the garages, 4 and 5 N. Oxide's two races. */
int ap_xroute_boss_id(const ap_xroute *route);
/* The room's time for a Relic tier of a pad's track, or -1. */
int ap_xroute_relic_target(const ap_xroute_io *io, const ctr_content_pad *pad, int tier);
/* Consume the result of `route`. AP_XROUTE_OK fills `award` (possibly empty);
 * anything else leaves it empty. A standalone race and a final cup leg end
 * the route; a non-final leg waits for ap_xroute_next_leg. */
int ap_xroute_finish(ap_xroute_session *s, const ap_xroute_io *io, const ap_xroute *route,
                     const ap_xroute_result *result, ap_xroute_award *award);

/* Hub arrival, quit, or load failure: drop the live route. */
void ap_xroute_clear(ap_xroute_session *s);

/* Expanded's own Adventure grants (AdventureSession_Grant and the reward bits
 * it writes). Never in an AP session, also before the plan is bound. */
int ap_xroute_local_grant_allowed(int ap_session);

/* Expanded settings that open gates or replace AP content. The effective copy
 * is all zero in an AP session; the player's own values are never written. */
typedef struct ap_xroute_bypass {
    int unlock_all_portals, unlock_all_gates, unlock_all_doors;
    int adventure_randomizer, chaos_effects;
} ap_xroute_bypass;
void ap_xroute_effective_bypass(int ap_session, const ap_xroute_bypass *user, ap_xroute_bypass *effective);

#ifdef __cplusplus
}
#endif
#endif /* CTR_AP */
#endif
