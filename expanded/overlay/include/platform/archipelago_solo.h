#pragma once
#include <stdbool.h>
#include <platform/archipelago_card.h>

// A Play Solo room is an ordinary AP slot whose address names the room. Its
// server is a private process on this machine that lives as long as the slot.
bool ArchipelagoSolo_IsRoom(const char *address);
void ArchipelagoSolo_Address(char address[AP_CARD_ADDRESS], const char *room);
// The slot that plays this room, for one player or, with NULL, for any. -1 for none.
int ArchipelagoSolo_FindSlot(const char *room, const char *player);
int ArchipelagoSolo_UnreadableSlot(void); // -1 when every slot can be read

enum ArchipelagoSoloState { AP_SOLO_HOST_STARTING, AP_SOLO_HOST_READY, AP_SOLO_HOST_FAILED };
// Call every frame until it is ready. Then connect to `endpoint` in the same frame.
struct ArchipelagoSoloEndpoint { char uri[64], player[AP_CARD_PLAYER], password[AP_CARD_PASSWORD]; };
enum ArchipelagoSoloState ArchipelagoSolo_Start(const struct APProfile *profile, const char *password, struct ArchipelagoSoloEndpoint *endpoint);
const char *ArchipelagoSolo_Error(void);
// The 127.0.0.1 port of the open solo room, for an external tracker. 0 while it
// starts, restarts or stops, and in a hosted room.
int ArchipelagoSolo_Port(void);
// Any other room, and leaving the slot. The server saves before it exits.
void ArchipelagoSolo_Leave(void);
void ArchipelagoSolo_Frame(void);
void ArchipelagoSolo_Shutdown(void);
