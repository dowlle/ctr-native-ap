#ifndef AP_EXPANDED_VENUE_H
#define AP_EXPANDED_VENUE_H
/* The custom tracks of a room on an Expanded host.
 *
 * Every custom track file pair a room can race is a source: a package's main
 * pair, its separate Relic Race pair, or one of the two Cortex Vortex pairs. This
 * owns which sources the plan races and what proves an installed track is that
 * exact edition. The host owns where installed tracks are and which level ID
 * they have. Titles, folder names and Expanded's own track identity are never
 * evidence. Functions answer 0 unless everything held, with a one-line reason. */
#ifdef CTR_AP
#include <stddef.h>
#include <stdint.h>
#include "ap_content_plan.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { AP_XVENUE_LEV, AP_XVENUE_VRM };
enum { AP_XVENUE_CORTEX = 2 * AP_CONTENT_MAX_PACKAGES, AP_XVENUE_CORTEX_RELIC, AP_XVENUE_SOURCES };
static inline int ap_xvenue_source(int package, int relic) { return 2 * package + (relic != 0); }

/* A copy, so it outlives the parsed plan until the level load is verified. */
typedef struct ap_xvenue_pin {
    int source; /* -1 without a room */
    uint64_t room_identity, plan_epoch;
    char lev_sha256[65], vrm_sha256[65];
    uint32_t lev_bytes, vrm_bytes;
} ap_xvenue_pin;

/* The source each kind of race loads, or -1 for an original track. */
int ap_xvenue_pad_source(const ctr_content_pad *pad, int mode);
int ap_xvenue_leg_source(const ctr_content_leg *leg);
int ap_xvenue_garage_source(int garage);
/* The sources of N. Oxide's two challenges, the final's by race. -1 for an
 * original track or no such race. */
int ap_xvenue_first_source(void);
int ap_xvenue_final_source(int leg);

/* AP_XVENUE_* uses of a source in the bound plan, 0 for none. */
#define AP_XVENUE_RACE 1u   /* against computer racers */
#define AP_XVENUE_LETTERS 2u /* a CTR Challenge */
#define AP_XVENUE_SEATS 8u  /* only its weapon crates, for the item boxes of a separate Relic pair */
#define AP_XVENUE_RELIC 4u  /* a Relic Race */
unsigned ap_xvenue_uses(int source);
/* The same without what the room adds itself: what the files must have. */
unsigned ap_xvenue_file_uses(int source);

/* Whether this host can stage every custom race of the bound plan. */
int ap_xvenue_plan_supported(char *why, size_t size);
/* Run after binding, including in rooms with no custom tracks. */
int ap_xvenue_boxes_supported(char *why, size_t size);
int ap_xvenue_pin_of(int source, ap_xvenue_pin *pin);
/* Where the client stands the letters of a CTR Challenge itself: x, y, z and yaw
 * for each slot. NULL when the track brings its own. */
const int16_t (*ap_xvenue_letter_anchors(const ctr_content_pad *pad))[4];
/* The track's name in the room. */
const char *ap_xvenue_title(int source);
/* The original race track (0..17) whose bank and song a source plays without a
 * song of its own, or -1. The same for every race and retry of one room.
 * oxide_final: N. Oxide's Final Challenge, where Cortex Vortex keeps its pin. */
int ap_xvenue_fallback_music(int source, int oxide_final);
/* The same outside a room, from a key that names the installed track. */
int ap_xvenue_offline_music(const char *key);
/* Reads both files, compares both hashes and measures the package's claims. */
int ap_xvenue_check_files(const ap_xvenue_pin *pin, const char *lev, const char *vrm, char *why, size_t size);
/* The bytes about to be handed to the loader, without sector padding. */
/* The weapon crates of an installed source, x/y/z/yaw in table order. Reads and
 * hashes the files again. Returns how many there are, or -1. */
long ap_xvenue_weapon_crates(int source, const char *lev, const char *vrm, short (*rows)[4], long max);
int ap_xvenue_check_bytes(const ap_xvenue_pin *pin, int role, const void *data, size_t bytes);

#ifdef __cplusplus
}
#endif
#endif /* CTR_AP */
#endif
