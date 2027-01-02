#include <platform/custom-content/ap_seed_import.h>
#include <game/230/custom-content/APSeedRequirements.h>
#include <platform/custom-content/native_content_import.h>
#include <platform/native_assets.h>
#include <ap_expanded_venue.h>
#include <ap_custom_track_download.h>
#include <ap_track_consent.h>
#include <ap_track_registry.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <string.h>


// The import whose temporary folder is on disk, so closing the game can find it.
static struct APSeedImport *s_stagedImport;

static void ImportFail(struct APSeedImport *job, const char *why)
{
	job->stage = AP_IMPORT_FAILED;
	snprintf(job->message, sizeof job->message, "%s", why);
}

static bool ImportMatch(const struct APSeedRequirement *r, struct ApTrackRegistryMatch *match)
{
	return ap_track_registry_lookup(r->lev, r->levBytes, r->vrm, r->vrmBytes, match) == AP_TRACK_REGISTRY_MATCH;
}

static bool ImportPermitted(const struct ApTrackRegistryMatch *match)
{
	return ap_track_permission(match->saphi_track_id, 0, AP_TRACK_PERMISSION_UNKNOWN, match->track_key) == AP_TRACK_PERMISSION_ALLOW;
}

static void ImportLookup(struct APSeedImport *job, const struct APSeedRequirement *seeds)
{
	char registryError[2] = {0}, consentError[2] = {0};
	const int index = ap_track_registry_status(NULL, registryError, sizeof registryError);
	const int consent = ap_track_consent_status(NULL, consentError, sizeof consentError);
	if (index == AP_TRACK_REGISTRY_LOADING || consent == AP_TRACK_CONSENT_LOADING) { return; }
	if (index != AP_TRACK_REGISTRY_DONE || consent != AP_TRACK_CONSENT_DONE || registryError[0] || consentError[0])
	{
		ImportFail(job, "REGISTRY UNAVAILABLE");
		return;
	}
	bool refused = false;
	job->available = 0;
	for (int i = 0; i < job->count; ++i)
	{
		struct ApTrackRegistryMatch match;
		if (!ImportMatch(&seeds[i], &match)) { continue; }
		if (!ImportPermitted(&match)) { refused = true; continue; }
		job->sets[i] = (struct APSeedImportSet){.track = match.saphi_track_id, .lev = match.lev_download_id, .vrm = match.vrm_download_id};
		++job->available;
	}
	if (!job->available) { ImportFail(job, refused ? "DOWNLOAD NOT PERMITTED" : "EDITION UNAVAILABLE"); return; }
	job->stage = AP_IMPORT_CONFIRM;
	if (job->count == 1) { snprintf(job->message, sizeof job->message, "SAPHI DOWNLOAD AVAILABLE"); }
	else { snprintf(job->message, sizeof job->message, "SAPHI HAS %d OF %d", job->available, job->count); }
}

static void ImportPairPath(const struct APSeedImport *job, int set, char *path, size_t size)
{
	snprintf(path, size, "%s/pair-%d", job->scratch, set);
}

// Use a local identifier for Expanded's folder name, never a room string.
static bool ImportFolderPath(const struct APSeedImport *job, const struct APSeedRequirement *r, int set, char *path, size_t size)
{
	const int n = snprintf(path, size, "%s/Saphi %d %.8s%.8s", job->scratch, job->sets[set].track, r->lev, r->vrm);
	return n >= 0 && (size_t)n < size;
}

static void ImportFinish(struct APSeedImport *job)
{
	if (job->staged) { job->stage = AP_IMPORT_REVIEW; }
	else { ImportFail(job, job->stopping ? "DOWNLOAD STOPPED" : "DOWNLOAD OR HASH FAILED"); }
}

// Starts the next available file set, or ends the batch.
static void ImportNext(struct APSeedImport *job, const struct APSeedRequirement *seeds)
{
	// Two failures in a row are the connection or the server, not one track.
	while (!job->stopping && job->failures < 2 && ++job->current < job->count)
	{
		const struct APSeedImportSet *set = &job->sets[job->current];
		const struct APSeedRequirement *r = &seeds[job->current];
		if (!set->track) { continue; }
		// The author's answer may have changed since the confirmation.
		struct ApTrackRegistryMatch match;
		if (!ImportMatch(r, &match) || match.saphi_track_id != set->track || match.lev_download_id != set->lev ||
		    match.vrm_download_id != set->vrm || !ImportPermitted(&match))
		{
			if (job->count == 1) { ImportFail(job, "RECHECK PERMISSION"); return; }
			continue;
		}
		char root[sizeof job->scratch + 16];
		ImportPairPath(job, job->current, root, sizeof root);
		if (ap_custom_track_download_start_registry(job->scratch, root, set->track, set->lev, set->vrm,
		                                            r->lev, r->levBytes, r->vrm, r->vrmBytes))
		{
			job->stage = AP_IMPORT_FETCHING;
			return;
		}
		++job->failures;
	}
	ImportFinish(job);
}

static void ImportDownload(struct APSeedImport *job, const struct APSeedRequirement *seeds)
{
	char scratch[sizeof job->scratch];
	SDL_PathInfo info;
	const int n = snprintf(scratch, sizeof scratch, "%s/.ap-import-%llu", NativeAssets_GetAssetDir(),
	                       (unsigned long long)SDL_GetTicksNS());
	if (n < 0 || (size_t)n >= sizeof scratch || SDL_GetPathInfo(scratch, &info) || !SDL_CreateDirectory(scratch))
	{
		ImportFail(job, "CANNOT CREATE TEMP FOLDER");
		return;
	}
	memcpy(job->scratch, scratch, (size_t)n + 1);
	s_stagedImport = job;
	job->current = -1;
	ImportNext(job, seeds);
}

static void ImportPoll(struct APSeedImport *job, const struct APSeedRequirement *seeds)
{
	const int state = ap_custom_track_download_status(NULL, 0);
	if (state == AP_CT_DOWNLOAD_RUNNING)
	{
		const int wait = ap_custom_track_download_busy(NULL, 0);
		int position = 0;
		for (int i = 0; i <= job->current; ++i) { position += job->sets[i].track != 0; }
		if (job->stopping) { snprintf(job->message, sizeof job->message, "STOPPING AFTER THIS TRACK"); }
		else if (wait) { snprintf(job->message, sizeof job->message, "SAPHI IS BUSY. WAITING %d S", wait); }
		else if (job->available == 1) { snprintf(job->message, sizeof job->message, "DOWNLOADING FROM SAPHI"); }
		else { snprintf(job->message, sizeof job->message, "DOWNLOADING %d OF %d", position, job->available); }
		return;
	}
	// The native worker publishes a pinned LEV and VRM under its root's original.
	char original[sizeof job->scratch + 32], folder[1024];
	ImportPairPath(job, job->current, original, sizeof original);
	strcat(original, "/original");
	if (state == AP_CT_DOWNLOAD_SUCCEEDED && ImportFolderPath(job, &seeds[job->current], job->current, folder, sizeof folder) &&
	    SDL_RenamePath(original, folder))
	{
		job->sets[job->current].staged = true;
		++job->staged;
		job->failures = 0;
	}
	else { ++job->failures; }
	ImportNext(job, seeds);
}

int APSeedImport_Folders(const struct APSeedImport *job, const struct APSeedRequirement *seeds,
                         struct NativeContentImportFolder *folders)
{
	int count = 0;
	for (int i = 0; i < job->count; ++i)
	{
		struct NativeContentImportFolder *f = &folders[count];
		if (!job->sets[i].staged || !ImportFolderPath(job, &seeds[i], i, f->path, sizeof f->path)) { continue; }
		f->title = seeds[i].title;
		f->author = seeds[i].author;
		f->relic = seeds[i].relic;
		++count;
	}
	return count;
}

static void ImportRemovePair(const char *folder)
{
	char file[1100];
	snprintf(file, sizeof file, "%s/track.lev", folder);
	SDL_RemovePath(file);
	snprintf(file, sizeof file, "%s/track.vrm", folder);
	SDL_RemovePath(file);
	SDL_RemovePath(folder);
}

// Our own folder holds only Saphi folders with two files and the worker's empty ones.
static SDL_EnumerationResult SDLCALL ImportRemoveEntry(void *context, const char *directory, const char *name)
{
	(void)context;
	char path[1100], original[1120];
	snprintf(path, sizeof path, "%s%s", directory, name);
	snprintf(original, sizeof original, "%s/original", path);
	ImportRemovePair(original);
	ImportRemovePair(path);
	return SDL_ENUM_CONTINUE;
}

void APSeedImport_Close(struct APSeedImport *job)
{
	if (job->stage == AP_IMPORT_FETCHING) { return; }
	if (job->scratch[0])
	{
		SDL_EnumerateDirectory(job->scratch, ImportRemoveEntry, NULL);
		SDL_RemovePath(job->scratch);
	}
	if (s_stagedImport == job) { s_stagedImport = NULL; }
	*job = (struct APSeedImport){0};
}

void APSeedImport_Shutdown(void)
{
	struct APSeedImport *job = s_stagedImport;
	if (!job) { return; }
	// The download worker was stopped by its own exit handler, which runs first
	// (ap_track_jobs.h). Its result no longer matters.
	if (job->stage == AP_IMPORT_FETCHING) { job->stage = AP_IMPORT_FAILED; }
	APSeedImport_Close(job);
}

void APSeedImport_Update(struct APSeedImport *job, const struct APSeedRequirement *seeds, int count, bool lookup, bool confirm, bool cancel)
{
	switch (job->stage)
	{
	case AP_IMPORT_IDLE:
	case AP_IMPORT_FAILED:
		if (lookup && count > 0 && count <= AP_SEED_IMPORT_MAX)
		{
			APSeedImport_Close(job);
			// Only the two public lists are fetched here. A second action
			// is required to send the requests for the tracks to Saphi.
			ap_track_registry_refresh(NULL);
			ap_track_consent_refresh(NULL);
			job->count = count;
			job->stage = AP_IMPORT_CHECKING;
			snprintf(job->message, sizeof job->message, "CHECKING REGISTRY");
		}
		break;
	case AP_IMPORT_CHECKING: ImportLookup(job, seeds); break;
	case AP_IMPORT_CONFIRM:
		if (confirm) { ImportDownload(job, seeds); }
		break;
	case AP_IMPORT_FETCHING:
		job->stopping |= cancel;
		ImportPoll(job, seeds);
		break;
	case AP_IMPORT_REVIEW: break;
	}
}
