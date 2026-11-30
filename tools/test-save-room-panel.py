"""Exercise the production profile grid and detail panel with a draw recorder."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / "game/SelectProfile.c").read_text()

def function(name):
    start = src.index("static void " + name + "(")
    return src[start:src.index("\n}", start) + 2]

fixture = r'''
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "ap/ap_save_room.h"
#define CTR_AP 1
enum {FONT_SMALL, FONT_BIG, WHITE, ORANGE, RED, JUSTIFY_CENTER, TEXT_MARQUEE,
      TEXT_SLOT_CONNECTION, TEXT_SLOT_SOLO_VALUE, AP_SOLO_SESSION_STOPPING,
      AP_SOLO_JOB_RUNNING, LNG_DATA_ON_MEMORY_CARD_IS_OUT_OF_DATE};
typedef struct {int x,y,w,h;} RECT;
struct RectMenu {int rowSelected,drawStyle;};
struct AdvProgress {int characterID;};
struct MemcardProfile {struct AdvProgress advProgress[4];} card;
static struct MemcardProfile *SelectProfile_MemcardProfile(void) { return &card; }
static struct {struct {uint32_t uiOT[8];} otMem;} buffer;
static struct {typeof(buffer)*backBuffer;} gt={&buffer};
static struct {int memcardSlot,memcardAction,boolMemcardDataValid,mcScreenText;char *lngStrings[30];typeof(gt)*gGT;} state, *sdata=&state;
static int mode=0x10;
#define SelectProfile_AllProfiles_Mode() (&mode)
enum {MC_SCREEN_ERROR_NODATA=-2};
static struct {int lngStringsSaveLoadDelete[8];} data;
static APSaveRoom binding;
static int selected, show=1, ready=1, s_soloRoomLabelsRequested, boxes, rects, tiles, texts;
static char lines[2][384],slot[32],heading[64];
static int bottom;
int AP_SaveRoom_Read(int row,APSaveRoom *out) {assert(row==selected); *out=binding;return ready;}
int AP_SaveRoom_ShowAddress(void) {return show;}
static int AP_Solo_SessionState(void) {return 0;}
static int AP_Solo_JobState(void) {return 0;}
static int AP_Solo_ListStart(void) {return 1;}
static int AP_Solo_CachedRoomLabel(const char *id,const char *player,char *out,int n)
{snprintf(out,n,"Solo: Forest, P2 of 2");return 1;}
static void SelectProfile_DrawAdvProfile(struct AdvProgress *p,int x,int y,int hi,int i,int style) {
    assert(i==tiles++ && hi==(selected==i)); bottom=y+0x3d;
    if (state.mcScreenText==MC_SCREEN_ERROR_NODATA) assert(p->characterID<0);
}
static void DecalFont_DrawLine(const char *s,int x,int y,int f,int c) {if (f==FONT_BIG) snprintf(heading,sizeof heading,"%s",s);}
static void DecalFont_DrawLineOT(const char*s,int x,int y,int f,int c,uint32_t *ot) {
    assert(y>=185 && y+8<=217);snprintf(slot,sizeof slot,"%s",s);texts++;
}
static void DecalFont_DrawLineBox(const char*s,int x,int y,int w,int f,int c,int mode,int key,uint32_t*ot) {
    assert(x>=134 && x+w<=472 && y>=185 && y+8<=217 && boxes<2);
    snprintf(lines[boxes++],sizeof lines[0],"%s",s);
}
static void RECTMENU_DrawInnerRect(RECT *r,int flags,uint32_t*ot) {
    assert(tiles==4 && r->y>bottom && r->y+r->h<=218);rects++;
}
'''
main = r'''
static void draw(int row){
    selected=row; boxes=rects=tiles=texts=0; lines[0][0]=lines[1][0]=0;
    struct RectMenu menu={row,0}; SelectProfile_DrawAdvRows(&menu,0); assert(tiles==4);
}
int main(void){
    state.gGT=&gt;state.lngStrings[0]="Choose";
    binding.kind=AP_SAVE_ROOM_HOSTED;strcpy(binding.player,"AppieCTR2");strcpy(binding.server,"localhost:38281");
    draw(1); assert(rects==1 && texts==1 && boxes==2 && !strcmp(slot,"Slot 2") &&
        !strcmp(lines[0],"Online: AppieCTR2") && !strcmp(lines[1],"localhost:38281"));
    assert(!strcmp(heading,"Choose an Adventure save"));
    state.mcScreenText=MC_SCREEN_ERROR_NODATA; draw(3); state.mcScreenText=0;
    show=0;draw(0);assert(boxes==1 && !strstr(lines[0],"localhost"));
    binding.kind=AP_SAVE_ROOM_SOLO;draw(2);assert(boxes==2 && strstr(lines[1],"P2 of 2"));
    binding.kind=AP_SAVE_ROOM_NONE;draw(3);assert(boxes==1 && !strcmp(lines[0],"No room"));
    ready=0;draw(1);assert(!strcmp(lines[0],"Room settings unavailable"));
    state.memcardSlot=1;draw(1);assert(!texts && !boxes && !rects && !strcmp(heading,"Choose"));
    state.memcardSlot=0;state.memcardAction=1;state.boolMemcardDataValid=1;
    draw(1);assert(!texts && !boxes && !rects);
}
'''
with tempfile.TemporaryDirectory() as work:
    file = Path(work) / "panel.c"
    file.write_text(fixture + function("SelectProfile_DrawSelectedRoom") + "\n" +
                    function("SelectProfile_DrawAdvRows") + "\n" + main)
    exe = Path(work) / "panel"
    subprocess.run(["cc", "-std=gnu99", "-I", str(root), str(file), "-o", str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
print("PASS: four profile tiles, selected slot panel, hidden address and card warning")
