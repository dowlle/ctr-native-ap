#pragma once
#include <stdbool.h>
#include <platform/archipelago_card.h>

// ctr-ap:// room links. The parser, the hand-over between two launches and the
// Windows registration are the native client's own files. A link never dials:
// it opens the AP slots, and the player picks a slot and starts it there.

// Before the disc, the window and the settings. -1 to start the game, or the
// exit code of a launch that gave its link to the game already running here.
int ArchipelagoLink_Startup(int argc, char **argv);
// The first game window of this folder. Sharing and the updater keep files that
// only one program may write, so they run in that one alone.
bool ArchipelagoLink_First(void);
// The first one, with no other game window open.
bool ArchipelagoLink_Alone(void);
// Before this program starts its own successor: let that one take the links.
void ArchipelagoLink_Release(void);
// Every frame. `atMenu` is any screen of the main menu.
void ArchipelagoLink_Frame(bool atMenu);
bool ArchipelagoLink_Waiting(void);
// The newest link that has not expired, once.
bool ArchipelagoLink_Take(char address[AP_CARD_ADDRESS], char player[AP_CARD_PLAYER]);
// The same host and port, with or without a scheme.
bool ArchipelagoLink_SameServer(const char *a, const char *b);
// The same host on any port. An address that cannot be read is never the same.
bool ArchipelagoLink_SameHost(const char *a, const char *b);
// The room being played, so its own link clicked again is not offered.
void ArchipelagoLink_NoteRoom(const char *address, const char *player);
// "Room link waiting": true once per link that arrives during play.
bool ArchipelagoLink_TakeNotice(void);

// Which program opens room links. Windows only.
bool ArchipelagoLink_CanRegister(void);
void ArchipelagoLink_ReadOwner(void);
const char *ArchipelagoLink_Owner(void);
bool ArchipelagoLink_ToggleOwner(void);
