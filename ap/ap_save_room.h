#pragma once
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { AP_SAVE_ROOM_COUNT = 4 };
enum { AP_SAVE_ROOM_NONE, AP_SAVE_ROOM_HOSTED, AP_SAVE_ROOM_SOLO };
typedef struct APSaveRoom {
    int kind;
    char server[128], player[64], password[64], roomId[17];
    char seed[256], fingerprint[17];
    int startAtBeach; /* Slot still holds the previous seed's saved hub. */
} APSaveRoom;

/* The row is the Adventure profile number (zero based) on card one. */
int AP_SaveRoom_Init(const char *cardDirectory, const char *server, const char *player, const char *password);
int AP_SaveRoom_Read(int row, APSaveRoom *out);
int AP_SaveRoom_Write(int row, const APSaveRoom *room);
/* Finish an explicitly chosen binding. A new solo player must still be free. */
int AP_SaveRoom_CanCommitBinding(int row, const APSaveRoom *room);
int AP_SaveRoom_CommitBinding(int row, const APSaveRoom *room);
void AP_SaveRoom_Fingerprint(const void *profile, size_t length, char out[17]);
int AP_SaveRoom_BindSolo(int row, const char *roomId, const char *player);
int AP_SaveRoom_BindSoloMany(const int *rows, const char *const *players, int count, const char *roomId);
int AP_SaveRoom_FindSolo(const char *roomId, const char *player);
int AP_SaveRoom_CountSolo(const char *roomId);
void AP_SaveRoom_SetSoloRoot(const char *roomsDirectory);
int AP_SaveRoom_DeleteUnlinkedSolo(const char *roomId);
void AP_SaveRoom_Describe(int row, char *out, int capacity);
int AP_SaveRoom_ShowAddress(void);
int AP_SaveRoom_SetShowAddress(int show);
/* UI handoff, consumed once at the title screen. */
int AP_SaveRoom_RequestPlay(int row);
int AP_SaveRoom_TakePlayRequest(void);
struct RectMenu;
void MM_ConfigOpenSaveRoom(int row, struct RectMenu *parent);
void MM_ConfigOpenSaveRoomDraft(int row, struct RectMenu *parent, const APSaveRoom *initial);
void SelectProfile_OverwriteDraftResult(const APSaveRoom *room);
void SelectProfile_OpenBound(int row);
void SelectProfile_ReconnectActive(int row);
int SelectProfile_ActiveRoomRow(void);
void SelectProfile_RoomProfileLabel(int row, char *out, int capacity);
void SelectProfile_RoomCardWritten(int ok);

#ifdef __cplusplus
}
#endif
