#ifndef AP_DEATHLINK_HOST_H
#define AP_DEATHLINK_HOST_H
/* What ap_deathlink.c needs from an Expanded host. The rules stay in
 * ap_deathlink.c; the host supplies the Options rows, the item feed and the
 * stakes of its own race routes. Included only under CTR_EXPANDED_AP. */

/* -1 follows the seed. The receive row uses CTR_DL_*, the send rows 0 and 1. */
#define AP_DL_ROW      AP_DeathLinkHostRow(0)
#define AP_DL_ROW_FALL AP_DeathLinkHostRow(1)
#define AP_DL_ROW_HIT  AP_DeathLinkHostRow(2)
#define AP_DL_ROW_LOSS AP_DeathLinkHostRow(3)
int AP_DeathLinkHostRow(int row);

/* This host has no Play Solo. */
#define AP_DL_SOLO 0

void AP_LogLine(const char *msg);
void AP_FeedDeathLinkLine(const char *text, int ignored);

#endif
