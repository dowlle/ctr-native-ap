#pragma once

#include <stdbool.h>
#include <stdint.h>

// One missing file set. Review positions are transient, never saved to the card.
// No entrance, player, endpoint, path or credentials are kept here.
struct APSeedRequirement
{
	unsigned long long room;
	char title[129], author[129], revision[65];
	char lev[65], vrm[65];
	uint32_t levBytes, vrmBytes;
	unsigned uses; // AP_XVENUE_ races the room runs on it, 0 when an older build saved this
	int course, courses, index, count;
	bool relic;
};

enum APSeedMatch
{
	AP_SEED_MISSING,
	AP_SEED_EDITION,
	AP_SEED_NO_AI,
	AP_SEED_DISABLED,
	AP_SEED_ENABLE_FAILED,
	AP_SEED_INSTALLED,
};

void APSeedRequirements_Reset(void);
// Copy the complete ordered list before the room plan is released.
void APSeedRequirements_Capture(const int *sources, int count);
bool APSeedRequirements_Read(int index, struct APSeedRequirement *out);
enum APSeedMatch APSeedRequirements_Check(const struct APSeedRequirement *seed, bool enable, char source[128]);
