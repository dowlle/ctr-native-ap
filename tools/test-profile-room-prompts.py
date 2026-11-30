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
#include "include/platform/native_menu.h"
#define CTR_NATIVE 1
enum { BTN_CROSS_one = 16, BTN_SQUARE_one = 32, BTN_CIRCLE = 64, BTN_TRIANGLE = 0x40000 };
enum { AP_NET_STATUS_ERROR=1, AP_NET_STATUS_CONNECTED, AP_NET_STATUS_UNREACHABLE, AP_NET_STATUS_RETRY_STOPPED,
       AP_SOLO_SESSION_FAILED, AP_SAVE_ROOM_SOLO, HIDE_MODEL=128, FONT_SMALL, JUSTIFY_CENTER, ORANGE, WHITE };
struct Instance { unsigned flags; struct { int t[3]; } matrix; };
struct SelectProfileLoadSaveObj { struct {struct Instance *inst;} icons[12]; };
struct RectMenu { int unused; };
struct Profile { char name[16]; };
enum {MC_SCREEN_ERROR_NODATA=-2, MC_SCREEN_FORMATTING=-1};
static struct { struct SelectProfileLoadSaveObj *ptrLoadSaveObj; unsigned buttonTapPerPlayer[1]; struct Profile advProgress;
    int mcScreenText, memcardSlot, memoryCard_SizeRemaining, memcardAction; short unk_memcardRelated_8008d928[1]; } state, *sdata=&state;
static struct { struct Profile advProgress[4]; } card;
static struct { int character_phase_present; } ctr_cfg;
static struct { int kind; char roomId[32], seed[16], server[64], player[16], fingerprint[16]; } s_pickedRoom, s_pendingBinding;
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
#define AP_SaveRoom_ShowAddress() (0)
#define ap_net_last_error() ("failed")
static void MM_ConfigOpenSaveRoom(int row, struct RectMenu *menu) {
    (void)row; (void)menu; ++edits;
    for (int i=0; i<12; ++i) assert(!sdata->ptrLoadSaveObj->icons[i].inst || (icons[i].flags & HIDE_MODEL));
}
char *NativeMenu_Labels(const char *hint) {
    static char label[128]; size_t i;
    for (i=0; hint[i]; ++i) label[i]=NativeMenu_LabelGlyph(hint[i],letters);
    label[i]=0; return label;
}
static void DecalFont_DrawMultiLine(const char *text, int x, int y, int width, int font, int flags) {
    (void)text; (void)x; (void)width; (void)font; (void)flags;
    assert(y==0x50); /* Only the message may wrap between words. */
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
fixture += function("static int SelectProfile_RoomFrame(")
fixture += r'''
int main(void) {
    struct SelectProfileLoadSaveObj obj={0};
    sdata->ptrLoadSaveObj=&obj;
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
        s_roomGate=cases[j].gate;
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
    assert(s_roomGate==ROOM_GATE_REPLACE && !begins && !s_newAdventure);
    sdata->buttonTapPerPlayer[0]=BTN_TRIANGLE; SelectProfile_RoomFrame(NULL);
    assert(s_roomGate==ROOM_GATE_SLOT_ACTION && !begins);
    SelectProfile_RoomFrame(NULL);
    assert(s_roomGate==ROOM_GATE_IDLE && !begins);
    SelectProfile_SelectRoomRow(mode,2); sdata->buttonTapPerPlayer[0]=BTN_CROSS_one; SelectProfile_RoomFrame(NULL);
    assert(begins==1 && !s_newAdventure);
    SelectProfile_SelectRoomRow(mode,2); sdata->buttonTapPerPlayer[0]=BTN_SQUARE_one; SelectProfile_RoomFrame(NULL);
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
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-I", str(root), str(path / "prompts.c"),
                    "-o", str(path / "prompts")], check=True)
    subprocess.run([str(path / "prompts")], check=True)
