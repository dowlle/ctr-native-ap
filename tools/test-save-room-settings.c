// cc -std=c99 tools/test-save-room-settings.c -o /tmp/test-save-room-settings
/* Exercise the Options page with a simulated pad and the four card-1 slots. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../ap/ap_save_room.h"
typedef struct { const char *section, *key, *label; int type; void *valuePtr; int min, max, step; } ConfigEntry;
typedef struct { int x,y,w,h; } RECT;
struct RectMenu { int rowSelected; };
struct GamepadBuffer { int buttonsTapped; };
enum { BTN_UP=1, BTN_DOWN=2, BTN_CROSS=4, BTN_CIRCLE=8, BTN_LEFT=16, BTN_RIGHT=32 };
enum {CFG_STRING, CONN_ROW_START_Y, CONN_ROW_SPACING, CONN_ROW_X, CONN_ROW_W, CONN_ROW_H};
enum {FONT_SMALL, FONT_BIG, ORANGE, WHITE, JUSTIFY_CENTER, TEXT_ELLIPSIS, TEXT_MARQUEE, TEXT_SLOT_CONNECTION, TRANS_50_DECAL};
static int s_settingsRoomRow=-1, s_roomEditing, s_connEditing, s_numSections=1, s_currentSection;
static char s_connBackup[128];
static const ConfigEntry *s_connEditEntry;
static const char *s_sectionName[]={"Connection"};
static struct RectMenu *s_roomReturn;
static APSaveRoom rooms[4];
static int show=1, active=1, connects, resolved, choose=-1, failWrite;
int AP_SaveRoom_Read(int r, APSaveRoom *out) { *out=rooms[r]; return 1; }
int AP_SaveRoom_Write(int r,const APSaveRoom *room) { if (failWrite) return 0; rooms[r]=*room; return 1; }
int AP_SaveRoom_ShowAddress(void) {return show;}
int AP_SaveRoom_SetShowAddress(int value) {show=value; return 1;}
void AP_SaveRoom_Describe(int row,char *out,int size) {snprintf(out,size,"Slot %d",row);}
int SelectProfile_ActiveRoomRow(void) {return active;}
void SelectProfile_RoomProfileLabel(int r,char *out,int size) {(void)r; snprintf(out,size,"Empty");}
static void TextEdit_Begin(const ConfigEntry *e,int row,int y) {
	(void)row; (void)y; s_connEditing=1; s_connEditEntry=e; snprintf(s_connBackup,sizeof s_connBackup,"%s",(char *)e->valuePtr);
}
static int TextEdit_Update(void) {if(!resolved)return 0; s_connEditing=0; resolved=0; return 1;}
static int NativeText_Result(void) {return resolved;}
static void AP_Net_Reconnect(const char *server,const char *player,const char *pw) {
	assert(!strcmp(server,"server") && !strcmp(player,"PlayerB") && !strcmp(pw,"pw")); ++connects;
}
static void MM_Solo_OpenForSave(int row) { choose=row; }
#define AP_Solo_SessionStartPlayer(room,player) ((void)0)
#define Config_FromHub() 0
#define AP_LinkRegNotice(a,b) 0
#define AP_Net_StatusLine() "Offline"
#define CONN_STATUS_INLINE_MAX 24
#define AP_ConnUpdateNoticeActive() 0
#define Conn_RoomVersionDivider(line) NULL
#define Conn_DrawLongStatus(...) ((void)0)
#define AP_DrawConnUpdateNotice(...) ((void)0)
#define TextEdit_DrawHint(...) ((void)0)
#define MM_ConfigOpen(...) ((void)0)
#define BuildSectionMap() ((void)0)
#define DecalFont_DrawLineOT(...) ((void)0)
#define DecalFont_DrawLineBox(...) ((void)0)
#define DecalFont_GetLineWidth(...) 0
#define DecalFont_LineBoxOffset(...) 0
#define DecalFont_ResetLineBox(...) ((void)0)
#define Conn_DrawSlotCaseMarks(...) ((void)0)
#define CTR_Box_DrawClearBox(...) ((void)0)
#define Conn_FormatValue(src,masked,editing,out,size) snprintf(out,size,"%s",(char *)src)
#include "../game/230/MM_SaveRoomSettings.c"

static void frame(int row, int buttons) {
	struct RectMenu menu={row};
	struct GamepadBuffer pad={buttons};
	SaveRoom_Frame(&menu,NULL,&pad,0);
}
int main(void) {
	rooms[1].kind=AP_SAVE_ROOM_HOSTED;
	strcpy(rooms[1].server,"server"); strcpy(rooms[1].player,"PlayerB"); strcpy(rooms[1].password,"pw");
	frame(0,0); assert(s_settingsRoomRow==1);
	frame(5,BTN_CROSS); assert(connects==1);
	frame(0,BTN_RIGHT); assert(s_settingsRoomRow==2);
	frame(5,BTN_CROSS); assert(connects==1);
	frame(2,BTN_CROSS); assert(s_connEditing);
	strcpy(s_roomDraft.server,"other"); resolved=1; frame(2,0);
	assert(!strcmp(rooms[2].server,"other") && !strcmp(rooms[1].server,"server"));
	failWrite=1;
	frame(2,BTN_CROSS); strcpy(s_roomDraft.server,"unsaved"); resolved=1; frame(2,0);
	assert(!strcmp(s_roomDraft.server,"other") && s_roomNotice);
	failWrite=0;
	frame(6,BTN_CROSS); assert(rooms[2].kind==AP_SAVE_ROOM_HOSTED);
	frame(6,BTN_CROSS); assert(rooms[2].kind==AP_SAVE_ROOM_NONE);
	frame(7,BTN_CROSS); assert(!show);
	frame(1,BTN_RIGHT); frame(2,BTN_CROSS); assert(choose==2 && connects==1);
	puts("PASS per-save settings, failed edit recovery, clear confirmation and loaded-only reconnect");
}
