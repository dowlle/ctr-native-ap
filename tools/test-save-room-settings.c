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
static struct RectMenu g_configMenu;
#define NativeMenu_Labels(text) (text)
struct GamepadBuffer { int buttonsTapped; };
enum { BTN_UP=1, BTN_DOWN=2, BTN_CROSS=4, BTN_CIRCLE=8, BTN_LEFT=16, BTN_RIGHT=32 };
enum {CFG_STRING, CONN_ROW_START_Y=0x3c, CONN_ROW_SPACING=0x0e, CONN_ROW_X=0x30, CONN_ROW_W=0x1b0, CONN_ROW_H=0x0c};
enum {FONT_SMALL, FONT_BIG, ORANGE, WHITE, JUSTIFY_CENTER, TEXT_ELLIPSIS, TEXT_MARQUEE, TEXT_SLOT_CONNECTION, TRANS_50_DECAL};
static int s_settingsRoomRow=-1, s_roomEditing, s_connEditing, s_numSections=1, s_currentSection;
static char s_connBackup[128];
static const ConfigEntry *s_connEditEntry;
static const char *s_sectionName[]={"Connection"};
static struct RectMenu *s_roomReturn;
static int s_roomDraftOnly, draftResult;
static APSaveRoom returnedDraft;
static struct {struct RectMenu *ptrDesiredMenu;} ui, *sdata=&ui;
static void RECTMENU_ClearInput(void) {}
void SelectProfile_OverwriteDraftResult(const APSaveRoom *room) {
	draftResult = room ? 1 : -1;
	if (room) returnedDraft=*room;
}
static APSaveRoom rooms[4];
static int show=1, active=1, connects, resolved, choose=-1, failWrite;
static int labelRight[8], valueWidth[8], valueMode[8];
static char rowValue[8][256];
int AP_SaveRoom_Read(int r, APSaveRoom *out) { *out=rooms[r]; return 1; }
int AP_SaveRoom_Write(int r,const APSaveRoom *room) { if (failWrite) return 0; rooms[r]=*room; return 1; }
int AP_SaveRoom_ShowAddress(void) {return show;}
int AP_SaveRoom_SetShowAddress(int value) {show=value; return 1;}
void AP_SaveRoom_Describe(int row,char *out,int size) {snprintf(out,size,"Solo: 85261738388321277533 (Player %d)",row+1);}
int SelectProfile_ActiveRoomRow(void) {return active;}
void SelectProfile_RoomProfileLabel(int r,char *out,int size) {(void)r; snprintf(out,size,"Empty");}
static void TextEdit_Begin(const ConfigEntry *e,int row,int y) {
	(void)row; (void)y; s_connEditing=1; s_connEditEntry=e; snprintf(s_connBackup,sizeof s_connBackup,"%s",(char *)e->valuePtr);
}
static int TextEdit_Update(void) {if(!resolved)return 0; s_connEditing=0; resolved=0; return 1;}
static int NativeText_Result(void) {return resolved;}
void SelectProfile_ReconnectActive(int row) {
	assert(row == active && !strcmp(rooms[row].player, "PlayerB")); ++connects;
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
static int DecalFont_GetLineWidthStrlen(const char *text, int count, int font) {
	(void)font;
	int width = 0;
	for (int i=0; text[i] && (count<0 || i<count); ++i)
		width += (text[i]==':' || text[i]=='.') ? 7 : 13;
	return width;
}
#define DecalFont_GetLineWidth(text,font) DecalFont_GetLineWidthStrlen(text,-1,font)
static int DecalFont_LineBoxPrefixLen(const char *text,int width,int font) {
	int prefix=0;
	while(text[prefix] && DecalFont_GetLineWidthStrlen(text,prefix+1,font)+21<=width) ++prefix;
	return prefix;
}
static void DecalFont_DrawLineOT(char *text,int x,int y,int font,int flags,uint32_t *ot) {
	(void)flags; (void)ot;
	if (font!=FONT_SMALL || y<CONN_ROW_START_Y || (y-CONN_ROW_START_Y)%CONN_ROW_SPACING) return;
	int row=(y-CONN_ROW_START_Y)/CONN_ROW_SPACING;
	if(row>=8)return;
	assert(x >= CONN_ROW_X+8);
	labelRight[row]=x+DecalFont_GetLineWidth(text,font);
	assert(labelRight[row] <= CONN_ROW_X+CONN_ROW_W-8);
}
static void DecalFont_DrawLineBox(const char *text,int x,int y,int width,int font,int flags,int mode,int slot,uint32_t *ot) {
	(void)font; (void)flags; (void)slot; (void)ot;
	int row=(y-CONN_ROW_START_Y)/CONN_ROW_SPACING;
	assert(row>=0 && row<8 && x>=labelRight[row]+12 && width>0);
	assert(x+width==CONN_ROW_X+CONN_ROW_W-8);
	valueWidth[row]=width;
	valueMode[row]=mode;
	snprintf(rowValue[row],sizeof rowValue[row],"%s",text);
}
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
	strcpy(rooms[1].server,"ws://localhost:38281"); strcpy(rooms[1].player,"PlayerB"); strcpy(rooms[1].password,"pw");
	frame(0,0); assert(s_settingsRoomRow==1);
	assert(DecalFont_GetLineWidth(rowValue[2],FONT_SMALL)<=valueWidth[2]);
	assert(!strcmp(rowValue[7],"Yes") && DecalFont_GetLineWidth(rowValue[7],FONT_SMALL)<=valueWidth[7]);
	frame(2,BTN_CROSS);
	strcpy(s_roomDraft.server,"ws://a-very-long-hostname-for-testing.example:38281");
	frame(2,0);
	assert(valueMode[2]==TEXT_ELLIPSIS && DecalFont_GetLineWidth(rowValue[2],FONT_SMALL)<=valueWidth[2]);
	assert(strstr(rowValue[2],":38281"));
	resolved=1; frame(2,0);
	assert(!strcmp(rowValue[2],s_roomDraft.server) && valueMode[2]==TEXT_MARQUEE);
	frame(5,BTN_CROSS); assert(connects==1);
	frame(0,BTN_RIGHT); assert(s_settingsRoomRow==2);
	frame(5,BTN_CROSS); assert(connects==1);
	frame(2,BTN_CROSS); assert(s_connEditing);
	strcpy(s_roomDraft.server,"other"); resolved=1; frame(2,0);
	assert(!strcmp(rooms[2].server,"other") && strstr(rooms[1].server,"a-very-long-hostname"));
	failWrite=1;
	frame(2,BTN_CROSS); strcpy(s_roomDraft.server,"unsaved"); resolved=1; frame(2,0);
	assert(!strcmp(s_roomDraft.server,"other") && s_roomNotice);
	failWrite=0;
	frame(6,BTN_CROSS); assert(rooms[2].kind==AP_SAVE_ROOM_HOSTED);
	frame(6,BTN_CROSS); assert(rooms[2].kind==AP_SAVE_ROOM_NONE);
	frame(7,BTN_CROSS); assert(!show);
	frame(1,BTN_RIGHT); frame(2,0);
	assert(valueMode[2]==TEXT_MARQUEE && strstr(rowValue[2],"Player 3"));
	frame(2,BTN_CROSS); assert(choose==2 && connects==1);
	struct RectMenu parent={0};
	APSaveRoom originals[4];
	memcpy(originals,rooms,sizeof originals);
	MM_ConfigOpenSaveRoomDraft(1,&parent,&rooms[1]);
	frame(0,BTN_RIGHT); assert(s_settingsRoomRow==1);
	frame(2,BTN_CROSS); strcpy(s_roomDraft.server,"draft-host"); resolved=1; frame(2,0);
	assert(!s_roomDraft.password[0]);
	frame(4,BTN_CROSS); strcpy(s_roomDraft.password,"new-password"); resolved=1; frame(4,0);
	frame(6,BTN_CROSS); frame(6,BTN_CROSS);
	assert(s_roomDraft.kind==AP_SAVE_ROOM_NONE && !s_roomDraft.password[0]);
	SaveRoom_FinishDraft(NULL);
	assert(draftResult==-1 && !s_roomDraftOnly && ui.ptrDesiredMenu==&parent && !memcmp(originals,rooms,sizeof originals));
	MM_ConfigOpenSaveRoomDraft(1,&parent,&rooms[1]); frame(5,BTN_CROSS);
	assert(draftResult==1 && !strcmp(returnedDraft.password,"pw") && !memcmp(originals,rooms,sizeof originals));
	MM_ConfigOpenSaveRoomDraft(1,&parent,&rooms[1]);
	frame(1,BTN_RIGHT); frame(3,BTN_CROSS);
	assert(s_roomDraftOnly && s_roomNotice); // No seed chosen.
	SaveRoom_PickSolo("0123456789abcdef","Solo Player","LocalSeed");
	frame(1,BTN_LEFT); assert(!strcmp(s_roomDraft.password,"pw"));
	frame(1,BTN_RIGHT); frame(3,BTN_CROSS);
	assert(returnedDraft.kind==AP_SAVE_ROOM_SOLO && !strcmp(returnedDraft.player,"Solo Player") &&
		!returnedDraft.password[0] && !memcmp(originals,rooms,sizeof originals));
	MM_ConfigOpenSaveRoomDraft(1,&parent,&rooms[1]);
	frame(6,BTN_CROSS); frame(6,BTN_CROSS); frame(5,BTN_CROSS);
	assert(returnedDraft.kind==AP_SAVE_ROOM_NONE && !memcmp(originals,rooms,sizeof originals));
	puts("PASS per-save settings, failed edit recovery, clear confirmation and loaded-only reconnect");
}
