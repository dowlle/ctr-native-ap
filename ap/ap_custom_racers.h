#ifndef AP_CUSTOM_RACERS_H
#define AP_CUSTOM_RACERS_H

// Racers a room adds to the 16 retail ones. A room numbers them from 16 up, in
// its own order. The room carries every fact; only the art comes from the
// player's library, found by `id`.
#define AP_CUSTOM_RACER_FIRST 16
#define AP_CUSTOM_RACER_MAX 128
#define AP_RACER_MAX (AP_CUSTOM_RACER_FIRST + AP_CUSTOM_RACER_MAX)

// Each racer owns 16 item numbers from its block's first one. That first number
// is also the location of its Hit check.
#define AP_CUSTOM_RACER_ITEM_BASE 35150000L
#define AP_CUSTOM_RACER_ITEM_STRIDE 16
#define AP_CUSTOM_RACER_BLOCKS 2564 // 2500 indexed, then 64 private places
enum
{
	AP_CUSTOM_RACER_ITEM_UNLOCK = 0,
	AP_CUSTOM_RACER_ITEM_COMBINED = 1, // the unlock and every Boost in one line
	AP_CUSTOM_RACER_ITEM_BOOST = 2,
	AP_CUSTOM_RACER_ITEM_SLIDES = 3,
	AP_CUSTOM_RACER_ITEM_FIRE = 4,
	AP_CUSTOM_RACER_ITEM_STATS = 5, // top speed, acceleration, turning
	AP_CUSTOM_RACER_ITEM_RIVAL = 8, // brings a rivals-only racer onto the grid
};

// "Progressive <racer>" of the originals, in the AP world's roster order like
// their unlock items. The first copy unlocks the racer and every later one is a
// Boost rank. Whoever the player starts as needs no unlock.
#define AP_COMBINED_RACER_ITEM_FIRST 35010217L
#define AP_COMBINED_RACER_ITEM_COUNT 16

static inline int AP_CombinedBoost(int copies, int starter)
{
	return copies > 0 && !starter ? copies - 1 : copies;
}

// A room's racer team as one mask: 0 without a team, else this flag and a bit for
// each original racer in it. Every playable racer from 16 up belongs to the team.
#define AP_RACER_TEAM_ON (1u << AP_CUSTOM_RACER_FIRST)

// An original racer the player can never drive, because the team leaves them out.
static inline int AP_RacerOutsideTeam(unsigned team, int racer)
{
	return team != 0 && racer >= 0 && racer < AP_CUSTOM_RACER_FIRST && !(team & (1u << racer));
}

struct ctr_custom_racer
{
	char key[65], id[256], name[65];
	int base;    // engine character whose kart, voice and missing art it uses
	int klass;   // 0 balanced, 1 acceleration, 2 speed, 3 turning
	long item;   // first of its item numbers
	int rival_only; // never playable; these come after the playable ones
	int surprise;   // races only in the Final Challenge
};

#endif
