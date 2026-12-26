#pragma once
#include <stdbool.h>

// AP owns the archive of room bindings. Only the server can restore checks.
enum { AP_CARD_ADDRESS = 192, AP_CARD_PLAYER = 65, AP_CARD_PASSWORD = 128, AP_CARD_PATH = 512, AP_CARD_RACERS = 144 };
struct APProfile
{
	unsigned long long room;
	int racer; // the room's number, 16 and up for its custom racers
	int face;  // the retail character the slot list shows
	int hub;
	char address[AP_CARD_ADDRESS];
	char player[AP_CARD_PLAYER];
	char password[AP_CARD_PASSWORD]; // The room's, readable on this machine. Empty without one.
};

enum APProfileStatus { AP_PROFILE_EMPTY, AP_PROFILE_SAVED, AP_PROFILE_INVALID };
bool APCard_Open(void);
bool APCard_Active(void);
bool APCard_StreamMode(void);
bool APCard_SetStreamMode(bool hidden);
void APCard_Close(void);
enum APProfileStatus APCard_Read(int slot, struct APProfile *profile);
bool APCard_Save(int slot, const struct APProfile *profile);
bool APCard_Replace(int slot, unsigned long long previousRoom, const struct APProfile *verified);
bool APCard_Clear(int slot);
bool APCard_RememberHub(int slot, unsigned long long room, int hub);
bool APCard_RememberRacer(int slot, unsigned long long room, int racer, int face);
bool APCard_Journal(int slot, char directory[AP_CARD_PATH]);
bool APCard_ValidSetup(const struct APProfile *profile);
