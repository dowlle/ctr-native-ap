#!/usr/bin/env python3
"""Compile the production receipt and trap feed entry points with host stubs."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
src = (root / 'ap/ap_hooks_feed.c').read_text()
runtime = (root / 'ap/ap_traps.c').read_text()
boundary = runtime[runtime.index('if (boundary)'):runtime.index('\n\tw.context =')]
assert boundary.index('AP_TrapSaveFeedIdentities') < boundary.index('AP_TrapSchedMapChange')
assert 'AP_TrapSchedReceive(&g_sched' not in boundary
assert boundary.count('AP_TrapReceiveOwed(') == 7
net = (root / 'ap/ap_hooks_net.c').read_text()
hooks = (root / 'ap/ap_hooks.c').read_text()
assert 'AP_WriteLogLine(msg, liveItemBatch || i + 1 == n);' in net
assert 'if (liveItemBatch) AP_UnlockReasonsAfterItem();' in net
held = net[net.index('if (AP_ArcadeHoldsRoom())'):]
held = held[:held.index('}') + 1]
assert 'AP_FeedLinesReceiptTick(&ap_feed);' in src[src.index('void AP_FeedEndDrain'):]
surface = src[src.index('static void AP_FeedTickAndDraw'):]
surface = surface[surface.index('if (playableRace != 0)'):]
begin = surface.index('{')
depth, end = 1, begin + 1
while depth:
    depth += (surface[end] == '{') - (surface[end] == '}')
    end += 1
surface = surface[:end]

def function(name, source=src, prefix='void '):
    start = source.index(prefix + name + '(')
    begin = source.index('{', start)
    depth = 1
    end = begin + 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

stubs = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ap/ap_feed_lines_logic.h"
#include "ap/ap_item_flags.h"
#include "ap/ap_class_check_policy.h"
#include "ap/ap_trap_sched_logic.h"
#define CTR_AP
#include "include/platform/native_config.h"
#define AP_FEED_ITEM_CAP 32
#define AP_FEED_PLAYER_CAP 24
#define AP_FEED_FMT_OWN "%s"
#define AP_FEED_FMT_FOREIGN "%s FROM %s"
#define AP_FEED_FMT_SENT "%s TO %s"
#define AP_FEED_ITEM_UNKNOWN "AP ITEM"
#define CORTEX_RED 7
static AP_FeedLines ap_feed;
static AP_TrapSched g_sched;
static int active=1, ap_feed_primed=1;
NativeConfig g_config = { .itemFeed = AP_ITEM_FEED_ALL };
static long long ap_feed_hwm=-1;
static int ctr_cfg_active(void) { return active; }
static int AP_FeedConsumeSelfRung(long long item) { (void)item;return 0; }
static int ap_net_self_slot(void) { return 1; }
static int recipientSave = -1;
static int AP_Solo_RecipientSave(int player) { return player == 2 ? recipientSave : -1; }
static int ap_net_item_text(long long item,int player,char *a,int ac,char *b,int bc) {
    (void)item;(void)player;snprintf(a,ac,"WUMPA FRUIT");snprintf(b,bc,"OTHER");return 1;
}
static unsigned scout_flags;
static int ap_net_scout_known(long code, long long *item, int *player, unsigned *flags) {
    *item=10; *player=2; *flags=scout_flags; return code==100;
}
static int ap_net_scout_text(long code, char *a, int ac, char *b, int bc) {
    (void)code; return ap_net_item_text(10,2,a,ac,b,bc);
}
static void AP_CeremonySanitize(const char *s,char *d,int n) { snprintf(d,n,"%s",s); }
static int AP_ItemDisplayAlias(long long item,char *d,int n) { (void)item;(void)d;(void)n;return 0; }
static int AP_CeremonyNameIsBlank(const char *s) { return !*s; }
static int AP_ClassFontColor(unsigned flags) { return AP_ItemFlagsClass(flags); }
static int AP_ArcadeHoldsRoom(void) { return 1; }
#define TEXT_SLOT_FEED 100
static int reset_count;
static void DecalFont_ResetLineBox(int slot) { assert(slot>=100 && slot<105);++reset_count; }
#define AP_READ_LOG "test.log"
#define AP_READ_LOG_OLD "test.old"
#define AP_READ_LOG_MAX 4096
#define AP_PERF_SEC_LOG_IO 1
static void AP_PerfSectionBegin(int s) { assert(s == AP_PERF_SEC_LOG_IO); }
static void AP_PerfSectionEnd(int s) { assert(s == AP_PERF_SEC_LOG_IO); }
static FILE *ap_log_file;
static int flushes;
static void count_flush(FILE *f) { ++flushes; assert(fflush(f) == 0); }
#define fflush count_flush
'''
tests = r'''
int main(void) {
    for (int i=0; i<32; ++i) AP_WriteLogLine("r", i + 1 == 32);
    assert(flushes == 1);
    AP_AppendLog("live");
    assert(flushes == 2 && ftell(ap_log_file) == 36);
    fclose(ap_log_file);
    AP_FeedLinesReset(&ap_feed);
    ap_feed_primed=0;
    AP_FeedOnItemReceived(10,1,0,0);
    assert(!ap_feed.qcount);
    ap_feed_primed=1;
    AP_FeedOnItemReceived(10,1,0,0);
    assert(!ap_feed.qcount);
    AP_FeedOnItemReceived(10,1,1,0);
    AP_FeedOnItemReceived(10,1,2,0);
    assert(ap_feed.qcount==1 && !strcmp(ap_feed.queue[0].text,"2 WUMPA FRUIT"));
    AP_FeedOnItemReceived(10,1,3,AP_ITEM_FLAG_PROGRESSION);
    AP_FeedOnItemReceived(10,1,4,AP_ITEM_FLAG_PROGRESSION);
    AP_FeedOnItemReceived(10,1,5,AP_ITEM_FLAG_USEFUL);
    AP_FeedOnItemReceived(10,1,6,AP_ITEM_FLAG_USEFUL);
    assert(ap_feed.qcount==5);
    AP_FeedOnItemReceived(10,1,7,0);
    assert(ap_feed.qcount==6); // progression/useful broke the filler run
    AP_FeedOnItemReceived(10,2,8,0);
    AP_FeedOnItemReceived(10,2,9,0);
    assert(ap_feed.qcount==7 && strstr(ap_feed.queue[6].text,"2 WUMPA FRUIT FROM OTHER"));
    g_config.itemFeed=AP_ITEM_FEED_IMPORTANT;
    AP_FeedLinesFilterImportant(&ap_feed);
    assert(ap_feed.qcount==4);
    AP_FeedOnItemReceived(10,2,10,0);
    assert(ap_feed.qcount==4);
    AP_FeedOnItemReceived(10,2,11,AP_ITEM_FLAG_TRAP);
    assert(ap_feed.qcount==5);
    AP_FeedOnLocationSent(100);
    assert(ap_feed.qcount==5);
    scout_flags=AP_ITEM_FLAG_USEFUL;
    AP_FeedOnLocationSent(100);
    assert(ap_feed.qcount==6 && !strcmp(ap_feed.queue[5].text,"WUMPA FRUIT TO OTHER"));
    g_config.itemFeed=AP_ITEM_FEED_ALL;
    scout_flags=0;
    recipientSave=2;
    AP_FeedOnLocationSent(100);
    assert(ap_feed.qcount==7 && !strcmp(ap_feed.queue[6].text,"WUMPA FRUIT TO SLOT 3"));
    AP_FeedLinesReset(&ap_feed);
    AP_FeedTrapLine(13,0,1,AP_FEED_TRAP_ARMED,"NITRO DROP ARMED",1);
    assert(!ap_feed.qcount);
    AP_FeedTrapLine(13,0,1,AP_FEED_TRAP_ARMED,"NITRO DROP ARMED",0);
    AP_FeedTrapLine(13,1,2,AP_FEED_TRAP_ARMED,"NITRO DROP ARMED",0);
    assert(ap_feed.qcount==1 && !strcmp(ap_feed.queue[0].text,"2 NITRO DROP ARMED"));
    AP_FeedTrapLine(13,0,1,AP_FEED_TRAP_INCOMING,"NITRO DROP INCOMING",1);
    assert(ap_feed.qcount==1 && !strcmp(ap_feed.queue[0].text,"2 NITRO DROP INCOMING"));
    active=0;
    AP_FeedOnItemReceived(10,1,10,0);
    AP_FeedTrapLine(13,2,3,AP_FEED_TRAP_FIRED,"NITRO DROP",1);
    assert(ap_feed.qcount==1 && ap_feed.queue[0].copies==2);
    active=1;
    AP_FeedLinesReset(&ap_feed);
    AP_FeedOnItemReceived(10,1,20,0);
    for (int i=0;i<239;i++) held_frame();
    AP_FeedOnItemReceived(10,1,21,0);
    assert(ap_feed.qcount==1 && ap_feed.queue[0].copies==2);
    held_frame();
    AP_FeedOnItemReceived(10,1,22,0);
    assert(ap_feed.qcount==2 && ap_feed.queue[1].copies==1);
    AP_FeedLinesReset(&ap_feed);
    AP_FeedTrapLine(13,0,1,AP_FEED_TRAP_ARMED,"FORCED USF ARMED",0);
    AP_FeedLinesPromote(&ap_feed);
    AP_FeedLinesReceipt(&ap_feed,10,1,1,"KEEP",3);
    ap_feed.stagger=0;AP_FeedLinesPromote(&ap_feed);
    AP_FeedTrapLine(14,1,2,AP_FEED_TRAP_ARMED,"OTHER ARMED",0);
    race_surface(0);
    assert(ap_feed.vcount==2 && ap_feed.qcount==1 && reset_count==0);
    race_surface(1);
    assert(ap_feed.vcount==1 && ap_feed.qcount==0 && !strcmp(ap_feed.vis[0].text,"KEEP"));
    assert(reset_count==5);
    AP_FeedTrapLine(13,0,3,AP_FEED_TRAP_ARMED,"FORCED USF ARMED",0);
    assert(ap_feed.qcount==1);
    race_surface(2); // results can be the first non-hub surface drawn
    assert(ap_feed.vcount==1 && ap_feed.qcount==0 && reset_count==5);
    // The real boundary snapshot/reissue glue moves display identity while the
    // scheduler retains its original fresh-sequence ordering behavior.
    AP_FeedLinesReset(&ap_feed);
    AP_TrapSchedReset(&g_sched);
    int old=AP_TrapSchedReceive(&g_sched,AP_TRAP_FLATTEN);
    unsigned first=g_sched.slots[old].seq;
    g_sched.slots[old].state=AP_TRAP_SLOT_ACTIVE;
    AP_FeedTrapLine(AP_TRAP_FLATTEN,old,first,AP_FEED_TRAP_FIRED,"FLATTEN",1);
    AP_FeedLinesPromote(&ap_feed);
    int oldSlots[AP_TRAP_EFFECT_COUNT];unsigned oldSeqs[AP_TRAP_EFFECT_COUNT];
    AP_TrapSaveFeedIdentities(oldSlots,oldSeqs);
    AP_TrapSchedMapChange(&g_sched);
    AP_TrapSchedReceive(&g_sched,AP_TRAP_BOOST); // occupies the original slot
    AP_TrapReceiveOwed(AP_TRAP_FLATTEN,oldSlots,oldSeqs);
    assert(g_sched.slots[1].effect==AP_TRAP_FLATTEN && g_sched.slots[1].seq>first);
    AP_FeedTrapLine(AP_TRAP_FLATTEN,1,g_sched.slots[1].seq,AP_FEED_TRAP_INCOMING,"FLATTEN INCOMING",1);
    assert(ap_feed.vcount==1 && ap_feed.qcount==0 && ap_feed.vis[0].copies==1);
    assert(!strcmp(ap_feed.vis[0].text,"FLATTEN INCOMING"));
    // A second restart still represents that one receipt.
    g_sched.slots[1].state=AP_TRAP_SLOT_ACTIVE;
    AP_TrapSaveFeedIdentities(oldSlots,oldSeqs);
    AP_TrapSchedMapChange(&g_sched);
    AP_TrapReceiveOwed(AP_TRAP_FLATTEN,oldSlots,oldSeqs);
    AP_FeedTrapLine(AP_TRAP_FLATTEN,1,g_sched.slots[1].seq,AP_FEED_TRAP_INCOMING,"FLATTEN INCOMING",1);
    assert(ap_feed.vis[0].copies==1);
    int real=AP_TrapSchedReceive(&g_sched,AP_TRAP_FLATTEN);
    AP_FeedTrapLine(AP_TRAP_FLATTEN,real,g_sched.slots[real].seq,AP_FEED_TRAP_INCOMING,"FLATTEN INCOMING",1);
    assert(ap_feed.vis[0].copies==2 && !strcmp(ap_feed.vis[0].text,"2 FLATTEN INCOMING"));
    // A queued line follows a later reissue too; an expired line adds a fresh 1.
    AP_FeedLinesReset(&ap_feed);
    AP_FeedTrapLine(AP_TRAP_FLATTEN,1,90,AP_FEED_TRAP_FIRED,"FLATTEN",1);
    AP_FeedTrapReissue(AP_TRAP_FLATTEN,1,90,4,91);
    AP_FeedTrapLine(AP_TRAP_FLATTEN,4,91,AP_FEED_TRAP_INCOMING,"FLATTEN INCOMING",1);
    assert(ap_feed.qcount==1 && ap_feed.queue[0].copies==1);
    AP_FeedLinesReset(&ap_feed);
    AP_FeedTrapReissue(AP_TRAP_FLATTEN,4,91,2,92);
    AP_FeedTrapLine(AP_TRAP_FLATTEN,2,92,AP_FEED_TRAP_INCOMING,"FLATTEN INCOMING",1);
    assert(ap_feed.qcount==1 && ap_feed.queue[0].copies==1);
    puts("production receipt flags, replay, option off, sender and race/hub trap entry points PASS");
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path/'test.c').write_text(stubs + function('AP_WriteLogLine', hooks, 'static void ') +
                              function('AP_AppendLog', hooks, 'static void ') +
                              function('AP_ItemFeedMode', src, 'static int ') +
                              function('AP_FeedFiltersItem', src, 'static int ') +
                              function('AP_FeedOnItemReceived') +
                              function('AP_FeedOnLocationSent', src, 'static void ') +
                              function('AP_FeedTrapLine') +
                              function('AP_FeedTrapReissue') +
                              function('AP_TrapSaveFeedIdentities',runtime,'static void ') +
                              function('AP_TrapReceiveOwed',runtime,'static void ') +
                              'static void held_frame(void) { ' + held + ' }' +
                              'static void race_surface(int playableRace) { ' + surface + ' }' + tests)
    subprocess.run(['cc','-std=c99','-Wall','-Wextra','-I',str(root),
                    str(path/'test.c'),'-o',str(path/'test')],check=True)
    subprocess.run([str(path/'test')], cwd=path, check=True)
