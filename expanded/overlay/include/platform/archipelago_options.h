#pragma once
#include <stdbool.h>

// Zero is the Testing default for each client-side preference.
enum { AP_SHOW_ALL, AP_SHOW_IMPORTANT, AP_SHOW_NONE };
enum { AP_RACE_BOTH, AP_RACE_PROGRESSION, AP_RACE_COMPACT };
struct APOptions { int feed, banners, hideBank, selector, trapTime, deathLink, sendFall, sendHit, sendLoss;
	// Later additions: 0 keeps the native client's default for each.
	int trackMusic, steadyMap, plainBoxes, boxNumbers, pickupNumbers, partialPads, difficulty, muteCue; };
// Seed, off, mask reset, race loss, weapon hit. Each send row is seed, off or on.
enum { AP_DEATH_RECEIVE_CHOICES = 5, AP_DEATH_SEND_CHOICES = 3 };
enum { AP_TRAP_TIMES = 9, AP_DIFFICULTIES = 6 };
// Seconds a timed trap lasts. Zero is a full race.
static inline int APOptions_TrapSeconds(struct APOptions p)
{
	static const int seconds[AP_TRAP_TIMES] = {15, 20, 25, 30, 45, 60, 90, 0, 10};
	return (unsigned)p.trapTime < AP_TRAP_TIMES ? seconds[p.trapTime] : seconds[0];
}
static inline bool APOptions_Valid(struct APOptions p)
{
	return (unsigned)p.feed <= AP_SHOW_NONE && (unsigned)p.banners <= AP_RACE_COMPACT &&
	       (unsigned)p.hideBank <= 1 && (unsigned)p.selector <= 2 && (unsigned)p.trapTime < AP_TRAP_TIMES &&
	       (unsigned)p.deathLink < AP_DEATH_RECEIVE_CHOICES && (unsigned)p.sendFall < AP_DEATH_SEND_CHOICES &&
	       (unsigned)p.sendHit < AP_DEATH_SEND_CHOICES && (unsigned)p.sendLoss < AP_DEATH_SEND_CHOICES &&
	       (unsigned)p.trackMusic <= 1 && (unsigned)p.steadyMap <= 1 && (unsigned)p.plainBoxes <= 1 &&
	       (unsigned)p.boxNumbers <= 1 && (unsigned)p.pickupNumbers <= 1 && (unsigned)p.partialPads <= 1 &&
	       (unsigned)p.difficulty < AP_DIFFICULTIES && (unsigned)p.muteCue <= 1;
}
struct APOptions APCard_Options(void);
bool APCard_SaveOptions(struct APOptions options);
bool APCard_SetCueMuted(bool muted);
