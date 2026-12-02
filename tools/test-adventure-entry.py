"""Every way into the Adventure save rows leaves the Adventure game mode state set.

Play Solo (title) and room links reach SelectProfile_OpenBound without passing
the title's Adventure row. Before the fix ADVENTURE_MODE stayed cleared by the
title row choice, so MainInit_Drivers spawned no CPUs for the whole session.
Runs the real shared helper, then checks the production call sites.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
select = (root / "game/SelectProfile.c").read_text()
flow = (root / "game/230/MM_MenuFlow.c").read_text()
link = (root / "ap/ap_link.c").read_text()
play = (root / "game/230/MM_ConfigMenu.c").read_text()

def body(text, signature):
    start = text.index(signature)
    return text[start:text.index("\n}\n", start) + 3]

fixture = r'''
#include <assert.h>
#include <stdio.h>
enum { BATTLE_MODE = 0x20, TIME_TRIAL = 0x20000, ADVENTURE_ARENA = 0x100000, ARCADE_MODE = 0x400000,
       ADVENTURE_CUP = 0x10000000, ADVENTURE_MODE = 0x80000, MAIN_MENU = 0x2000, LOADING = 0x1 };
enum { CUP_ANY_KIND = 0x30, CHEAT_WUMPA = 0x100, CHEAT_MASK = 0x200, CHEAT_TURBO = 0x400,
       CHEAT_ENGINE = 0x800, CHEAT_BOMBS = 0x1000, KEEP2 = 0x40000 };
struct GameTracker { int gameMode1, gameMode2; char numLaps; };
#include "ap/ap_adventure_entry.h"
int main(void)
{
    /* Title state after a PLAY SOLO row: every mode bit cleared, any leftovers. */
    static const int starts1[] = { MAIN_MENU, MAIN_MENU | ARCADE_MODE, MAIN_MENU | TIME_TRIAL | BATTLE_MODE,
                                   MAIN_MENU | ADVENTURE_ARENA | ADVENTURE_CUP, MAIN_MENU | ADVENTURE_MODE };
    for (unsigned i = 0; i < sizeof starts1 / sizeof *starts1; i++) {
        struct GameTracker gt = { starts1[i] | LOADING,
            CUP_ANY_KIND | CHEAT_WUMPA | CHEAT_MASK | CHEAT_TURBO | CHEAT_ENGINE | CHEAT_BOMBS | KEEP2, 1 };
        AP_AdventureEntry_Apply(&gt);
        assert(gt.gameMode1 & ADVENTURE_MODE);
        assert(!(gt.gameMode1 & (BATTLE_MODE | TIME_TRIAL | ADVENTURE_ARENA | ARCADE_MODE | ADVENTURE_CUP)));
        assert(gt.gameMode1 & MAIN_MENU && gt.gameMode1 & LOADING);
        assert(!(gt.gameMode2 & (CUP_ANY_KIND | CHEAT_WUMPA | CHEAT_MASK | CHEAT_TURBO | CHEAT_ENGINE | CHEAT_BOMBS)));
        assert(gt.gameMode2 & KEEP2);
        assert(gt.numLaps == 3);
    }
    puts("ok");
    return 0;
}
'''
with tempfile.TemporaryDirectory() as d:
    src = Path(d) / "fixture.c"
    exe = Path(d) / "fixture"
    src.write_text(fixture)
    subprocess.check_call(["cc", "-std=c99", "-Wall", "-I", str(root), "-o", str(exe), str(src)])
    out = subprocess.check_output([str(exe)], text=True)
    assert out.strip() == "ok"

# The shared entry for every way into the Adventure rows applies the helper.
rows = body(select, "static void SelectProfile_OpenAdventureRows(int row)")
assert "AP_AdventureEntry_Apply(sdata->gGT);" in rows
bound = body(select, "void SelectProfile_OpenBound(int row)")
assert "SelectProfile_OpenAdventureRows(row);" in bound
assert "SelectProfile_OpenBound(requestedRow);" in play
assert "SelectProfile_OpenBound(ap_link_row);" in link
# The title Adventure row uses the same helper.
adv = flow[flow.index("if (choose == 0x4c)"):]
adv = adv[:adv.index("return;")]
assert "AP_AdventureEntry_Apply(gGT);" in adv
print("test-adventure-entry: ok")
