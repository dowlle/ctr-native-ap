#pragma once

#include <stdbool.h>

struct APSeedRequirement;
struct NativeContentImportFolder;
// One review installs at most this many tracks. A room can name more, and the
// next lookup fetches the rest.
enum { AP_SEED_IMPORT_MAX = 64 };
enum APSeedImportStage
{
	AP_IMPORT_IDLE,
	AP_IMPORT_CHECKING,
	AP_IMPORT_CONFIRM,
	AP_IMPORT_FETCHING,
	AP_IMPORT_REVIEW,
	AP_IMPORT_FAILED,
};

struct APSeedImportSet
{
	int track, lev, vrm; // track is 0 when Saphi cannot supply this file set
	bool staged;
};

struct APSeedImport
{
	enum APSeedImportStage stage;
	char message[64];
	int count, current, available, staged, failures;
	bool stopping;
	struct APSeedImportSet sets[AP_SEED_IMPORT_MAX];
	char scratch[1024];
};

// Only called from the disconnected This Seed page. The same file sets, in the
// same order, are passed until the job is closed. cancel ends a running batch
// after its current track, and keeps what was downloaded for the review.
void APSeedImport_Update(struct APSeedImport *job, const struct APSeedRequirement *seeds, int count, bool lookup, bool confirm, bool cancel);
// The staged file sets for Expanded's review, at most AP_SEED_IMPORT_MAX. Their text points into seeds.
int APSeedImport_Folders(const struct APSeedImport *job, const struct APSeedRequirement *seeds,
                         struct NativeContentImportFolder *folders);
void APSeedImport_Close(struct APSeedImport *job);
// Removes the temporary folder of a failed or unfinished download when the game closes.
void APSeedImport_Shutdown(void);
