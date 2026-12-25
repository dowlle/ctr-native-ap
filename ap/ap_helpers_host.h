#ifndef AP_HELPERS_HOST_H
#define AP_HELPERS_HOST_H
/* What ap_tizi.c, ap_turbogrant.c and ap_blue_fire.c need from an Expanded
 * host. The host decides which races they run in; the rules stay in those
 * files. Included only under CTR_EXPANDED_AP. */
void AP_LogLine(const char *msg);

/* Replaces one flame colour table with another. Writes nothing when video memory
 * holds neither table, as with other disc regions or replaced textures. */
void AP_FlameHostSwap(RECT *where, u32 *to, u32 *from);
/* Whether the running race serves the pinned Tizi Madness files (native_tizi_madness.h). */
int AP_TiziMadnessHostTrack(const struct GameTracker *g);
#endif
