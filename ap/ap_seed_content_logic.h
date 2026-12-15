#ifndef AP_SEED_CONTENT_LOGIC_H
#define AP_SEED_CONTENT_LOGIC_H

// Current Seed (#133 PR 7): the freestanding decisions behind Options >
// Custom Content > Current Seed. Which required tracks are Ready, Missing or
// need attention, what "Install missing content" would download, the checks
// that refuse an install before anything on disk changes, and the text each
// row shows.
//
// Nothing here reads the plan, the file system or engine globals: the caller
// (ap/ap_hooks_seed_content.c) gathers every fact, and the downloader
// (ap/ap_custom_track_download.cpp) reuses the size rule. Room text is
// untrusted: it is copied bounded and drawn as plain printable ASCII.
// tools/test-seed-content.c pins all of it.

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AP_SEED_ROWS_MAX 133 /* AP_CONTENT_MAX_PACKAGES plus Cortex Vortex */
#define AP_SEED_TEXT_MAX 129
#define AP_SEED_ID_MAX 65
#define AP_SEED_HINT_MAX 192 /* a source sentence: file, slot, page and a second pack */
/* The largest track file the Saphi downloader accepts (kTrackFileMax). A room
 * may pin a larger LEV; such a track is not downloadable. */
#define AP_SEED_DOWNLOAD_FILE_MAX (8u * 1024u * 1024u)

/* What a scan of one required track found, mapped from the package manager's
 * state by the caller. */
enum
{
	AP_SEED_SCAN_UNKNOWN = 0,   /* not scanned yet */
	AP_SEED_SCAN_READY,         /* exact bytes found and measured */
	AP_SEED_SCAN_NOT_INSTALLED, /* no candidate files at all */
	AP_SEED_SCAN_MISSING_FILE,  /* one of LEV / VRM is absent */
	AP_SEED_SCAN_MISMATCH,      /* files present, none is the pinned revision */
	AP_SEED_SCAN_SETUP,         /* verified, local setup (manifest) unfinished */
	AP_SEED_SCAN_REFUSED,       /* bytes lack what the room claims */
	AP_SEED_SCAN_IO_ERROR,      /* could not read the folder or files */
	AP_SEED_SCAN_LOAD_FAILED,   /* the race loader refused the verified pair */
	AP_SEED_SCAN_PATH_TOO_LONG, /* a path exceeds the race loader's buffer */
	AP_SEED_SCAN_RACE_GRID_UNSUPPORTED /* the race requires AI paths and driver spawns */
};

/* Where a missing track can come from. */
enum
{
	AP_SEED_SOURCE_MANUAL = 0, /* no trusted download: the player adds the files */
	AP_SEED_SOURCE_SAPHI,      /* a Project Saphi download: compiled profile or track registry */
	AP_SEED_SOURCE_BUNDLED,    /* Cortex Vortex, shipped with the client */
	AP_SEED_SOURCE_NOT_ALLOWED /* on Saphi, but its author has not allowed in-game download (A4-74) */
};

/* What the live track registry said about a package without a compiled
 * profile (row 10k). The registry only locates a pinned track on Saphi; the
 * room's hashes decide what installs. */
enum
{
	AP_SEED_REGISTRY_NONE = 0,     /* compiled profile, Cortex Vortex, or not asked */
	AP_SEED_REGISTRY_LIVE,         /* located on Saphi by the registry fetched this session */
	AP_SEED_REGISTRY_CACHED,       /* located by the cached registry copy */
	AP_SEED_REGISTRY_CHECKING,     /* the registry is being fetched */
	AP_SEED_REGISTRY_OFFLINE,      /* no usable live registry (offline or refused) and no cached copy */
	AP_SEED_REGISTRY_NOT_LISTED,   /* no registered revision has the room's hashes */
	AP_SEED_REGISTRY_NOT_ON_SAPHI, /* registered, with no Saphi download */
	AP_SEED_REGISTRY_CONFLICT,     /* registered hashes, but another size than the room pins */
	AP_SEED_REGISTRY_TABLE         /* located on Saphi by the built-in source table (A4-2), no live registry match */
};

/* Row states the page shows. */
enum
{
	AP_SEED_STATE_READY = 0,
	AP_SEED_STATE_MISSING,
	AP_SEED_STATE_ATTENTION
};

/* An xdelta patch locator ([[xdelta track importer design]]): which patch and
 * BIGFILE slot a track comes from, from the package record's optional
 * `locator`. Empty (bigfile_index -1) when the room names no patch. */
struct AP_SeedContentLocator
{
	char patch_name[AP_SEED_ID_MAX];
	char patch_sha256[AP_SEED_ID_MAX];
	int bigfile_index; /* -1 when not named */
};

struct AP_SeedContentRow
{
	char title[AP_SEED_TEXT_MAX];
	char author[AP_SEED_TEXT_MAX];
	char revision[AP_SEED_ID_MAX];
	char folder[AP_SEED_ID_MAX]; /* the track key: tracks/<folder>/original */
	uint32_t lev_bytes, vrm_bytes;
	/* Merged tracks can need either or both file sets. A zero Relic size
	 * denotes a single-build track. Never inspect files while drawing. */
	uint32_t relic_lev_bytes, relic_vrm_bytes;
	char relic_revision[AP_SEED_ID_MAX];
	int main_present, relic_present;
	int scan;   /* AP_SEED_SCAN_* */
	int source; /* AP_SEED_SOURCE_* */
	int index;  /* package index, -1 for Cortex Vortex */
	struct AP_SeedContentLocator locator;
	int registry; /* AP_SEED_REGISTRY_* */
	/* The built-in source table's sentence for a missing track that comes from an
	 * xdelta patch ("Import X.xdelta (slot 7) from <page>."), "" when unknown (A4-2). */
	char source_hint[AP_SEED_HINT_MAX];
	/* A4-74: the Saphi track id when known (its page is where a player gets
	 * the files of a NOT_ALLOWED track), and that row's plain reason. */
	int saphi_track_id;
	char permission[96];
};

/* Copy room text for drawing: printable ASCII only (a UTF-8 sequence becomes
 * one '?'), bounded, never longer than size - 1, always terminated. */
static inline void ap_seed_plain_text(const char *src, char *out, size_t size)
{
	size_t n = 0;
	const unsigned char *p = (const unsigned char *)src;
	if (!out || size == 0) return;
	for (; p && *p && n + 1 < size; p++)
	{
		if ((*p & 0xC0) == 0x80) continue; /* continuation byte of the '?' already written */
		out[n++] = (*p >= 0x20 && *p < 0x7F) ? (char)*p : '?';
	}
	out[n] = '\0';
}

/* One folder name under assets/tracks: 1..64 of [a-z0-9.-], starting with a
 * letter or digit, never "..". Rejects separators, drive colons, spaces,
 * upper case and anything a file system could read as another place. */
static inline int ap_seed_folder_safe(const char *name)
{
	size_t n;
	if (!name || !name[0]) return 0;
	if (!((name[0] >= 'a' && name[0] <= 'z') || (name[0] >= '0' && name[0] <= '9'))) return 0;
	for (n = 0; name[n]; n++)
	{
		const char c = name[n];
		if (n >= 64) return 0;
		if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '.')) return 0;
		if (c == '.' && name[n + 1] == '.') return 0;
	}
	return 1;
}

/* A package root the installer may create or write: exactly
 * <tracks>/<one safe folder>. '\\' is a separator only on Windows; on POSIX
 * it is an ordinary file-name character, so "tracks\\x" is a sibling. */
static inline int ap_seed_root_safe(const char *tracks, const char *root)
{
	size_t n;
	if (!tracks || !root || !tracks[0]) return 0;
	n = strlen(tracks);
	if (strncmp(root, tracks, n) != 0) return 0;
#ifdef _WIN32
	if (root[n] != '/' && root[n] != '\\') return 0;
#else
	if (root[n] != '/') return 0;
#endif
	return ap_seed_folder_safe(root + n + 1);
}

static inline int ap_seed_row_state(const struct AP_SeedContentRow *row)
{
	if (row->scan == AP_SEED_SCAN_READY) return AP_SEED_STATE_READY;
	if (row->scan == AP_SEED_SCAN_NOT_INSTALLED || row->scan == AP_SEED_SCAN_MISSING_FILE)
		return AP_SEED_STATE_MISSING;
	return AP_SEED_STATE_ATTENTION;
}

static inline const char *ap_seed_state_text(int state)
{
	return state == AP_SEED_STATE_READY ? "Ready" : state == AP_SEED_STATE_MISSING ? "Missing" : "Check files";
}

static inline int ap_seed_ready_count(const struct AP_SeedContentRow *rows, int count)
{
	int i, ready = 0;
	for (i = 0; i < count; i++)
		if (ap_seed_row_state(&rows[i]) == AP_SEED_STATE_READY) ready++;
	return ready;
}

/* A row "Install missing content" downloads: missing, from a trusted source. */
static inline int ap_seed_row_downloadable(const struct AP_SeedContentRow *row)
{
	return ap_seed_row_state(row) == AP_SEED_STATE_MISSING && row->source == AP_SEED_SOURCE_SAPHI &&
	       !(row->main_present && row->relic_present);
}

static inline uint64_t ap_seed_missing_bytes(const struct AP_SeedContentRow *row)
{
	return (row->main_present ? 0 : (uint64_t)row->lev_bytes + row->vrm_bytes) +
	       (row->relic_present ? 0 : (uint64_t)row->relic_lev_bytes + row->relic_vrm_bytes);
}

/* Package indices and file hashes are immutable for the life of a content
 * plan. Also bind a confirmation to the exact sets absent at review time. */
struct AP_SeedReview
{
	uint64_t epoch;
	int count;
	struct { int index, main_present, relic_present, track; } item[AP_SEED_ROWS_MAX];
};

static inline void ap_seed_review_capture(struct AP_SeedReview *review, uint64_t epoch,
                                         const struct AP_SeedContentRow *rows, const int *plan, int count)
{
	int i;
	review->epoch = epoch;
	review->count = count;
	for (i = 0; i < count; ++i)
	{
		const struct AP_SeedContentRow *r = rows + plan[i];
		review->item[i].index = r->index;
		review->item[i].main_present = r->main_present;
		review->item[i].relic_present = r->relic_present;
		review->item[i].track = r->saphi_track_id;
	}
}

static inline int ap_seed_review_matches(const struct AP_SeedReview *review, uint64_t epoch,
                                        const struct AP_SeedContentRow *rows, const int *plan, int count)
{
	int i;
	if (epoch != review->epoch || count != review->count) return 0;
	for (i = 0; i < count; ++i)
	{
		const struct AP_SeedContentRow *r = rows + plan[i];
		if (review->item[i].index != r->index || review->item[i].main_present != r->main_present ||
		    review->item[i].relic_present != r->relic_present || review->item[i].track != r->saphi_track_id)
			return 0;
	}
	return 1;
}

/* Whether a listed or downloaded size agrees with the room's pin. A pin of 0
 * means no pin (the legacy single-package download), which never refuses. */
static inline int ap_seed_size_agrees(uint32_t pinned, uint64_t actual)
{
	return pinned == 0 || (uint64_t)pinned == actual;
}

enum
{
	AP_SEED_PLAN_OK = 0,       /* plan_out holds the rows to download */
	AP_SEED_PLAN_ALL_READY,    /* nothing is missing */
	AP_SEED_PLAN_MANUAL_ONLY,  /* missing tracks, none with a trusted download */
	AP_SEED_PLAN_BUSY,         /* a download is already running */
	AP_SEED_PLAN_BAD_FOLDER,   /* a queued row's folder is unsafe */
	AP_SEED_PLAN_BAD_SIZE      /* a queued row pins a size the downloader cannot take */
};

/* Decide what "Install missing content" does, before anything changes. Every
 * downloadable row is checked first; one bad row refuses the whole action, so
 * a refusal never follows a partial install. */
static inline int ap_seed_install_plan(const struct AP_SeedContentRow *rows, int count, int busy,
                                       int *plan_out, int *plan_count, uint64_t *plan_bytes,
                                       char *reason, size_t reason_size)
{
	int i, missing = 0, queued = 0;
	uint64_t bytes = 0;
	char name[48];
	if (plan_count) *plan_count = 0;
	if (plan_bytes) *plan_bytes = 0;
	if (reason && reason_size) reason[0] = '\0';
	for (i = 0; i < count; i++)
		if (ap_seed_row_state(&rows[i]) != AP_SEED_STATE_READY) missing++;
	if (!missing)
	{
		if (reason) snprintf(reason, reason_size, "Every track this seed needs is ready.");
		return AP_SEED_PLAN_ALL_READY;
	}
	if (busy)
	{
		if (reason) snprintf(reason, reason_size, "A download is already running. Wait for it to finish.");
		return AP_SEED_PLAN_BUSY;
	}
	for (i = 0; i < count; i++)
	{
		const struct AP_SeedContentRow *row = &rows[i];
		if (!ap_seed_row_downloadable(row)) continue;
		ap_seed_plain_text(row->title, name, sizeof name);
		if (!ap_seed_folder_safe(row->folder))
		{
			if (reason) snprintf(reason, reason_size, "%s has an unsafe folder name. Nothing was installed.", name);
			return AP_SEED_PLAN_BAD_FOLDER;
		}
		if (row->lev_bytes == 0 || row->vrm_bytes == 0 ||
		    row->lev_bytes > AP_SEED_DOWNLOAD_FILE_MAX || row->vrm_bytes > AP_SEED_DOWNLOAD_FILE_MAX ||
		    row->relic_lev_bytes > AP_SEED_DOWNLOAD_FILE_MAX || row->relic_vrm_bytes > AP_SEED_DOWNLOAD_FILE_MAX ||
		    ((row->relic_lev_bytes == 0) != (row->relic_vrm_bytes == 0)))
		{
			if (reason) snprintf(reason, reason_size, "%s is larger than the download allows. Nothing was installed.", name);
			return AP_SEED_PLAN_BAD_SIZE;
		}
		if (plan_out) plan_out[queued] = i;
		queued++;
		bytes += ap_seed_missing_bytes(row);
	}
	if (!queued)
	{
		int refused = 0;
		for (i = 0; i < count; i++)
			if (ap_seed_row_state(&rows[i]) == AP_SEED_STATE_MISSING && rows[i].source == AP_SEED_SOURCE_NOT_ALLOWED) refused++;
		if (reason)
			snprintf(reason, reason_size, "%s", refused
			         ? "No missing track can be downloaded here: its author has not allowed in-game download. Follow each track's instructions."
			         : "No missing track has a download. Follow each track's instructions.");
		return AP_SEED_PLAN_MANUAL_ONLY;
	}
	if (plan_count) *plan_count = queued;
	if (plan_bytes) *plan_bytes = bytes;
	return AP_SEED_PLAN_OK;
}

/* "512 KB", "2.4 MB" (binary units, rounded up so a size is never understated). */
static inline void ap_seed_format_bytes(uint64_t bytes, char *out, size_t size)
{
	if (!out || size == 0) return;
	if (bytes < 1024u * 1024u)
	{
		unsigned kb = (unsigned)((bytes + 1023u) / 1024u);
		snprintf(out, size, "%u KB", kb ? kb : 1u);
	}
	else
	{
		uint64_t tenths = (bytes * 10u + 1024u * 1024u - 1u) / (1024u * 1024u);
		snprintf(out, size, "%u.%u MB", (unsigned)(tenths / 10u), (unsigned)(tenths % 10u));
	}
}

/* Where the selected track comes from, for the line under the list. A
 * location from the cached registry copy says so. */
static inline const char *ap_seed_source_text(const struct AP_SeedContentRow *row)
{
	if (row->source == AP_SEED_SOURCE_BUNDLED) return "Comes with the client";
	if (row->source == AP_SEED_SOURCE_NOT_ALLOWED) return "No download (author has not allowed it)";
	if (row->source == AP_SEED_SOURCE_SAPHI)
		return row->registry == AP_SEED_REGISTRY_CACHED ? "Project Saphi (cached registry)" :
		       row->registry == AP_SEED_REGISTRY_TABLE ? "Project Saphi (built-in list)" :
		       row->registry == AP_SEED_REGISTRY_LIVE ? "Project Saphi (registry)" : "Project Saphi";
	switch (row->registry)
	{
	case AP_SEED_REGISTRY_CHECKING: return "No download yet (checking registry)";
	case AP_SEED_REGISTRY_OFFLINE: return "No download (registry unavailable)";
	case AP_SEED_REGISTRY_NOT_LISTED: return "No download (not registered)";
	case AP_SEED_REGISTRY_NOT_ON_SAPHI: return "No download (not on Saphi)";
	case AP_SEED_REGISTRY_CONFLICT: return "No download (registry size differs)";
	default: return "No download";
	}
}

/* The per-track instruction under the list. */
static inline void ap_seed_instruction_for_menu(const struct AP_SeedContentRow *row, char *out, size_t size, int hub)
{
	char folder[AP_SEED_ID_MAX], rev[AP_SEED_ID_MAX];
	if (!out || size == 0) return;
	ap_seed_plain_text(row->folder, folder, sizeof folder);
	ap_seed_plain_text(row->main_present && !row->relic_present && row->relic_revision[0] ?
	                   row->relic_revision : row->revision, rev, sizeof rev);
	if (row->scan == AP_SEED_SCAN_LOAD_FAILED)
	{
		snprintf(out, size, "The race could not load these files. Check the client log for the reason.");
		return;
	}
	if (row->scan == AP_SEED_SCAN_PATH_TOO_LONG)
	{
		snprintf(out, size, "The track path is too long. Shorten the install path, then Rescan.");
		return;
	}
	if (row->scan == AP_SEED_SCAN_RACE_GRID_UNSUPPORTED)
	{
		snprintf(out, size, "The track lacks AI paths or starting positions needed for this race. Ask the room host.");
		return;
	}
	if (row->source == AP_SEED_SOURCE_BUNDLED)
	{
		snprintf(out, size, "%s", row->scan == AP_SEED_SCAN_READY ? "Comes with the client. Files verified." :
		         "Comes with the client. Reinstall the client to restore tracks/cortex-vortex.");
		return;
	}
	switch (row->scan)
	{
	case AP_SEED_SCAN_READY:
		snprintf(out, size, "Files verified.");
		return;
	case AP_SEED_SCAN_NOT_INSTALLED:
	case AP_SEED_SCAN_MISSING_FILE:
		if (row->source == AP_SEED_SOURCE_SAPHI)
			snprintf(out, size, "Select Review download to check the Project Saphi files.");
		else if (row->source == AP_SEED_SOURCE_NOT_ALLOWED)
		{
			char why[96];
			ap_seed_plain_text(row->permission[0] ? row->permission : "The author has not allowed in-game download.",
			                   why, sizeof why);
			if (row->saphi_track_id > 0)
				snprintf(out, size, "%s Get v%s from projectsaphi.com/tracks/%d, put the LEV and VRM in tracks/%s/original, then Rescan.",
				         why, rev, row->saphi_track_id, folder);
			else
				snprintf(out, size, "%s Put the v%s LEV and VRM in tracks/%s/original, then Rescan.", why, rev, folder);
		}
		else if (row->registry == AP_SEED_REGISTRY_CHECKING)
			snprintf(out, size, "Checking the track registry for a download...");
		else if (!row->main_present && row->locator.patch_sha256[0])
			snprintf(out, size, "%s", hub ?
			         "Use Import in the main menu's Custom Tracks page, then reload this save." :
			         "No download. Use Import or drop the patch on this window.");
		else if (!row->main_present && row->source_hint[0])
		{
			char hint[AP_SEED_HINT_MAX];
			ap_seed_plain_text(row->source_hint, hint, sizeof hint);
			snprintf(out, size, "No download. %s Then Rescan.", hint);
		}
		else
			snprintf(out, size, "No download. Put the v%s LEV and VRM in tracks/%s/original, then Rescan.", rev, folder);
		return;
	case AP_SEED_SCAN_MISMATCH:
		if (row->source == AP_SEED_SOURCE_SAPHI)
			snprintf(out, size, "Files do not match v%s. Move them out, choose Rescan files, then Review download.", rev);
		else
			snprintf(out, size, "tracks/%s/original has other files. Add the v%s LEV and VRM, then Rescan.", folder, rev);
		return;
	case AP_SEED_SCAN_SETUP:
		snprintf(out, size, "Files verified. Press Rescan to finish setup.");
		return;
	case AP_SEED_SCAN_REFUSED:
		snprintf(out, size, "The files lack what this room says they have. Ask the room host.");
		return;
	case AP_SEED_SCAN_IO_ERROR:
		snprintf(out, size, "Could not read tracks/%s/original. Check the folder, then Rescan.", folder);
		return;
	default:
		snprintf(out, size, "Not checked yet. Press Rescan.");
		return;
	}
}

static inline void ap_seed_instruction(const struct AP_SeedContentRow *row, char *out, size_t size)
{
	ap_seed_instruction_for_menu(row, out, size, 0);
}

/* The patch locator field: which xdelta patch carries this track. */
static inline void ap_seed_locator_line(const struct AP_SeedContentRow *row, char *out, size_t size)
{
	char name[AP_SEED_ID_MAX], hash[9];
	if (!out || size == 0) return;
	if (!row->locator.patch_sha256[0])
	{
		snprintf(out, size, "Patch: none named by this room");
		return;
	}
	ap_seed_plain_text(row->locator.patch_name[0] ? row->locator.patch_name : "patch", name, sizeof name);
	ap_seed_plain_text(row->locator.patch_sha256, hash, sizeof hash);
	if (row->locator.bigfile_index >= 0)
		snprintf(out, size, "Patch: %s (%s...) slot %d", name, hash, row->locator.bigfile_index);
	else
		snprintf(out, size, "Patch: %s (%s...)", name, hash);
}

#ifdef __cplusplus
}
#endif

#endif
