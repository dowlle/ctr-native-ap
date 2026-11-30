"""Run the production room gate and grid icon updates with a captured renderer."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "game/SelectProfile.c").read_text()


def function(signature):
    start = source.index(signature)
    return source[start:source.index("\n}\n", start) + 3]


fixture = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ap/ap_slot_room_logic.h"
#include "ap/ap_save_room.h"
#include "include/platform/native_menu.h"
#define CTR_NATIVE 1
enum { BTN_CROSS_one = 16, BTN_SQUARE_one = 32, BTN_CIRCLE = 64, BTN_TRIANGLE = 0x40000 };
enum { AP_NET_STATUS_ERROR=1, AP_NET_STATUS_CONNECTED, AP_NET_STATUS_UNREACHABLE, AP_NET_STATUS_RETRY_STOPPED,
       AP_SOLO_SESSION_FAILED, HIDE_MODEL=128, FONT_SMALL, JUSTIFY_CENTER, ORANGE, WHITE,
       TEXT_MARQUEE, TEXT_SLOT_CONNECTION, TEXT_SLOT_SOLO_VALUE };
struct Instance { unsigned flags; struct { int t[3]; } matrix; };
struct SelectProfileLoadSaveObj { struct {struct Instance *inst;} icons[12]; };
struct RectMenu { int unused; };
struct Profile { char name[16]; };
enum {MC_SCREEN_ERROR_NODATA=-2, MC_SCREEN_FORMATTING=-1};
static struct { int menuSubmitName; } data;
static struct { struct { unsigned uiOT[8]; } otMem; } buffer;
static struct { typeof(buffer) *backBuffer; } tracker={&buffer};
static struct { void *ptrDesiredMenu; typeof(tracker) *gGT; struct SelectProfileLoadSaveObj *ptrLoadSaveObj; unsigned buttonTapPerPlayer[1]; struct Profile advProgress;
    int mcScreenText, memcardSlot, memoryCard_SizeRemaining, memcardAction; short unk_memcardRelated_8008d928[1]; } state, *sdata=&state;
static struct { struct Profile advProgress[4]; } card;
static struct { int character_phase_present; } ctr_cfg;
static APSaveRoom s_pickedRoom,s_pendingBinding,s_originalRoom,s_overwriteDraft,stored,editorInitial;
static int s_usingOverwriteDraft,s_overwriteSaveRow=-1,s_firstSaveRow,showAddress,editRow;
static int s_roomRow, s_restoringHub, s_deleteFromLoad, s_pendingWriteRow=-1, s_newAdventure, s_waitForDataSince;
static int active, timer, leaves, edits, begins, applies, deletes, copies, removes, clears, letters;
static int occupiedFixture=1, s_boundRow=-1, denied, mode;
typedef short s16;
#define CTR_AP 1
#define SelectProfile_AllProfiles_Mode() (&mode)
#define OtherFX_Play(a,b) (++denied)
static char s_roomSeed[256], s_roomFingerprint[17], footer[128];
static struct Instance icons[12];
#define SelectProfile_UI_ConvertX(x,z) (x)
#define SelectProfile_UI_ConvertY(y,z) (y)
#define SelectProfile_MemcardProfile() (&card)
#define SelectProfile_AllProfiles_ActionActive() (&active)
#define SelectProfile_AllProfiles_TimerSaveComplete() (&timer)
#define SelectProfile_LeaveRoom() (++leaves)
#define RECTMENU_ClearInput() (++clears)
#define SelectProfile_DeleteRoomRow() (++deletes)
#define AP_Solo_RoomDelete(room) ((void)(room), ++removes)
#define SelectProfile_BeginRoom(row) (++begins)
#define SelectProfile_AdvProfileOccupied(row) (occupiedFixture)
#define SelectProfile_SaveAdvProfile(row) (++copies)
#define SelectProfile_ApplyRoom(menu) (++applies)
#define ap_net_status() (0)
#define SDL_GetTicks() (100)
#define AP_Solo_SessionState() (0)
#define ap_net_doors_ready() (0)
#define ap_net_character_known(racer) ((void)(racer),0)
#define ap_net_seed_name(dst,size) ((void)0)
#define AP_Solo_SessionError() ("failed")
#define AP_SaveRoom_ShowAddress() (showAddress)
#define AP_Solo_CachedRoomLabel(a,b,c,d) (0)
#define SelectProfile_InitAndDestroy() ((void)0)
#define RefreshCard_StopMemcardAction() ((void)0)
#define SubmitName_RestoreName(i) ((void)0)
#define SelectProfile_RestoreOverwrite() (1)
#define ap_net_last_error() ("failed")
int AP_SaveRoom_Read(int row,APSaveRoom *out) { (void)row; *out=stored; return 1;}
void MM_ConfigOpenSaveRoomDraft(int row,struct RectMenu *menu,const APSaveRoom *initial) {
    (void)menu; editRow=row; editorInitial=*initial;
}
void MM_ConfigOpenSaveRoom(int row, struct RectMenu *menu) {
    (void)row; (void)menu; ++edits;
    for (int i=0; i<12; ++i) assert(!sdata->ptrLoadSaveObj->icons[i].inst || (icons[i].flags & HIDE_MODEL));
}
static char identity[2][384];
static void DecalFont_DrawLineBox(const char *text,int x,int y,int width,int font,int flags,int scroll,int slot,unsigned *ot){
    (void)slot;(void)flags;(void)ot;assert(x==256 && (y==99 || y==113) && width==464 && font==FONT_SMALL && scroll==TEXT_MARQUEE);
    snprintf(identity[y==113],sizeof identity[0],"%s",text);
}
char *NativeMenu_Labels(const char *hint) {
    static char label[128]; size_t i;
    for (i=0; hint[i]; ++i) label[i]=NativeMenu_LabelGlyph(hint[i],letters);
    label[i]=0; return label;
}
static void DecalFont_DrawMultiLine(const char *text, int x, int y, int width, int font, int flags) {
    (void)text; (void)x; (void)width; (void)font; (void)flags;
    assert(y==0x50 || y==0x40); /* Identity prompts leave two rows below the question. */
}
static void DecalFont_DrawLine(const char *text, int x, int y, int font, int flags) {
    assert(x==0x100 && font==FONT_SMALL && flags==(JUSTIFY_CENTER|WHITE));
    int width=0;
    for (const char *p=text; *p; ++p)
        width += strchr("@[^*",*p) ? 15 : strchr(":.",*p) ? 7 : 13;
    assert(width<=0x1d0);
    if (y==0x85) snprintf(footer,sizeof footer,"%s",text);
    else {
        assert(y==0x95 && !strcmp(text,NativeMenu_Labels("@: Back")));
        strcat(footer,"\n"); strcat(footer,text);
    }
}
'''
fixture += source[source.index("enum RoomGate {"):source.index("static int s_soloRoomLabelsRequested;")]
fixture += function("static void SelectProfile_DrawAdvProfile_UpdateIcon(")
fixture += function("static void SelectProfile_SelectRoomRow(")
fixture += function("static int SelectProfile_DisableAdvInputFlags(")
fixture += function("void SelectProfile_OverwriteDraftResult(")
fixture += function("static void SelectProfile_DrawOverwriteIdentity(")
fixture += function("static int SelectProfile_RoomFrame(")
fixture += r'''
int main(void) {
    struct SelectProfileLoadSaveObj obj={0};
    sdata->ptrLoadSaveObj=&obj; sdata->gGT=&tracker;
    // Include a missing model as can happen outside the title level.
    for (int i=0; i<12; ++i) if(i!=5) obj.icons[i].inst=&icons[i];
    struct { enum RoomGate gate; char *hint; } cases[]={
        {ROOM_GATE_NONE,"*: Set up   [: Play offline\n@: Back"},
        {ROOM_GATE_SLOT_ACTION,"*: Continue   [: Overwrite\n@: Back"},
        {ROOM_GATE_REPLACE,"*: Overwrite   @: Back"}, {ROOM_GATE_CONNECTING,"@: Back"},
        {ROOM_GATE_CHANGED,"*: Load   @: Back"}, {ROOM_GATE_FAILED,"*: Retry   [: Edit\n@: Back"},
        {ROOM_GATE_STORAGE,"@: Back"}, {ROOM_GATE_EDIT,""},
        {ROOM_GATE_DELETE,"*: Delete save   @: Keep"}, {ROOM_GATE_REMOVE_SEED,"*: Delete files   @: Keep files"},
        {ROOM_GATE_COPY,"*: Confirm   @: Back"}, {ROOM_GATE_OVERWRITE_COPY,"*: Confirm   @: Back"}
    };
    for (letters=0; letters<2; ++letters)
    for (unsigned j=0; j<sizeof cases/sizeof cases[0]; ++j) {
        s_roomGate=cases[j].gate; sdata->buttonTapPerPlayer[0]=0; footer[0]=0;
        for (int i=0; i<12; ++i) icons[i].flags=0x200;
        assert(SelectProfile_RoomFrame(NULL));
        for (int i=0; i<12; ++i) if (obj.icons[i].inst) assert(icons[i].flags==(HIDE_MODEL|0x200));
        assert(!strcmp(footer,NativeMenu_Labels(cases[j].hint)));
        sdata->buttonTapPerPlayer[0]=letters ? BTN_TRIANGLE : BTN_CIRCLE;
        assert(SelectProfile_RoomFrame(NULL));
        if (cases[j].gate==ROOM_GATE_REPLACE) {
            assert(s_roomGate==ROOM_GATE_CONNECTION_CHOICE); SelectProfile_RoomFrame(NULL);
            assert(s_roomGate==ROOM_GATE_SLOT_ACTION); SelectProfile_RoomFrame(NULL);
        }
        assert(s_roomGate==ROOM_GATE_IDLE);
        assert(!SelectProfile_RoomFrame(NULL));
        for (int i=0; i<12; ++i) {
            SelectProfile_DrawAdvProfile_UpdateIcon(&obj,i,16,24);
            assert(icons[i].flags==0x200);
        }
    }
    // Exercise every displayed action as well as both back buttons above.
    sdata->buttonTapPerPlayer[0]=BTN_CROSS_one;
    for (unsigned j=0; j<sizeof cases/sizeof cases[0]; ++j) {
        s_usingOverwriteDraft=0; s_roomGate=cases[j].gate;
        SelectProfile_RoomFrame(NULL);
        if (cases[j].gate==ROOM_GATE_COPY) assert(s_roomGate==ROOM_GATE_OVERWRITE_COPY);
    }
    assert(deletes==1 && removes==1 && copies==1 && applies==1 && edits==1 && begins==6);
    sdata->buttonTapPerPlayer[0]=BTN_SQUARE_one;
    s_roomGate=ROOM_GATE_NONE; SelectProfile_RoomFrame(NULL);
    s_roomGate=ROOM_GATE_FAILED; SelectProfile_RoomFrame(NULL);
    assert(applies==2 && edits==2 && s_roomGate==ROOM_GATE_EDIT);
    sdata->ptrLoadSaveObj=NULL; s_roomGate=ROOM_GATE_STORAGE;
    assert(SelectProfile_RoomFrame(NULL));
    begins=0; s_roomGate=ROOM_GATE_IDLE;
    mode=0x10; SelectProfile_SelectRoomRow(mode,2);
    assert(s_roomGate==ROOM_GATE_SLOT_ACTION && s_roomRow==2 && !s_newAdventure && !begins);
    sdata->buttonTapPerPlayer[0]=BTN_SQUARE_one; SelectProfile_RoomFrame(NULL);
    assert(s_roomGate==ROOM_GATE_CONNECTION_CHOICE && !begins && !s_newAdventure);
    sdata->buttonTapPerPlayer[0]=BTN_TRIANGLE; SelectProfile_RoomFrame(NULL);
    assert(s_roomGate==ROOM_GATE_SLOT_ACTION && !begins);
    SelectProfile_RoomFrame(NULL);
    assert(s_roomGate==ROOM_GATE_IDLE && !begins);
    SelectProfile_SelectRoomRow(mode,2); sdata->buttonTapPerPlayer[0]=BTN_CROSS_one; SelectProfile_RoomFrame(NULL);
    assert(begins==1 && !s_newAdventure);
    stored.kind=AP_SAVE_ROOM_HOSTED; strcpy(stored.server,"private.example");strcpy(stored.password,"private");strcpy(stored.player,"AppieCTR");
    SelectProfile_SelectRoomRow(mode,2); sdata->buttonTapPerPlayer[0]=BTN_SQUARE_one; SelectProfile_RoomFrame(NULL);
    sdata->buttonTapPerPlayer[0]=0; SelectProfile_RoomFrame(NULL);
    assert(strstr(identity[0],"AppieCTR") && !identity[1][0]);
    showAddress=1;SelectProfile_RoomFrame(NULL);assert(!strcmp(identity[1],"private.example"));
    sdata->buttonTapPerPlayer[0]=BTN_SQUARE_one;SelectProfile_RoomFrame(NULL);
    assert(s_roomGate==ROOM_GATE_DRAFT_EDIT && editRow==2 && !editorInitial.server[0] && !editorInitial.password[0]);
    SelectProfile_OverwriteDraftResult(NULL);assert(s_roomGate==ROOM_GATE_CONNECTION_CHOICE);
    SelectProfile_RoomFrame(NULL); APSaveRoom other={0}; other.kind=AP_SAVE_ROOM_SOLO;
    strcpy(other.player,"AppieCTR2");strcpy(other.roomId,"forest");SelectProfile_OverwriteDraftResult(&other);
    assert(s_roomGate==ROOM_GATE_REPLACE && begins==1);
    sdata->buttonTapPerPlayer[0]=0;SelectProfile_RoomFrame(NULL);assert(strstr(identity[0],"AppieCTR2") && !strcmp(identity[1],"forest"));
    sdata->buttonTapPerPlayer[0]=BTN_CIRCLE;SelectProfile_RoomFrame(NULL);
    assert(s_roomGate==ROOM_GATE_CONNECTION_CHOICE && !strcmp(stored.player,"AppieCTR"));
    sdata->buttonTapPerPlayer[0]=BTN_CROSS_one;SelectProfile_RoomFrame(NULL);
    assert(s_roomGate==ROOM_GATE_REPLACE && !strcmp(s_overwriteDraft.player,"AppieCTR") && begins==1);
    sdata->buttonTapPerPlayer[0]=BTN_CROSS_one; SelectProfile_RoomFrame(NULL);
    assert(begins==2 && s_newAdventure);
    s_boundRow=2; SelectProfile_SelectRoomRow(mode,2); assert(begins==3 && !s_newAdventure && s_boundRow==-1);
    occupiedFixture=0; SelectProfile_SelectRoomRow(mode,3); assert(begins==4 && s_newAdventure);
    occupiedFixture=1; sdata->mcScreenText=MC_SCREEN_ERROR_NODATA; assert(SelectProfile_DisableAdvInputFlags()==0);
    SelectProfile_SelectRoomRow(mode,1); assert(begins==5 && s_newAdventure);
    s_boundRow=1; SelectProfile_SelectRoomRow(mode,1); assert(begins==6 && s_newAdventure);
    mode=0x20; assert(SelectProfile_DisableAdvInputFlags()!=0);
    SelectProfile_SelectRoomRow(mode,1); assert(begins==6 && denied==1 && !s_newAdventure);
    sdata->mcScreenText=0; SelectProfile_SelectRoomRow(mode,1); assert(begins==7 && !s_newAdventure);
    puts("PASS: room gates hide grid models, restore them on return, and display mapped controller actions");
}
'''
with tempfile.TemporaryDirectory() as work:
    path = Path(work)
    (path / "prompts.c").write_text(fixture)
    subprocess.run(["cc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-I", str(root), str(path / "prompts.c"),
                    "-o", str(path / "prompts")], check=True)
    subprocess.run([str(path / "prompts")], check=True)

storage = r'''
#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "ap/ap_save_room.h"
#define CTR_AP 1
#define OFFSETOF offsetof
typedef short s16;
struct AdvProgress {int value;};
struct MemcardProfile {int header;struct AdvProgress advProgress[4];};
static union {struct MemcardProfile card; unsigned char bytes[0x1680];} memory;
static unsigned char disk[0x1780], original[0x1780], s_overwriteBackup[0x1780];
static struct {void *ptrToMemcardBuffer2;int memcardSlot,unk_8008d73C_relatedToRowHighlighted; struct AdvProgress advProgress;
    short unk_memcardRelated_8008d928[1];} state,*sdata=&state;
static APSaveRoom s_pendingBinding,s_overwriteDraft,linked;
static int s_pendingDelete,s_activeRoomRow=2,s_pendingWriteRow=-1,s_overwriteSaveRow=2;
static char s_roomFingerprint[17];
enum { NATIVE_MEMCARD_OK,ROOM_GATE_SAVE_RETRY,ROOM_GATE_RESTORE,ROOM_GATE_STORAGE,ROOM_GATE_REMOVE_SEED };
static int active,s_roomGate,canCommit=1,writeOK=1,restoreOK=1,queued;
#define SelectProfile_MemcardProfile() (&memory.card)
#define SelectProfile_AllProfiles_ActionActive() (&active)
#define SelectProfile_CopyGameProgressToCard() ((void)0)
#define MEMCARD_SetIcon(i) ((void)0)
#define RefreshCard_StartMemcardAction(action) (++queued)
#define SelectProfile_LeaveRoom() ((void)0)
int AP_SaveRoom_CanCommitBinding(int row,const APSaveRoom*r) {assert(row==2 && !strcmp(r->player,"B"));return canCommit;}
int AP_SaveRoom_CommitBinding(int row,const APSaveRoom*r) {assert(row==2 && !strcmp(r->player,"B"));
    if(writeOK) linked=*r; return writeOK;}
int AP_SaveRoom_Read(int row,APSaveRoom*r) {(void)row;*r=linked;return 1;}
int AP_SaveRoom_Write(int row,const APSaveRoom*r) {(void)row;linked=*r;return 1;}
int AP_SaveRoom_CountSolo(const char*r) {(void)r;return 1;}
void AP_SaveRoom_Fingerprint(const void *p,size_t n,char out[17]) {int v;assert(n==sizeof v); memcpy(&v,p,n); snprintf(out,17,"%d",v);}
static int NativeMemcard_ReadSaveData(const char*n,unsigned char*p,int size,int offset){
    (void)n;assert(offset==0 && size==sizeof disk);memcpy(p,disk,size);return NATIVE_MEMCARD_OK;}
static int NativeMemcard_WriteSaveData(const char*n,const void*icon,int iconSize,const unsigned char*p,int size){
    (void)n;assert(iconSize==0x100 && size==0x1680);if(!restoreOK) return 1;
    memcpy(disk,icon,iconSize);memcpy(disk+iconSize,p,size);return NATIVE_MEMCARD_OK;}
'''
storage += function("static void SelectProfile_SaveAdvProfile(")
storage += function("static int SelectProfile_RestoreOverwrite(")
storage += function("void SelectProfile_RoomCardWritten(")
storage += r'''
int main(void) {
    state.ptrToMemcardBuffer2=memory.bytes;memset(disk,0x55,sizeof disk);memory.card.advProgress[2].value=73;
    memcpy(disk+0x100,memory.bytes,sizeof memory.bytes);memcpy(original,disk,sizeof disk);
    state.advProgress.value=1;strcpy(linked.player,"A");strcpy(s_overwriteDraft.player,"B");
    strcpy(s_roomFingerprint,"73");
    canCommit=0;SelectProfile_SaveAdvProfile(2);
    assert(!queued && memory.card.advProgress[2].value==73 && s_roomGate==ROOM_GATE_SAVE_RETRY);
    canCommit=1;strcpy(s_roomFingerprint,"74");SelectProfile_SaveAdvProfile(2);assert(!queued);
    strcpy(s_roomFingerprint,"73");SelectProfile_SaveAdvProfile(2);
    assert(queued==1 && memory.card.advProgress[2].value==1 && !strcmp(linked.player,"A"));
    memcpy(disk+0x100,memory.bytes,sizeof memory.bytes);writeOK=0;SelectProfile_RoomCardWritten(1);
    assert(s_roomGate==ROOM_GATE_SAVE_RETRY && !memcmp(original,disk,sizeof disk) && memory.card.advProgress[2].value==73);
    SelectProfile_SaveAdvProfile(2); memset(disk,0xcc,sizeof disk);restoreOK=0;SelectProfile_RoomCardWritten(0);
    assert(s_roomGate==ROOM_GATE_RESTORE && !strcmp(linked.player,"A"));
    restoreOK=1;assert(SelectProfile_RestoreOverwrite() && !memcmp(original,disk,sizeof disk));
    SelectProfile_SaveAdvProfile(2);writeOK=1;memcpy(disk+0x100,memory.bytes,sizeof memory.bytes);SelectProfile_RoomCardWritten(1);
    assert(!strcmp(linked.player,"B") && !strcmp(linked.fingerprint,"1") && s_overwriteSaveRow==-1);
    puts("PASS: overwrite first save rechecks ownership, restores the card on commit failure and retries safely");
}
'''
with tempfile.TemporaryDirectory() as work:
    path = Path(work)
    (path / "storage.c").write_text(storage)
    subprocess.run(["cc", "-std=c99", "-I", str(root), str(path / "storage.c"), "-o", str(path / "storage")], check=True)
    subprocess.run([str(path / "storage")], check=True)
