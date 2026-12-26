#include <platform/custom-content/ap_seed_import.h>
#include <game/230/custom-content/APSeedRequirements.h>
#include <platform/native_assets.h>
#include <ap_custom_track_download.h>
#include <ap_track_consent.h>
#include <ap_track_registry.h>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_timer.h>
#include <stdio.h>
#include <string.h>

static void ImportFail(struct APSeedImport *job, const char *why)
{
	job->stage = AP_IMPORT_FAILED;
	job->message = why;
}

static bool ImportAllowed(const struct APSeedImport *job, const struct APSeedRequirement *r)
{
	struct ApTrackRegistryMatch match;
	return ap_track_registry_lookup(r->lev, r->levBytes, r->vrm, r->vrmBytes, &match) == AP_TRACK_REGISTRY_MATCH &&
	       match.saphi_track_id == job->track && match.lev_download_id == job->lev && match.vrm_download_id == job->vrm &&
	       ap_track_permission(job->track, 0, AP_TRACK_PERMISSION_UNKNOWN, match.track_key) == AP_TRACK_PERMISSION_ALLOW;
}

static void ImportLookup(struct APSeedImport *job, const struct APSeedRequirement *r)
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
	struct ApTrackRegistryMatch match;
	if (ap_track_registry_lookup(r->lev, r->levBytes, r->vrm, r->vrmBytes, &match) != AP_TRACK_REGISTRY_MATCH)
	{
		ImportFail(job, "EDITION UNAVAILABLE");
		return;
	}
	job->track = match.saphi_track_id;
	job->lev = match.lev_download_id;
	job->vrm = match.vrm_download_id;
	if (!ImportAllowed(job, r)) { ImportFail(job, "DOWNLOAD NOT PERMITTED"); return; }
	job->stage = AP_IMPORT_CONFIRM;
	job->message = "SAPHI DOWNLOAD AVAILABLE";
}

static void ImportDownload(struct APSeedImport *job, const struct APSeedRequirement *r)
{
	if (!ImportAllowed(job, r)) { ImportFail(job, "RECHECK PERMISSION"); return; }
	char scratch[sizeof job->scratch], root[sizeof job->scratch + 8];
	SDL_PathInfo info;
	const int n = snprintf(scratch, sizeof scratch, "%s/.ap-import-%llu", NativeAssets_GetAssetDir(),
	                       (unsigned long long)SDL_GetTicksNS());
	if (n < 0 || (size_t)n >= sizeof scratch || SDL_GetPathInfo(scratch, &info) || !SDL_CreateDirectory(scratch))
	{
		ImportFail(job, "CANNOT CREATE TEMP FOLDER");
		return;
	}
	memcpy(job->scratch, scratch, (size_t)n + 1);
	snprintf(root, sizeof root, "%s/pair", scratch);
	if (!ap_custom_track_download_start_registry(scratch, root, job->track, job->lev, job->vrm,
	                                             r->lev, r->levBytes, r->vrm, r->vrmBytes))
	{
		ImportFail(job, "CANNOT START DOWNLOAD");
		return;
	}
	job->stage = AP_IMPORT_FETCHING;
	job->message = "DOWNLOADING FROM SAPHI";
}

static void ImportPoll(struct APSeedImport *job, const struct APSeedRequirement *r)
{
	const int state = ap_custom_track_download_status(NULL, 0);
	if (state == AP_CT_DOWNLOAD_RUNNING) { return; }
	if (state != AP_CT_DOWNLOAD_SUCCEEDED) { ImportFail(job, "DOWNLOAD OR HASH FAILED"); return; }
	// The native worker publishes a pinned LEV and VRM under pair/original.
	// Use a local identifier for Expanded's folder name, never a room string.
	char original[sizeof job->scratch + 16];
	snprintf(original, sizeof original, "%s/pair/original", job->scratch);
	const int n = snprintf(job->folder, sizeof job->folder, "%s/Saphi %d %.8s%.8s", job->scratch, job->track, r->lev, r->vrm);
	if (n < 0 || (size_t)n >= sizeof job->folder || !SDL_RenamePath(original, job->folder))
	{
		job->folder[0] = 0;
		ImportFail(job, "CANNOT PREPARE REVIEW");
		return;
	}
	job->stage = AP_IMPORT_REVIEW;
}

void APSeedImport_Close(struct APSeedImport *job)
{
	if (job->stage == AP_IMPORT_FETCHING) { return; }
	if (job->scratch[0])
	{
		char path[sizeof job->scratch + 48];
		// Remove only our two staged files and empty directories.
		snprintf(path, sizeof path, "%s/pair/original", job->scratch);
		const char *pair = job->folder[0] ? job->folder : path;
		char file[sizeof path + 16];
		snprintf(file, sizeof file, "%s/track.lev", pair);
		SDL_RemovePath(file);
		snprintf(file, sizeof file, "%s/track.vrm", pair);
		SDL_RemovePath(file);
		SDL_RemovePath(pair);
		snprintf(path, sizeof path, "%s/pair", job->scratch);
		SDL_RemovePath(path);
		SDL_RemovePath(job->scratch);
	}
	*job = (struct APSeedImport){0};
}

void APSeedImport_Update(struct APSeedImport *job, const struct APSeedRequirement *r, bool lookup, bool confirm)
{
	switch (job->stage)
	{
	case AP_IMPORT_IDLE:
	case AP_IMPORT_FAILED:
		if (lookup)
		{
			APSeedImport_Close(job);
			// Only the two public lists are fetched here. A second action
			// is required to send the request for a specific track to Saphi.
			ap_track_registry_refresh(NULL);
			ap_track_consent_refresh(NULL);
			job->stage = AP_IMPORT_CHECKING;
			job->message = "CHECKING REGISTRY";
		}
		break;
	case AP_IMPORT_CHECKING: ImportLookup(job, r); break;
	case AP_IMPORT_CONFIRM:
		if (confirm) { ImportDownload(job, r); }
		break;
	case AP_IMPORT_FETCHING: ImportPoll(job, r); break;
	case AP_IMPORT_REVIEW: break;
	}
}
