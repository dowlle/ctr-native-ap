#include <common.h>
#include <platform/archipelago_link.h>
#include <platform/archipelago_update.h>
#include <platform/native_assets.h>
#include <platform/native_ini.h>
#include <ap_update.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native_build_info.h"

void AP_LogLine(const char *msg);
static const char s_file[] = "ap-update.txt";

static struct
{
	bool started, confirm, off;
	char skipped[32], offered[32], line[48];
	int logged;
} s_update;

static void Update_Log(const char *what)
{
	char detail[160], line[224];
	ap_update_detail(detail, sizeof(detail));
	snprintf(line, sizeof(line), "[AP UPDATE] %s%s%s\n", what, *detail ? ": " : "", detail);
	AP_LogLine(line);
}

static bool Update_Write(FILE *file, const void *context)
{
	(void)context;
	return fprintf(file, "check=%d\nskipped=%s\n", !s_update.off, s_update.skipped) > 0;
}

static void Update_Read(void)
{
	char line[80];
	FILE *file = fopen(s_file, "rb");
	if (!file) { return; }
	while (fgets(line, sizeof(line), file))
	{
		int on;
		line[strcspn(line, "\r\n")] = 0;
		if (sscanf(line, "check=%d", &on) == 1) { s_update.off = !on; }
		else if (!strncmp(line, "skipped=", 8)) { snprintf(s_update.skipped, sizeof(s_update.skipped), "%s", line + 8); }
	}
	fclose(file);
}

// "v1.2.3" for a release. A build between releases has a suffix and is never offered one.
static const char *Update_Running(void)
{
	static char tag[64];
	const char *version = NativeBuildInfo_GetVersion();
	snprintf(tag, sizeof(tag), "v%s", version);
	return tag;
}

static bool Update_IsRelease(void)
{
	const char *version = NativeBuildInfo_GetVersion();
	return !strchr(version, '+') && !strstr(version, "-dev");
}

void ArchipelagoUpdate_Startup(void)
{
	static const char *const found[] = {NULL, "first start after an update", "an earlier build was put back by hand",
		"an interrupted install was undone", "an interrupted install could not be undone (files ending in .old)"};
	if (!ap_update_enabled() || s_update.started || !ArchipelagoLink_First()) { return; }
	s_update.started = true;
	Update_Read();
	ap_update_set_asset_dir(NativeAssets_GetAssetDir());
	ap_update_set_base_dir(NativeAssets_GetBaseDir());
	const int startup = ap_update_startup(Update_Running());
	s_update.confirm = startup == 1;
	if (startup > 0 && startup < (int)len(found)) { Update_Log(found[startup]); }
	if (!s_update.off && Update_IsRelease()) { ap_update_check_start(Update_Running(), s_update.skipped); }
}

void ArchipelagoUpdate_Frame(bool atMenu)
{
	static const char *const names[] = {"idle", "checking", "no update", "offer", "downloading", "verifying", "ready",
		"failed verification", "download failed", "install failed", "installed", "restore failed"};
	if (!s_update.started) { return; }
	if (atMenu && s_update.confirm)
	{
		s_update.confirm = false;
		ap_update_confirm_started();
		AP_LogLine("[AP UPDATE] the new build works: rollback copy removed\n");
	}
	const int status = ap_update_status(s_update.offered, sizeof(s_update.offered), NULL);
	if (status != s_update.logged && status >= 0 && status < (int)len(names)) { Update_Log(names[status]); }
	s_update.logged = status;
}

bool ArchipelagoUpdate_Enabled(void) { return s_update.started; }
bool ArchipelagoUpdate_Checks(void) { return !s_update.off; }

bool ArchipelagoUpdate_SetChecks(bool on)
{
	const bool old = s_update.off;
	s_update.off = !on;
	if (NativeIni_Save(s_file, Update_Write, NULL)) { return true; }
	s_update.off = old;
	return false;
}

enum ArchipelagoUpdateState ArchipelagoUpdate_State(void)
{
	if (!s_update.started) { return AP_UPDATE_QUIET; }
	switch (ap_update_status(s_update.offered, sizeof(s_update.offered), NULL))
	{
	case AP_UPD_OFFER: return s_update.off || ap_update_solo_busy() ? AP_UPDATE_QUIET : AP_UPDATE_OFFER;
	case AP_UPD_DOWNLOADING:
	case AP_UPD_VERIFYING: return AP_UPDATE_LOADING;
	case AP_UPD_READY: return AP_UPDATE_READY;
	case AP_UPD_FAILED_VERIFY:
	case AP_UPD_FAILED_DOWNLOAD:
	case AP_UPD_FAILED_INSTALL: return AP_UPDATE_FAILED;
	case AP_UPD_FAILED_RESTORE: return AP_UPDATE_BROKEN;
	case AP_UPD_INSTALLED: return AP_UPDATE_DONE;
	}
	return AP_UPDATE_QUIET;
}

const char *ArchipelagoUpdate_Version(void) { return s_update.offered; }

const char *ArchipelagoUpdate_Progress(void)
{
	int permille;
	const int status = ap_update_status(NULL, 0, &permille);
	if (status == AP_UPD_VERIFYING) { return "CHECKING THE SIGNATURE"; }
	if (permille < 0) { return "CONNECTING"; }
	snprintf(s_update.line, sizeof(s_update.line), "%d PERCENT", permille / 10);
	return s_update.line;
}

const char *ArchipelagoUpdate_Blocked(void)
{
	return ap_update_solo_busy() ? "STOP PLAY SOLO FIRST" : !ArchipelagoLink_Alone() ? "CLOSE THE OTHER GAME WINDOW FIRST" : NULL;
}
void ArchipelagoUpdate_Download(void) { ap_update_download_start(); }
void ArchipelagoUpdate_Cancel(void) { ap_update_cancel(); }
void ArchipelagoUpdate_Dismiss(void) { ap_update_dismiss(); }

void ArchipelagoUpdate_Skip(void)
{
	snprintf(s_update.skipped, sizeof(s_update.skipped), "%s", s_update.offered);
	NativeIni_Save(s_file, Update_Write, NULL);
	ap_update_dismiss();
}

void ArchipelagoUpdate_Restart(void)
{
	if (ArchipelagoUpdate_Blocked()) { return; }
	if (ap_update_apply() <= 0) { return; }
	Update_Log("installed");
	// Steam has to start the game itself, or it loses its controller setup.
	if (getenv("SteamGameId")) { return; }
	ArchipelagoLink_Release();
	if (ap_update_relaunch()) { exit(0); }
	Update_Log("could not start the new build");
}
