#ifndef AP_SOLO_EXPANDED_H
#define AP_SOLO_EXPANDED_H
/* What Play Solo needs from an Expanded host: the tracks in Expanded's own
 * library and the save slots that belong to a solo room. The host answers on
 * the game thread; everything else is in ap_solo.cpp. */
#ifdef __cplusplus
extern "C" {
#endif

enum { AP_SOLO_HOST_ARCADE = 1, AP_SOLO_HOST_LETTERS = 2, AP_SOLO_HOST_RELIC = 4 };
struct APSoloHostTrack
{
	char lev[1024], vrm[1024];
	char title[128], author[128];
	unsigned modes;  /* the races Expanded lets the installed files run */
	int relic[3];    /* sapphire, gold, platinum in 960 ticks a second */
};
/* The enabled tracks, at most `max` of them. Without rows it only counts. */
int AP_Solo_HostTracks(struct APSoloHostTrack *rows, int max);
/* After a preset description, snapshot each active library entry for the
 * picker. A NULL parent identifies a racer, "" a skin of a retail racer. */
int AP_Solo_OfferCharacter(const char *id, const char *name, int base, int engine, const char *parent);
/* The host also answers AP_SaveRoom_FindSolo (ap_save_room.h): the save slot that
 * plays this room, for one player or, with NULL, for any of them. */

#ifdef __cplusplus
}
#endif
#endif
