// cc -m32 -ffunction-sections -fdata-sections -Wl,--gc-sections -DCTR_NATIVE -DCTR_AP -DCTR_CUSTOM_TRACKS -DCTR_CUSTOM_PACKAGES -DBUILD=926 -I include -I . tools/test-custom-manager.c -o /tmp/test-custom-manager
/* Production manager input and font-bound checks; workers/rendering are stubbed. */
#include <stdio.h>
#include "menu-label-stub.h"
#include <string.h>
#include <common.h>
#include <platform/native_input.h>
#include <platform/native_assets.h>
#include <platform/native_custom_track_library.h>
#include <platform/native_saphi_catalogue.h>
#include "../ap/ap_solo.h"
struct sData sdata_static;
struct Data data;
#define DecalFont_DrawLineOT UnusedDraw
#include "../game/DecalFont.c"
#undef DecalFont_DrawLineOT
#include "../game/230/MM_CustomText.c"
#define CONN_PAD_COMMIT (RAW_BTN_CROSS | RAW_BTN_CIRCLE)
#define CONN_PAD_CANCEL (RAW_BTN_TRIANGLE | RAW_BTN_START)
static struct CustomTrackLibrary s_contentLibrary;
static int s_contentLibraryTab, s_contentSearchEditing, s_contentSearchPadPrev, s_contentStoreWanted;
static char s_contentSearchBackup[81], s_contentInstallPin[65];
static struct CustomSaphiCatalogue *s_saphiCatalogue;
static int s_saphiRefreshBusy, s_saphiLoaded, s_saphiDownloading;
static char s_saphiMessage[512], s_saphiQuery[81];
static size_t s_saphiSelection[2];
static int checks, failures, refreshResult, installResult, starts, textResult;
static int musicStarts, musicResult = -1;
static int publishOK=1, publishCalls;
static struct CustomSaphiRevision rows[9];
#define CHECK(x) do { checks++; if (!(x)) { failures++; printf("FAIL %d: %s\n",__LINE__,#x); } } while (0)
static void MM_CustomLibrary_Tick(int reload) { (void)reload; }
static int MM_CustomLibrary_Busy(void) { return s_saphiDownloading; }
int Platform_InputRawGamepadButtons(void) { return 0; }
int NativeText_Result(void) { return textResult; }
void NativeText_Resolve(int result) { textResult=result; }
void NativeText_End(void) { textResult=0; }
int NativeText_Cursor(void) { return 0; }
void NativeText_MoveCursor(int dir) { (void)dir; }
void NativeText_EnableCursor(void) { }
void NativeText_Begin(char *b,int c,int x,int y,int w,int h,int p)
{ (void)b;(void)c;(void)x;(void)y;(void)w;(void)h;(void)p; }
const char *NativeAssets_GetAssetDir(void) { return "/test"; }
const char *NativeAssets_GetBaseDir(void) { return "/test"; }
void XdeltaImport_SetSoloRoot(const char *dir) { (void)dir; }
int XdeltaImport_ReplacedCount(void) { return 0; }
int XdeltaImport_ReplacedCopy(int i,char a[65],char b[65],char c[37],char d[65],char e[65]) { (void)i;(void)a;(void)b;(void)c;(void)d;(void)e; return 0; }
int XdeltaImport_KeptOldCopies(void) { return 0; }
int OtherFX_Play(u32 a,int b) { (void)a;(void)b;return 0; }
int CustomSaphi_StartRefresh(const char *assets) { (void)assets; return 1; }
int CustomSaphi_PollRefresh(struct CustomSaphiCatalogue **out,char *error,size_t n)
{ if(refreshResult==1)*out=(void*)2; if(refreshResult==-2)snprintf(error,n,"Offline"); return refreshResult; }
void CustomSaphi_Free(struct CustomSaphiCatalogue **p) { *p=NULL; }
size_t CustomSaphi_Count(const struct CustomSaphiCatalogue *p) { return p ? 9:0; }
const struct CustomSaphiRevision *CustomSaphi_Row(const struct CustomSaphiCatalogue *p,size_t i)
{ (void)p;return &rows[i]; }
int CustomSaphi_StartInstall(const struct CustomSaphiRevision *r,const struct CustomSaphiRevision *companion,const char *a,const char *pin)
{ (void)r;(void)companion;(void)a;(void)pin;starts++;return 1; }
int CustomSaphi_StartMusicRepair(const struct CustomSaphiCatalogue *c,const char *a)
{ (void)c;(void)a;musicStarts++;musicResult=0;return 1; }
int CustomSaphi_PollMusicRepair(int *repaired)
{ int s=musicResult;if(s==1){*repaired=1;musicResult=-1;}return s; }
int CustomSaphi_PollInstall(char pin[65],char *e,size_t n)
{ if(installResult==1){strcpy(pin,"fixture");if(e&&n)e[0]=0;}return installResult; }
int AP_Solo_PublishInstalledStore(const char *pin,char *error,size_t n)
{ (void)pin;publishCalls++;if(!publishOK)snprintf(error,n,"Index unavailable");return publishOK; }
static char drawn[4096];
void DecalFont_DrawLineOT(char *s,int x,int y,s16 f,int flags,uint32_t *ot)
{ (void)ot; int w=DecalFont_GetLineWidth(s,f);if(flags&JUSTIFY_CENTER)x-=w/2;CHECK(x>=0&&x+w<=512&&y>=0&&y+8<=216);
  if(strlen(drawn)+strlen(s)+2<sizeof drawn){strcat(drawn,s);strcat(drawn,"\n");} }
void RECTMENU_DrawInnerRect(RECT *r,int x,uint32_t *ot)
{ (void)x;(void)ot;CHECK(r->x>=0&&r->x+r->w<=512&&r->y+r->h<=216); }
void CTR_Box_DrawClearBox(const RECT *r,const Color *c,int t,uint32_t *ot)
{ (void)c;(void)t;(void)ot;CHECK(r->x+r->w<=512); }

#include "../include/ctr_menu_scrollbar.h"
/* The scroll bar (A4-36): the real thumb geometry, drawn through the highlight stub above so its bounds checks apply. */
static int scrollBars;
void CTR_MenuDrawScrollBar(int x, int y, int h, int total, int visible, int top, uint32_t *ot)
{
	int ty, th;
	if (!CTR_ScrollBarThumb(total, visible, top, h, 8, &ty, &th))
		return;
	scrollBars++;
	RECT track = {x, y, 4, h}, thumb = {x, y + ty, 4, th};
	CTR_Box_DrawClearBox(&track, NULL, 0, ot);
	CTR_Box_DrawClearBox(&thumb, NULL, 0, ot);
}
/* xdelta import view (0.3.0): worker, dialog and disc are stubbed. Unused
   with -DMM_IMPORT_PLAYER, where the page does not include the importer. */
#include <platform/native_xdelta_import.h>
static int pickState=-1, scanState=-1, installState=-1, scanStarts, installStarts, discards, folderCount;
static struct XdeltaImportSummary fakeSummary;
static unsigned char lastSelected[CTR_XDELTA_ITEM_MAX];
int XdeltaImport_ListFolder(const char *a,char names[][CTR_XDELTA_NAME_MAX],int max)
{ (void)a; for(int i=0;i<folderCount&&i<max;i++) snprintf(names[i],CTR_XDELTA_NAME_MAX,"Pack %d.xdelta",i); return folderCount<max?folderCount:max; }
const char *NativeDiscImage_GetPath(void) { return "/disc.bin"; }
int XdeltaPick_Start(void) { pickState=0; return 1; }
static int abandons;
void XdeltaPick_Abandon(void) { abandons++; pickState=-1; }
int XdeltaPick_Poll(char *path,size_t size) { int s=pickState; if(s==1) snprintf(path,size,"/patches/Pack.xdelta"); if(s==1||s==2) pickState=-1; return s; }
int XdeltaImport_StartScan(const char *p,const char *d,const char *a) { (void)p;(void)d;(void)a; scanStarts++; scanState=0; return 1; }
int XdeltaImport_PollScan(int *progress,struct XdeltaImportSummary *s,char *e,size_t n)
{ *progress=37; if(scanState==1) *s=fakeSummary; if(scanState==-2) snprintf(e,n,"Patch does not match this disc"); return scanState; }
void XdeltaImport_DiscardScan(void) { discards++; scanState=-1; }
int XdeltaImport_StartPatchStates(const char *a,char names[][CTR_XDELTA_NAME_MAX],int count) { (void)a;(void)names;(void)count; return 1; }
int XdeltaImport_PollPatchStates(struct XdeltaPatchState *out,int max) { memset(out,0,sizeof(*out)*(size_t)max); return 1; }
int XdeltaImport_SetItemTitle(unsigned item,const char *title) { (void)item;(void)title; return 1; }
static int lastWhere, dropState;
int XdeltaImport_StartInstall(const unsigned char *sel,unsigned count,const char *a,int where)
{ (void)a; memcpy(lastSelected,sel,count); lastWhere=where; installStarts++; installState=0; return 1; }
int XdeltaPick_TakeDrop(char *path,size_t size) { int s=dropState; if(s==1) snprintf(path,size,"/drop/LRG2.xdelta"); dropState=0; return s; }
int XdeltaImport_PollInstall(int *installed,char *e,size_t n) { (void)e;(void)n; int s=installState; if(s==1){*installed=2;installState=-1;} return s; }
static int saphiBusy;
int ap_custom_track_download_busy(char *text, int size)
{ if (text && size > 0) snprintf(text, size, "%s", saphiBusy ? "Project Saphi is busy, waiting 60s" : ""); return saphiBusy; }
/* The track author permission check (A4-74): the real resolver is
   ap/ap_track_consent.cpp (tools/test-track-consent.cpp); here one Saphi
   track id is refused and the list can be missing. */
#include "../ap/ap_track_consent.h"
static int permDenied=-1, permListed=1, consentRefreshes, permState=AP_TRACK_CONSENT_DONE;
int ap_track_consent_status(int *source,char *detail,int n)
{ if(source)*source=AP_TRACK_CONSENT_SOURCE_LIVE; if(detail&&n>0)detail[0]=0; return permState; }
int ap_track_permission(int track,int author,int saphi,const char *key)
{ (void)author;(void)saphi;(void)key; return !permListed ? AP_TRACK_PERMISSION_UNKNOWN : track==permDenied ? AP_TRACK_PERMISSION_DENY : AP_TRACK_PERMISSION_ALLOW; }
const char *ap_track_permission_text(void)
{ return permListed ? "The author has not allowed in-game download." : "Permission list not loaded, so download is off."; }
int ap_track_consent_refresh_assets(const char *a) { (void)a; consentRefreshes++; return 1; }
#include "../game/230/MM_CustomManager.c"
static void tick(int buttons) { struct GamepadBuffer pad={0};pad.buttonsTapped=buttons;drawn[0]=0;MM_ConfigProc_TrackLibrary(NULL,NULL,&pad); }
int main(void)
{
 data.font_charPixWidth[FONT_SMALL]=13;data.font_charPixWidth[FONT_BIG]=17;
 data.font_puncPixWidth[FONT_SMALL]=7;data.font_puncPixWidth[FONT_BIG]=11;
 data.font_buttonPixWidth[FONT_SMALL]=2;data.font_buttonPixWidth[FONT_BIG]=16;
 for(int i=0;i<9;i++){rows[i].trackID=i+1;memset(rows[i].title,'W',640);strcpy(rows[i].version,"1.0.0");strcpy(rows[i].author,"Very long author display name");}
 tick(0);CHECK(s_saphiRefreshBusy);
 saphiBusy=60;tick(0);CHECK(strstr(drawn,"Project Saphi is busy, waiting 60s"));
 saphiBusy=0;tick(0);CHECK(!strstr(drawn,"Project Saphi is busy"));
 permState=AP_TRACK_CONSENT_LOADING;
 refreshResult=1;tick(0);CHECK(s_saphiCatalogue==(void*)2&&musicStarts==0);
 permState=AP_TRACK_CONSENT_DONE;tick(0);CHECK(musicStarts==1);
 musicResult=1;tick(0);CHECK(s_contentStoreWanted&&musicStarts==1);
 s_contentStoreWanted=0;
 tick(BTN_UP);CHECK(s_saphiSelection[0]==8);tick(BTN_DOWN);CHECK(s_saphiSelection[0]==0);
 tick(BTN_L2);refreshResult=-2;tick(0);CHECK(s_saphiCatalogue==(void*)2&&!s_saphiRefreshBusy);
 strcpy(rows[0].disabledReason,"Files not hosted");tick(BTN_CROSS);CHECK(starts==0);
 rows[0].disabledReason[0]=0;tick(BTN_CROSS);CHECK(starts==1&&s_saphiDownloading);
 tick(BTN_CROSS);CHECK(starts==1);
 installResult=1;tick(0);CHECK(!s_saphiDownloading&&s_contentStoreWanted&&publishCalls==1);
 s_saphiDownloading=1;publishOK=0;installResult=1;tick(0);
 CHECK(strstr(s_saphiMessage,"publication failed")!=NULL);
 publishOK=1;
 tick(BTN_R1);CHECK(s_contentLibraryTab==1);
 struct CustomTrackLibraryEntry installed={0};installed.installed=1;strcpy(installed.title,"Installed track");
 s_contentLibrary.entries=&installed;s_contentLibrary.count=1;s_contentStoreWanted=0;
 tick(BTN_CROSS);CHECK(s_contentStoreWanted&&starts==1);
 tick(BTN_R2);CHECK(s_contentSearchEditing);strcpy(s_saphiQuery,"no match");textResult=2;tick(0);CHECK(!s_contentSearchEditing&&!s_saphiQuery[0]);
 /* One track row for two revisions; latest downloadable beats an unavailable current. */
 tick(BTN_R1);s_saphiSelection[0]=0;
 rows[1].trackID=rows[0].trackID;strcpy(rows[0].version,"1.9.0");strcpy(rows[1].version,"1.10.0");
 rows[1].lev.id=42;rows[1].vrm.id=43;
 tick(BTN_UP);CHECK(s_saphiSelection[0]==7);tick(BTN_DOWN);
 CHECK(MM_CustomSourcePreferred(&rows[1],&rows[0]));
 rows[0].current=1;strcpy(rows[0].disabledReason,"Files not hosted");CHECK(MM_CustomSourcePreferred(&rows[1],&rows[0]));
 rows[0].current=0;rows[0].disabledReason[0]=0;
 tick(BTN_SQUARE);CHECK(s_saphiVersionTrack==rows[0].trackID);tick(0);
 tick(BTN_UP);CHECK(s_saphiSelection[0]==1);tick(BTN_TRIANGLE);CHECK(!s_saphiVersionTrack&&s_saphiSelection[0]==0);
 installed.local.trackID=rows[1].trackID;installed.local.levID=42;installed.local.vrmID=43;strcpy(installed.version,"1.10.0");
 int older;CHECK(MM_CustomSourceInstalled(&rows[1],&older)==&installed);
 int before=starts;tick(BTN_CROSS);CHECK(starts==before);
 /* Same track files, but Saphi now lists the track's music: an update, not installed. */
 rows[1].sca.id=77;CHECK(MM_CustomSourceInstalled(&rows[1],&older)==NULL && older==1);
 installed.local.scaID=77;CHECK(MM_CustomSourceInstalled(&rows[1],&older)==&installed && older==0);
 rows[1].sca.id=0;CHECK(MM_CustomSourceInstalled(&rows[1],&older)==&installed && older==0);
 installed.local.scaID=0;
 /* Installed tab: which pages list the track, and why not Arcade (two lines). */
 tick(BTN_R1);CHECK(s_contentLibraryTab==1);s_saphiMessage[0]=0;
 installed.local.arcade=1;installed.local.timeTrial=1;tick(0);
 CHECK(strstr(drawn,"\nArcade\n")&&strstr(drawn,"\nFiles\nverified\n"));
 installed.local.arcade=0;strcpy(installed.local.arcadeReason,"No AI paths");tick(0);
 CHECK(strstr(drawn,"\nTime Trial\n")&&strstr(drawn,"\nNo AI paths\n")&&!strstr(drawn,"verified"));
 strcpy(installed.local.arcadeReason,"Grid: 3 of 8");tick(0);CHECK(strstr(drawn,"\nGrid: 3 of 8\n"));
 installed.local.timeTrial=0;strcpy(installed.local.timeTrialReason,"No lap checkpoints");tick(0);
 CHECK(strstr(drawn,"\nNo races\n")&&strstr(drawn,"\nNo lap\ncheckpoints\n")&&!strstr(drawn,"..."));
 strcpy(installed.local.timeTrialReason,"Files failed checks");tick(0);
 CHECK(strstr(drawn,"\nFiles failed\nchecks\n"));
 /* A revision the store scan refused stays listed with its reason; a row
    that is only in the catalogue does not. */
 installed.installed=0;installed.scanFailed=1;strcpy(installed.disabledReason,"Hash mismatch");tick(0);
 CHECK(strstr(drawn,"\nNot installed\n")&&(strstr(drawn,"Hash\nmismatch\n")||strstr(drawn,"Hash mismatch\n"))&&!strstr(drawn,"verified"));
 installed.scanFailed=0;strcpy(installed.disabledReason,"Catalogue only");tick(0);
 CHECK(strstr(drawn,"No installed")&&!strstr(drawn,"Catalogue only"));
#ifndef MM_IMPORT_PLAYER
 /* Import track files: Select opens it, back closes it before Options can. */
 s_saphiDownloading=0;tick(BTN_SELECT);CHECK(MM_CustomImport_Active());
 folderCount=2;tick(BTN_SQUARE);tick(0);CHECK(strstr(drawn,"Choose a file")&&strstr(drawn,"Pack 1.xdelta"));
 tick(BTN_DOWN);tick(BTN_CROSS);CHECK(scanStarts==1);
 tick(0);CHECK(strstr(drawn,"Reading patch\n37%"));
 tick(BTN_TRIANGLE);CHECK(discards==1&&MM_CustomImport_Active()&&strstr(s_importMessage,"cancelled"));
 tick(BTN_UP);tick(BTN_CROSS);CHECK(pickState==0);tick(0);CHECK(strstr(drawn,"Waiting"));
 tick(BTN_TRIANGLE);CHECK(abandons==1&&MM_CustomImport_Active()&&s_importStage==IMPORT_CHOOSE);
 tick(BTN_CROSS);CHECK(pickState==0);
 pickState=1;tick(0);CHECK(scanStarts==2);
 fakeSummary.count=3;
 fakeSummary.items[0].offered=1;strcpy(fakeSummary.items[0].title,"Snowy Valley");strcpy(fakeSummary.items[0].tags,"Race TT Arcade Relic CTR");
 fakeSummary.items[1].offered=1;memset(fakeSummary.items[1].title,'W',150);
 strcpy(fakeSummary.items[2].title,"LRG2Pancho slot 169");strcpy(fakeSummary.items[2].reason,"Arena: not supported yet");
 scanState=1;tick(0);CHECK(strstr(drawn,"[x] Snowy Valley")&&strstr(drawn,"2 tracks"));
 tick(BTN_DOWN);tick(BTN_DOWN);tick(BTN_SQUARE);tick(0);CHECK(strstr(drawn,"Skipped")&&strstr(drawn,"Arena: not"));
 {
  unsigned char selection[sizeof s_importSelected];
  memcpy(selection,s_importSelected,sizeof selection);memset(s_importSelected,0,sizeof s_importSelected);
  tick(BTN_CROSS);CHECK(strstr(s_importMessage,"Nothing selected")&&strstr(drawn,"Nothing")&&strstr(drawn,"selected."));
  tick(BTN_UP);CHECK(!s_importMessage[0]);
  tick(BTN_DOWN);CHECK(!s_importMessage[0]&&strstr(drawn,"Skipped")&&strstr(drawn,"Arena: not"));
  memcpy(s_importSelected,selection,sizeof selection);
 }
 tick(BTN_UP);tick(BTN_SQUARE);tick(BTN_CROSS);CHECK(installStarts==1&&lastSelected[0]&&!lastSelected[1]&&!lastSelected[2]);
 CHECK(lastWhere==CTR_XDELTA_INSTALL_PACKAGES);
 installState=1;s_contentStoreWanted=0;tick(0);CHECK(strstr(s_importMessage,"Installed 2 tracks")&&s_contentStoreWanted);
 s_contentLibraryTab=0;tick(BTN_CROSS);CHECK(!MM_CustomImport_Active()&&s_contentLibraryTab==1);
 tick(BTN_SELECT);scanState=-1;tick(BTN_CROSS);pickState=1;tick(0);scanState=-2;tick(0);
 CHECK(strstr(drawn,"Patch does not match")||strstr(s_importMessage,"Patch does not match"));
 tick(BTN_TRIANGLE);CHECK(!MM_CustomImport_Active());
 /* A patch dropped on the window opens the import and starts reading it;
    a file that is not a patch says so. A drop during a scan is turned away,
    so Back never starts it. */
 before=scanStarts;dropState=1;tick(0);CHECK(MM_CustomImport_Active()&&scanStarts==before+1&&!strcmp(s_importPath,"/drop/LRG2.xdelta"));
 dropState=1;tick(0);CHECK(dropState==0&&scanStarts==before+1&&strstr(s_importMessage,"Finish or cancel"));
 tick(BTN_TRIANGLE);CHECK(scanStarts==before+1&&s_importStage==IMPORT_CHOOSE);
 tick(BTN_TRIANGLE);dropState=2;tick(0);CHECK(dropState==0&&strstr(s_importMessage,"Drop an .xdelta"));
 tick(BTN_TRIANGLE);CHECK(!MM_CustomImport_Active());
#else
 /* Player client (tools/ci/harnesses.txt runs this file with
    -DMM_IMPORT_PLAYER): the importer is on Custom Content, not on the Track
    Library page. Select opens nothing, no hint is drawn, and a dropped patch
    waits for Custom Content. */
 s_saphiDownloading=0;tick(BTN_SELECT);tick(0);CHECK(!strstr(drawn,"Import")&&!strstr(drawn,"Choose a file"));
 dropState=1;tick(0);CHECK(dropState==1);dropState=0;
#endif
 /* A4-74: Browse lists only tracks whose author said yes, Download refuses
    the rest, and with no permission list Browse says why instead of looking empty. */
 s_contentLibraryTab=0;s_saphiVersionTrack=0;s_saphiQuery[0]=0;s_saphiDownloading=0;s_saphiMessage[0]=0;
 for(int i=0;i<9;i++){rows[i].trackID=i+1;strcpy(rows[i].version,"1.0.0");rows[i].disabledReason[0]=0;rows[i].current=0;}
 CHECK(consentRefreshes>=2); /* the first load and L2 */
 tick(0);{char *p=strstr(drawn,"1/9");CHECK(p!=NULL);}
 permDenied=1;s_saphiSelection[0]=0;tick(0);CHECK(strstr(drawn,"1/8")!=NULL);
 /* The refused row cannot be reached any more; a direct Download of it is refused too. */
 /* Two revisions of the refused track: both left out. The first listed row (track 2) still downloads. */
 {int b=starts;
  rows[1].trackID=1;tick(0);CHECK(strstr(drawn,"1/7")!=NULL);
  rows[1].trackID=2;tick(BTN_CROSS);CHECK(starts==b+1);s_saphiDownloading=0;installResult=-1;}
 permListed=0;tick(0);CHECK(strstr(drawn,"0/0")&&strstr(drawn,"Permission")&&!strstr(drawn,"...")&&!strstr(drawn,"Catalogue unavailable"));
 {int b=starts;tick(BTN_CROSS);CHECK(starts==b);}
 permListed=1;permDenied=-1;
 CHECK(CustomRevision_Compare("2.0.0","1.99.0")>0);
 CHECK(CustomRevision_Compare("1.0.0","1.0.0-rc1")>0);
 CHECK(scrollBars>0);
 printf("custom manager: %d checks, %d failures\n",checks,failures);return failures!=0;
}
