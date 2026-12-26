#ifndef AP_TRAP_HOST_H
#define AP_TRAP_HOST_H
/* What ap_traps.c needs from an Expanded host. The rules, the schedule and the
 * effects stay in ap_traps.c; the host supplies the room, the kart it may touch
 * and the presentation. Included only under CTR_EXPANDED_AP. */
#include "ap_feed_lines_logic.h"
#include "ap_capability.h" /* AP_CAP_BOOST_* */
#include "ap_surface.h"
#include "ap_democam.h"

#define AP_TRAP_DRIVERS     ((int)(sizeof sdata->gGT->drivers / sizeof sdata->gGT->drivers[0]))
#define AP_TRAP_DURATION_MS AP_TrapHostDurationMs()
#define AP_TRAP_PAD_SHARED  0 /* every driving call edits a fresh copy of the pad */

#if defined(CTR_AP_LAP_UPLOAD)
#include "ap_navrec.h"
#else
/* Isolated trap tests have no lap recorder. */
#define AP_NavRec_NoteKartEffect()     ((void)0)
#define AP_NavRec_NotePhysicsEffect()  ((void)0)
#define AP_NavRec_NoteBoostGrant(kind) ((void)0)
#endif

void AP_LogLine(const char *msg);
int AP_WumpaRaceCount(struct Driver *driver);
void AP_FeedTrapLine(int effect, int slot, unsigned seq, int stage, const char *text, int racing);
void AP_FeedTrapReissue(int effect, int oldSlot, unsigned oldSeq, int slot, unsigned seq);
void AP_DeathLinkSuppressSelfInflicted(int on);
int AP_TrapHostDurationMs(void);
int AP_TrapHostCanSlide(void);
int AP_TrapHostHasFillPickups(const struct GameTracker *game);
/* Start at cursor zero. Each running effect owns one slot, including
 * refreshed copies. A negative remainder means the rest of the race. */
int AP_TrapNextTimer(int *cursor, int *remainingMs);

#endif
