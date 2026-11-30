"""Compile the production shop row and capture its rendered text and colour.

Network lookups and the font are stubbed; name selection, alias ordering,
owner suffix, clipping and scrolling run from ap_wumpa_shop_ui.c itself.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'ap/ap_wumpa_shop_ui.c').read_text()
start = source.index('static int AP_WShopTextWidth(')
row = source[start:source.index('static void AP_WShopDraw(void)', start)]
hint_start = source.index('static int AP_WShopHint(')
hint = source[hint_start:source.index('int AP_WumpaShopGreenMenuRow(', hint_start)]
prelude = r'''
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ap/ap_trap_display_logic.h"
#include "ap/ap_hint_filters_logic.h"
#include "ap/ap_text_clip.h"
#include "ap/ap_wumpa_shop.h"
#include "include/text_box.h"
#define FONT_SMALL 0
#define WHITE 10
#define ORANGE 11
#define GRAY 12
#define RED 13
#define JUSTIFY_RIGHT 256
#define AP_WSHOP_NAME_X 0x44
#define AP_WSHOP_RIGHT_X 0x1d0
static AP_WumpaShopConfig ctr_wumpa_shop;
static struct {
    int trap_display, shop_trap_items, shop_hints_progression_only;
    unsigned trap_display_salt, shop_trap_items_salt;
} ctr_cfg;
static struct { char hintedSeed[108]; int hinted[AP_WUMPA_SHOP_HUBS]; } ap_wshop;
static int known = 1, text_known = 1, owner = 1, state = AP_WUMPA_SLOT_FOR_SALE;
static long long unknown_hint, sold_hint, bought_hint, trap_hint, useful_hint;
static long long hinted[AP_WUMPA_SHOP_MAX_SLOTS];
static int hint_count, hint_submitted = 1;
static unsigned real_flags = AP_ITEM_FLAG_TRAP;
static char drawn[128];
static int drawn_color;
static const char *real_name = "LIMP MODE";
static int ap_net_self_slot(void) { return 1; }
static int ap_net_is_connected(void) { return 1; }
static void ap_net_seed_name(char *s, int n) { snprintf(s, n, "seed"); }
static void ap_net_slot_name(char *s, int n) { snprintf(s, n, "slot"); }
static void ap_net_room_endpoint(char *s, int n) { snprintf(s, n, "room"); }
static int ap_net_location_checked(long long code) { return code == sold_hint; }
static int ap_net_wumpa_bought(long long code) { return code == bought_hint; }
static int ap_net_wumpa_hint(const long long *codes, int n)
{
    if (!hint_submitted) return 0;
    hint_count = n;
    memcpy(hinted, codes, n * sizeof *codes);
    return 1;
}
static int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags)
{
    if (item) *item = 35010212;
    if (player) *player = owner;
    *flags = item ? real_flags : code == trap_hint ? AP_ITEM_FLAG_TRAP | AP_ITEM_FLAG_PROGRESSION :
                                  code == useful_hint ? AP_ITEM_FLAG_USEFUL : AP_ITEM_FLAG_PROGRESSION;
    return known && code != unknown_hint;
}
static int ap_net_scout_text(long long code, char *item, int ni, char *player, int np)
{ (void)code; snprintf(item, ni, "%s", real_name); snprintf(player, np, "OTHER"); return text_known; }
static void AP_CeremonySanitize(const char *s, char *out, int n) { snprintf(out, n, "%s", s); }
static int AP_CeremonyNameIsBlank(const char *s) { return !*s; }
// Deliberately provide an alias that would expose the trap if applied last.
static int AP_ItemDisplayAlias(long long item, char *out, int n)
{ (void)item; snprintf(out, n, "%s", "TRAP ALIAS"); return 1; }
static int AP_WShopSlotState(int hub, int k) { (void)hub; (void)k; return state; }
static int AP_ClassFontColor(unsigned flags) { return AP_ItemFlagsClass(flags); }
static int DecalFont_GetLineWidthStrlen(char *s, int n, int font)
{ (void)font; return (n < 0 ? (int)strlen(s) : n) * 7; }
static void DecalFont_DrawLine(char *s, int x, int y, int font, int color)
{ (void)y; (void)font; if (x == AP_WSHOP_NAME_X) { snprintf(drawn, sizeof drawn, "%s", s); drawn_color = color; } }
void DecalFont_DrawLineBox(const char *s,int x,int y,int width,short font,int color,int mode,int slot,unsigned int *ot)
{ (void)mode;(void)slot;(void)ot;assert(DecalFont_GetLineWidthStrlen((char *)s,-1,font)<=width);DecalFont_DrawLine((char *)s,x,y,font,color); }
'''
tests = r'''
int main(void)
{
    {
        char name[AP_SHOP_TRAP_NAME_CAP];
        const char *expected[] = {"OPTION", "OTION", "PPOTION", "OOTION"};
        for (unsigned long long rule = 0; rule < sizeof expected / sizeof expected[0]; ++rule)
        {
            AP_ShopTrapFakeName(rule << 48, 1, name);
            assert(!strcmp(name, expected[rule]));
        }
    }
    long long loc;
    int selected;
    int prog1 = 0, filler1 = 0;
    ctr_cfg.trap_display = 1;
    ctr_cfg.trap_display_salt = 12345;
    ctr_wumpa_shop.slot[0][0].code = 35028600;
    {
        unsigned flags = AP_TrapDisplayShopFlags(1, 12345, 35028600, real_flags);
        const char *label = flags & AP_ITEM_FLAG_PROGRESSION ? "PROGRESSION ITEM" : "FILLER ITEM";
        for (selected = 0; selected <= 1; selected++)
        {
            int states[] = {AP_WUMPA_SLOT_FOR_SALE, AP_WUMPA_SLOT_LOCKED,
                            AP_WUMPA_SLOT_TOO_POOR, AP_WUMPA_SLOT_PENDING};
            unsigned i;
            for (i = 0; i < sizeof states / sizeof states[0]; i++)
            {
                state = states[i];
                AP_WShopDrawRow(0, 0, 0, selected);
                assert(!strcmp(drawn, label));
                assert(drawn_color == (state == AP_WUMPA_SLOT_LOCKED ? GRAY : AP_ClassFontColor(flags)));
            }
        }
        state = AP_WUMPA_SLOT_FOR_SALE;
        owner = 2;
        AP_WShopDrawRow(0, 0, 0, 1);
        {
            char want[64];
            snprintf(want, sizeof want, "%s (OTHER)", label);
            assert(!strcmp(drawn, want));
        }
        owner = 1;
        text_known = 0;
        AP_WShopDrawRow(0, 0, 0, 1);
        assert(!strcmp(drawn, label));
        text_known = 1;
    }
    // A4-50: as_progression in the shop splits per location like mixed does,
    // so both labels appear and one slot keeps its label.
    for (loc = 35028600; loc < 35028800; loc++)
    {
        unsigned flags = AP_TrapDisplayShopFlags(1, 12345, loc, real_flags);
        if (flags & AP_ITEM_FLAG_PROGRESSION)
            prog1++;
        else
            filler1++;
        ctr_wumpa_shop.slot[0][0].code = loc;
        AP_WShopDrawRow(0, 0, 0, 0);
        assert(!strcmp(drawn, flags & AP_ITEM_FLAG_PROGRESSION ? "PROGRESSION ITEM" : "FILLER ITEM"));
        assert(drawn_color == AP_ClassFontColor(flags));
    }
    assert(prog1 > 60 && filler1 > 60);
    ctr_cfg.trap_display = 2;
    for (loc = 35028600; loc < 35028800; loc++)
    {
        unsigned flags = AP_TrapDisplayShopFlags(2, 12345, loc, real_flags);
        ctr_wumpa_shop.slot[0][0].code = loc;
        for (selected = 0; selected <= 1; selected++)
        {
            AP_WShopDrawRow(0, 0, 0, selected);
            assert(!strcmp(drawn, flags & AP_ITEM_FLAG_PROGRESSION ? "PROGRESSION ITEM" : "FILLER ITEM"));
            assert(drawn_color == AP_ClassFontColor(flags));
        }
    }
    state = AP_WUMPA_SLOT_SOLD;
    AP_WShopDrawRow(0, 0, 0, 1);
    assert(!strcmp(drawn, "TRAP ALIAS") && drawn_color == GRAY);
    state = AP_WUMPA_SLOT_FOR_SALE;
    ctr_cfg.trap_display = 0;
    AP_WShopDrawRow(0, 0, 0, 1);
    assert(!strcmp(drawn, "TRAP ALIAS") && drawn_color == AP_ITEM_CLASS_TRAP);
    ctr_cfg.trap_display = 1;
    real_flags = AP_ITEM_FLAG_PROGRESSION;
    AP_WShopDrawRow(0, 0, 0, 1);
    assert(!strcmp(drawn, "TRAP ALIAS")); // non-traps retain ordinary aliases
    known = 0;
    AP_WShopDrawRow(0, 0, 0, 1);
    assert(!strcmp(drawn, "UNKNOWN ITEM") && drawn_color == WHITE);
    known = 1;
    real_flags = AP_ITEM_FLAG_TRAP;
    ctr_cfg.shop_trap_items_salt = 12345;
    for (int mode = AP_SHOP_TRAPS_GENERIC; mode <= AP_SHOP_TRAPS_FAKE_NAMES; ++mode)
    {
        ctr_cfg.shop_trap_items = mode;
        for (loc = 35028600; loc < 35028800; loc++)
        {
            char local[64], remote[72], no_typo[AP_SHOP_TRAP_NAME_CAP];
            state = AP_WUMPA_SLOT_FOR_SALE;
            owner = 1;
            ctr_cfg.trap_display = AP_TRAP_DISPLAY_SHOWN;
            ctr_wumpa_shop.slot[0][0].code = loc;
            AP_WShopDrawRow(0, 0, 0, 0);
            assert(strcmp(drawn, "TRAP ALIAS"));
            assert(strlen(drawn) < AP_SHOP_TRAP_NAME_CAP);
            strcpy(local, drawn);
            if (mode == AP_SHOP_TRAPS_GENERIC)
            {
                int progression = AP_TrapDisplayMixedLooksProgression(12345, loc);
                assert(!strcmp(local, progression ? "PROGRESSION ITEM" : "FILLER ITEM"));
                assert(drawn_color == (progression ? AP_ITEM_CLASS_PROGRESSION : AP_ITEM_CLASS_FILLER));
            }
            else
            {
                AP_ShopTrapFakeName(AP_TrapDisplayHash(12345, loc), 0, no_typo);
                assert((!strcmp(local, no_typo)) == (mode == AP_SHOP_TRAPS_FAKE_NAMES));
                assert(drawn_color == AP_ITEM_CLASS_PROGRESSION);
            }
            ctr_cfg.trap_display = AP_TRAP_DISPLAY_MIXED;
            ctr_cfg.trap_display_salt = 42;
            state = AP_WUMPA_SLOT_PENDING;
            AP_WShopDrawRow(0, 0, 0, 1);
            assert(!strcmp(drawn, local));
            state = AP_WUMPA_SLOT_TOO_POOR;
            owner = 2;
            snprintf(remote, sizeof remote, "%s (OTHER)", local);
            AP_WShopDrawRow(0, 0, 0, 1);
            assert(!strcmp(drawn, remote));
            state = AP_WUMPA_SLOT_LOCKED;
            AP_WShopDrawRow(0, 0, 0, 1);
            assert(!strcmp(drawn, remote) && drawn_color == GRAY);
            state = AP_WUMPA_SLOT_SOLD;
            AP_WShopDrawRow(0, 0, 0, 1);
            assert(!strcmp(drawn, "LIMP MODE (OTHER)") && drawn_color == GRAY);
            owner = 1;
            AP_WShopDrawRow(0, 0, 0, 1);
            assert(!strcmp(drawn, "TRAP ALIAS") && drawn_color == GRAY);
        }
    }
    ctr_wumpa_shop.state = AP_WUMPA_SHOP_VALID;
    ctr_wumpa_shop.hints = 1;
    ctr_wumpa_shop.slots = 5;
    for (int i = 0; i < ctr_wumpa_shop.slots; ++i)
        ctr_wumpa_shop.slot[0][i].code = 35028600 + i;
    trap_hint = 35028600;
    unknown_hint = useful_hint = 35028601;
    sold_hint = 35028603;
    bought_hint = 35028604;
    hint_submitted = 0;
    assert(!AP_WShopHint(0) && !ap_wshop.hinted[0]);
    hint_submitted = 1;
    assert(AP_WShopHint(0) && ap_wshop.hinted[0]);
    assert(hint_count == 1 && hinted[0] == 35028602);
    unknown_hint = 0;
    ap_wshop.hinted[0] = 0;
    AP_WShopHint(0);
    assert(hint_count == 2 && hinted[0] == useful_hint && hinted[1] == 35028602);
    ap_wshop.hinted[0] = 0;
    ctr_cfg.shop_hints_progression_only = 1;
    AP_WShopHint(0);
    assert(hint_count == 1 && hinted[0] == 35028602);
    ap_wshop.hinted[0] = 0;
    ctr_cfg.shop_hints_progression_only = 0;
    ctr_cfg.shop_trap_items = AP_SHOP_TRAPS_OFF;
    AP_WShopHint(0);
    assert(hint_count == 3 && hinted[0] == trap_hint);
    puts("PASS: production shop disguise, remote and sold rows, and legacy and filtered hints");
    return 0;
}
'''
with tempfile.TemporaryDirectory(prefix='ctr-trap-shop-') as tmp:
    src = Path(tmp) / 'shop.c'
    exe = Path(tmp) / 'shop'
    src.write_text(prelude + hint + row + tests)
    subprocess.run(['cc', '-std=c99', '-Wall', '-Wextra', '-Werror', '-I', str(root), str(src), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
