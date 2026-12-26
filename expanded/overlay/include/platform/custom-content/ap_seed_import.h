#pragma once

#include <stdbool.h>

struct APSeedRequirement;
enum APSeedImportStage
{
	AP_IMPORT_IDLE,
	AP_IMPORT_CHECKING,
	AP_IMPORT_CONFIRM,
	AP_IMPORT_FETCHING,
	AP_IMPORT_REVIEW,
	AP_IMPORT_FAILED,
};

struct APSeedImport
{
	enum APSeedImportStage stage;
	const char *message;
	int track, lev, vrm;
	char scratch[1024], folder[1024];
};

// Only called from the disconnected This Seed page. The room snapshot remains
// fixed until the user returns or opens Expanded's review of the staged pair.
void APSeedImport_Update(struct APSeedImport *job, const struct APSeedRequirement *seed, bool lookup, bool confirm);
void APSeedImport_Close(struct APSeedImport *job);
