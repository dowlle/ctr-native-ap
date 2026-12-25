#pragma once
#include <stdbool.h>

// The signed updater of the native client (ap_update.h), for a build that has
// a release line of its own. Without one every call here does nothing, and an
// Expanded build is never offered the native client.
enum ArchipelagoUpdateState
{
	AP_UPDATE_QUIET,   // nothing to say
	AP_UPDATE_OFFER,
	AP_UPDATE_LOADING, // downloading or verifying
	AP_UPDATE_READY,   // verified, waiting for a restart
	AP_UPDATE_FAILED,  // nothing was changed
	AP_UPDATE_BROKEN,  // the old files are partly back, copies end in .old
	AP_UPDATE_DONE,    // installed: start the game again
};

void ArchipelagoUpdate_Startup(void); // once, in the game's own folder
// Every frame. `atMenu` is the settled title menu: the new build works.
void ArchipelagoUpdate_Frame(bool atMenu);

// The player's choice to look for new versions, kept beside the game.
bool ArchipelagoUpdate_Enabled(void);
bool ArchipelagoUpdate_Checks(void);
bool ArchipelagoUpdate_SetChecks(bool on);

enum ArchipelagoUpdateState ArchipelagoUpdate_State(void);
const char *ArchipelagoUpdate_Version(void);
const char *ArchipelagoUpdate_Progress(void);
const char *ArchipelagoUpdate_Blocked(void); // why it cannot install now, or NULL
void ArchipelagoUpdate_Download(void);
void ArchipelagoUpdate_Cancel(void);
void ArchipelagoUpdate_Skip(void); // not this version again
void ArchipelagoUpdate_Dismiss(void);
// Installs, starts the new build and ends this one. It returns when that did
// not happen: the state says why.
void ArchipelagoUpdate_Restart(void);
