"""A4-60c: a random hub behind adventure name entry. Check the engine wiring.

tools/test-hub-name-entry.c pins the decisions (ap/ap_hub_name_entry_logic.h)
and replays the New Adventure flows; this checks the production code asks
them where the garage is special today:
- New Adventure requests the level the feature picks (hub or garage);
- the level load treats the backdrop like the garage (menu mode, one player,
  no hub threads, the garage's overlay and render flags, the racer's adventure
  pack) and gives it the hub's primitive arena, ordering table and instance
  budget, with its pointer map in the native scratch;
- CS_Garage_Init hands over to the feature, name entry Cancel leaves for the
  title, LOAD_LevelFile records the garage when the backdrop is left;
- the AP hooks that key on a hub level id alone stay quiet while it is up:
  the hub return (one-lap restore, racer lock), the goal credits, the hub save
  box close (A4-58, #667) and Discord;
- the glue is a unity member and runs from AP_OnFrame;
- A4-87: the handoff shows name entry, not only asks for it, and the two
  engine facts the C harness's menu model rests on still hold (ProcessState
  runs only while a menu is shown; only ProcessState turns the desired menu
  into the shown one), with nothing showing a menu over the hub before it;
  a held Enter or button is ignored by name entry itself (A4-87b);
- A4-90: New Adventure picks a camera path of the picked hub from the pool,
  the camera runs that path, a hub with no path is not usable, and the pool
  is the generated table (no option, no config switch);
- A6-3: after INSTANCE_LevInitAll's loop, the backdrop hides the warp pad and
  save box markers their retail birth functions hide, and starts nothing;
  the two model ids are the engine's STATIC_WARPPAD and STATIC_SAVEOBJ.
"""
from pathlib import Path
import re
import sys

root = Path(__file__).resolve().parents[1]
failures = 0


def check(label, ok):
    global failures
    print(("ok    " if ok else "FAIL  ") + label)
    failures += not ok


def body(text, signature):
    start = text.find(signature)
    if start < 0:
        return ""
    end = text.find("\n}\n", start)
    return text[start:end]


def read(rel):
    p = root / rel
    return p.read_text() if p.exists() else ""


title = read("game/230/MM_Title.c")
flow = read("game/230/MM_MenuFlow.c")
adventure = flow.split("if (choose == 0x4c)", 1)[1].split("// Time Trial", 1)[0]
ap_route, retail_route = adventure.split("#else", 1)
check("Adventure opens the slot picker directly and Back can show the title rows",
      "D230.desiredMenuIndex = 1;" in ap_route and "D230.MM_State = 2;" in ap_route
      and "mainMenu->state &= ~ONLY_DRAW_TITLE;" in ap_route
      and "&D230.menuAdventure" not in ap_route and "&D230.menuAdventure" in retail_route
      and "SelectProfile_OpenTitleSlots();" in title.split("case 1:", 1)[1].split("break;", 1)[0])
m = re.search(r"case 0:(.*?)break;", title, re.S)
case0 = m.group(1) if m else ""
check("New Adventure requests the feature's level in AP builds and the garage otherwise",
      "SelectProfile_OpenTitleSlots();" in case0
      and "MainRaceTrack_RequestLoad((s16)AP_HubNameEntry_NewAdventureLevel());" in body(read("game/SelectProfile.c"), "static void SelectProfile_ApplyRoom(")
      and "#else" in case0 and "MainRaceTrack_RequestLoad(ADVENTURE_GARAGE);" in case0.split("#else", 1)[-1])

ten = read("game/LOAD/LOAD_TenStages.c")
check("the load asks once whether this level is the backdrop", "b32 apHubBackdrop = AP_HubNameEntry_IsBackdropLevel(levelID);" in ten)
m = re.search(r"else if \(apHubBackdrop\)\s*\{(.*?)\n\t\t\}", ten, re.S)
branch = m.group(1) if m else ""
hub_branch = ten.find("else if (strncmp(gGT->levelName, sdata->s_hub, 3) == 0)")
check("the backdrop takes its own mode branch before the hub branch",
      branch != "" and 0 <= ten.find("else if (apHubBackdrop)") < hub_branch)
for needle, label in [
    ("gGT->gameMode1 |= MAIN_MENU;", "the backdrop loads in menu mode (no ADVENTURE_ARENA, no LEV_SWAP)"),
    ("gGT->numPlyrCurrGame = 1;", "one player, as the garage"),
    ("sdata->mainMenuState = MAIN_MENU_ADVENTURE;", "the garage's menu state, so stage 4 calls CS_Garage_Init"),
    ("gGT->gameMode2 |= NO_LEV_INSTANCE;", "hub instances are drawn without their threads"),
]:
    check(label, needle in branch)
code = "\n".join(l for l in branch.splitlines() if not l.strip().startswith("//"))
check("no hub mode flag leaks into the backdrop branch", "ADVENTURE_ARENA" not in code and "LEV_SWAP" not in code)
check("the garage's thread overlay (233), not the main menu's",
      "(levelID != ADVENTURE_GARAGE) && !apHubBackdrop && ((gGT->gameMode1 & MAIN_MENU) != 0)" in ten
      and "(levelID == ADVENTURE_GARAGE) || apHubBackdrop)" in ten)
check("the garage's render flags at the end of the load",
      "((gGT->gameMode1 & MAIN_MENU) != 0) && (gGT->levelID != ADVENTURE_GARAGE) && !apHubBackdrop)" in ten)
ptr = ten.find("int ptrIndex = LOAD_GetBigfileIndex(gGT->levelID, sdata->levelLOD, LVI_PTR);")
seg = ten[ptr:ptr + 900]
check("the backdrop's pointer map goes to the native scratch before it is queued",
      "if (apHubBackdrop)" in seg and "sdata->PatchMem_Ptr = NativePtrScratch_Data();" in seg
      and seg.find("sdata->PatchMem_Ptr = NativePtrScratch_Data();") < seg.find("LOAD_AppendQueue"))

init = read("game/MAIN/MainInit.c")
prim = body(init, "static int MainInit_GetPrimMemSize(")
check("primitive arena: the hub's 0x1c000, decided before the menu's 0x17c00",
      0 <= prim.find("return AP_HNE_PRIM_BYTES;") < prim.find("return 0x17c00;"))
ot = body(init, "void MainInit_OTMem(")
check("ordering table: the hub's, decided before the menu's",
      0 <= ot.find("size = AP_HNE_OT_BYTES;") < ot.find("size = 0x1800;"))
jit = body(init, "void MainInit_JitPoolsNew(")
check("render bucket and instance budget: the garage's and the hub's 0x800",
      "AP_HubNameEntry_IsBackdropLevel(gGT->levelID)" in jit and "renderBucketSize = 0x800;" in jit.split("AP_HubNameEntry_IsBackdropLevel", 1)[-1][:120])

assets = read("game/LOAD/LOAD_Assets.c")
i = assets.find("(gGT->levelID == ADVENTURE_GARAGE)")
check("driver pack: the racer's adventure pack, as the garage", i >= 0 and
      "AP_HubNameEntry_IsBackdropLevel(gGT->levelID)" in assets[i:i + 400] and "BI_ADVENTUREPACK" in assets[i:i + 600])

level = body(read("game/LOAD/LOAD_Level.c"), "void LOAD_LevelFile(")
check("LOAD_LevelFile records prevLEV through the feature before levelID changes",
      0 <= level.find("gGT->prevLEV = gGT->levelID;") < level.find("AP_HubNameEntry_OnLevelFile(gGT->prevLEV, levelID)") < level.find("gGT->levelID = levelID;"))

garage = read("game/233/CS_Garage.c")
ginit = body(garage, "void CS_Garage_Init(")
check("CS_Garage_Init hands the backdrop to the feature before the garage menu",
      0 <= ginit.find("if (AP_HubNameEntry_GarageInit())") < ginit.find("sdata->ptrActiveMenu = &gGarage.menuGarage;"))
cancel = body(garage, "int CS_Garage_APNameEntryCancelToMainMenu(")
check("name entry Cancel on the backdrop leaves for the title first",
      0 <= cancel.find("AP_HubNameEntry_CancelToTitle()") < cancel.find("AP_GarageSkip_ShouldExitToMainMenu"))

frame = read("ap/ap_hooks_frame.c")
onframe = body(frame, "void AP_OnFrame(")
check("AP_OnFrame runs the feature every frame", "AP_HubNameEntry_OnFrame(gGT);" in onframe)
check("the one-lap restore on a hub return stays quiet on the backdrop",
      "!AP_HubNameEntry_Active() &&\n\t\t\t    (int)gGT->levelID >= GEM_STONE_VALLEY" in frame)
check("the racer lock restore on a hub return stays quiet on the backdrop",
      "(int)gGT->levelID <= CITADEL_CITY && !AP_HubNameEntry_Active())\n\t\t\t{\n\t\t\t\tAP_RacerLock_RestoreOnHub();" in frame)
check("the goal credits wait for a real hub", "ap_goal_presentation.creditsPending && !AP_HubNameEntry_Active()" in frame)

savebox = body(read("ap/ap_hub_savebox.c"), "void AP_HubSaveBoxCloseForLoad(")
check("the hub save box close (A4-58, #667) does not treat the backdrop as a hub",
      "!AP_HubNameEntry_Active()" in savebox.split("int a =", 1)[0])
check("Discord shows the backdrop as the garage",
      "if (AP_HubNameEntry_IsBackdropLevel(facts.levelID))\n\t\t\tfacts.levelID = ADVENTURE_GARAGE;" in read("ap/ap_discord.c"))

glue = read("ap/ap_hub_name_entry.c")
for needle, label in [
    ("AP_CharSwap_GarageRacer()", "the glue gates on the seed owning the racer"),
    ("BI_ADVENTUREHUB", "the glue checks the hub files on the disc"),
    ("NativePtrScratch_Capacity()", "the preflight knows the pointer map scratch"),
    ("SubmitName_RestoreName(0);", "the handoff seeds name entry as the garage skip does"),
    ("MainRaceTrack_RequestLoad(ADVENTURE_GARAGE);", "the fallback loads the garage"),
    ("MainRaceTrack_RequestLoad(MAIN_MENU_LEVEL);", "Cancel loads the title"),
    ("HIDE_MODEL", "the menu-mode drivers are hidden"),
    ("cameraMode = 3;", "the camera is a free camera"),
]:
    check(label, needle in glue)

# ---- A4-87: name entry has to be shown, not only asked for ------------------
handoff = glue[glue.find("if (action == AP_HNE_ACT_HANDOFF)"):]
handoff = handoff[:handoff.find("\n\t}\n")]
check("A4-87: the handoff shows name entry and leaves it desired (AP_HNE_OpenMenu)",
      "AP_HNE_OpenMenu(&sdata->ptrActiveMenu, &sdata->ptrDesiredMenu, &data.menuSubmitName);" in handoff)
logic = read("ap/ap_hub_name_entry_logic.h")
openmenu = body(logic, "static inline void AP_HNE_OpenMenu(")
check("A4-87: AP_HNE_OpenMenu sets both the shown and the desired menu",
      "*desiredMenu = menu;" in openmenu and "*activeMenu = menu;" in openmenu)
onframe_glue = body(glue, "void AP_HubNameEntry_OnFrame(")
check("A4-87b: the hub handoff no longer waits for Enter (the engine guard replaced the wait)",
      "HoldHandoff" not in glue and "HoldHandoff" not in logic and "AP_HNE_EnterHeld" not in glue
      and "enterWaitFrames" not in logic
      and "action = AP_HNE_Frame(&s_apHne, (int)gGT->levelID, loadIdle, levelOk, apRacer);" in onframe_glue)
sub = read("game/SubmitName.c")
restore = body(sub, "void SubmitName_RestoreName(")
draw = body(sub, "s16 SubmitName_DrawMenu(")
check("A4-87b: name entry arms the held-input guard where every caller opens it (SubmitName_RestoreName)",
      "AP_NEH_Arm(&nameEntryHeld, (unsigned)sdata->buttonHeldPerPlayer[0], NAME_ENTRY_PAD_KEYS, NikoGetEnterKey()," in restore and "NikoGetEscapeKey()" in restore)
check("A4-87b: SubmitName_DrawMenu filters pad taps, Enter and Escape through the guard before reading them",
      "AP_NEH_Filter(&nameEntryHeld," in draw
      and draw.find("AP_NEH_Filter(") < draw.find("if (kbCurr != kbPrev)")
      and "kbCurr == 41 && !(ignoreKeys & 2)" in draw and "NikoGetEscapeKey()" in draw and "if (enterHeld && !(ignoreKeys & 1))" in draw
      and "NikoGetEnterKey()" not in draw.replace("int enterHeld = NikoGetEnterKey();", ""))
openers = [str(p.relative_to(root)) for p in sorted((root / "game").rglob("*.c")) + sorted((root / "ap").rglob("*.c"))
           if "ptrDesiredMenu = &data.menuSubmitName" in p.read_text(errors="replace")]
unarmed = [f for f in openers
           if read(f).count("ptrDesiredMenu = &data.menuSubmitName") + read(f).count("AP_HNE_OpenMenu(&sdata->ptrActiveMenu, &sdata->ptrDesiredMenu, &data.menuSubmitName)")
           > read(f).count("SubmitName_RestoreName(0)")]
check("A4-87b: every place that asks for name entry also calls SubmitName_RestoreName (so the guard arms): " + ", ".join(openers),
      openers and not unarmed)
hginit = body(glue, "int AP_HubNameEntry_GarageInit(")
check("A4-87: the backdrop's garage init clears the shown menu (why the handoff must show one)",
      "sdata->ptrActiveMenu = NULL;" in hginit)
render = body(read("game/MAIN/MainFrame_RenderFrame.c"), "void MainFrame_RenderFrame(")
m = re.search(r"if \(sdata->ptrActiveMenu != 0\)\s*\{\s*if \(sdata->Loading.stage == LOAD_IDLE\)\s*\{\s*RECTMENU_ProcessState\(\);", render)
check("A4-87 model fact 1: MainFrame_RenderFrame runs RECTMENU_ProcessState only while a menu is shown", m is not None)
proc = body(read("game/RECTMENU.c"), "void RECTMENU_ProcessState()")
promotes = "currMenu = sdata->ptrDesiredMenu;" in proc and "sdata->ptrActiveMenu = currMenu;" in proc
copies = []
for path in sorted((root / "game").rglob("*.c")) + sorted((root / "ap").rglob("*.c")):
    for line in path.read_text(errors="replace").splitlines():
        if re.search(r"ptrActiveMenu\s*=[^=][^;]*ptrDesiredMenu", line):
            copies.append("%s: %s" % (path.relative_to(root), line.strip()))
check("A4-87 model fact 2: only RECTMENU_ProcessState turns the desired menu into the shown one",
      promotes and not copies)
for c in copies:
    print("      other copy: " + c)

newadv = body(glue, "int AP_HubNameEntry_NewAdventureLevel(")
begin = newadv.find("AP_HNE_BeginNewAdventure(")
pick = newadv.find("AP_HNE_PickPath(&s_apHne, s_apHnePaths, AP_HNE_PATHS, level - AP_HNE_FIRST_HUB_LEVEL);")
check("A4-90: New Adventure picks the hub first, then a path of that hub", 0 <= begin < pick)
check("A4-90: the camera runs the picked path of the pool",
      "hp = &s_apHnePaths[s_apHne.path];" in onframe_glue
      and "AP_HNE_CameraAt(hp->stops, hp->count, s_apHne.elapsedMs, eye, look);" in onframe_glue
      and "s_apHneStops" not in glue)
check("A4-90: the camera aims above the landmark so name entry does not cover it",
      "rot[0] = (rot[0] + AP_HNE_AIM_ABOVE) & 0xfff;" in onframe_glue
      and onframe_glue.find("AP_HNE_LookRotation(eye, look, rot);") < onframe_glue.find("AP_HNE_AIM_ABOVE")
      and onframe_glue.find("AP_HNE_AIM_ABOVE") < onframe_glue.find("pb->rot.x = (s16)rot[0];"))
check("A4-90: a hub with no camera path is not usable",
      "AP_HNE_PathsForHub(s_apHnePaths, AP_HNE_PATHS, hub) < 1" in body(glue, "static int AP_HNE_HubUsable("))
stops = read("ap/ap_hub_name_entry_stops.h")
check("A4-90: the pool is the generated data table", "static const struct AP_HNE_Path s_apHnePaths[] = {" in stops
      and "#define AP_HNE_PATHS" in stops)
check("A4-90: no option or config switch for the paths",
      "config" not in glue.lower() and "getenv" not in glue and "slot_data" not in glue)

# ---- A6-3: warp pad and save box markers -------------------------------------
inst_c = read("game/INSTANCE.c")
levinit = body(inst_c, "void INSTANCE_LevInitAll(")
call = levinit.find("AP_HubNameEntry_LevInstances(apLevInstDefBase, numInst);")
check("A6-3: INSTANCE_LevInitAll hands its instances to the backdrop after the loop, in the AP block",
      call > levinit.rfind("levInstDef++;") > 0 and levinit.rfind("#ifdef CTR_AP", 0, call) > levinit.rfind("levInstDef++;")
      and levinit.find("#endif", call) > call)
lev_glue = body(glue, "void AP_HubNameEntry_LevInstances(")
check("A6-3: only on the backdrop, only when its instances got no thread (NO_LEV_INSTANCE)",
      "AP_HNE_IsBackdropLevel(&s_apHne, (int)gGT->levelID)" in lev_glue
      and "(gGT->gameMode2 & NO_LEV_INSTANCE) == 0" in lev_glue)
check("A6-3: the markers are hidden and nothing is born or started for them",
      "inst->flags |= HIDE_MODEL;" in lev_glue and "AP_HNE_HidesLevModel(" in lev_glue
      and "Birth" not in lev_glue and "LInB" not in lev_glue and "PROC_" not in lev_glue)
pieces = read("ap/ap_hub_backdrop_pieces.h")
check("A6-7: static pieces are added only inside the backdrop's existing load gate",
      lev_glue.find("AP_HNE_AddBackdropPiece(gGT, inst)") > lev_glue.find("return;") > lev_glue.find("NO_LEV_INSTANCE"))
check("A6-7: pieces have no gameplay threads, AP gates, reward state, saves or shared model writes",
      'INSTANCE_Birth3D(model, "backdrop-door", NULL)' in pieces
      and 'INSTANCE_Birth3D(model, "backdrop-top", NULL)' in pieces
      and all(word not in pieces for word in ("PROC_", "AP_Gate", "advProgress", "Save(", "headers->")))
check("A6-7: extra pieces share the level's instance-pool lifetime",
      "JitPool_Clear(&gGT->JitPools.instance);" in body(init, "void MainInit_JitPoolsReset("))
pads = read("ap/ap_hub_backdrop_pads.h")
check("A6-7b: pads are born under the backdrop-only load gate",
      lev_glue.find("AP_HNE_AddBackdropPad(gGT, inst)") > lev_glue.find("return;") > lev_glue.find("NO_LEV_INSTANCE"))
check("A6-7b: pointers are forgotten on load and before each instance table",
      "AP_HNE_ResetBackdropPads();" in body(glue, "int AP_HubNameEntry_OnLevelFile(")
      and lev_glue.find("AP_HNE_ResetBackdropPads();") < lev_glue.find("return;"))
check("A6-7b: scenery uses only retail models and no gameplay state or shared RNG",
      all(word not in pads for word in ("AH_WarpPad_ThTick(", "AH_WarpPad_LInB(", "MixRNG_", "AP_Pad", "advProgress", "Save(", "headers[", "PROC_"))
      and 'INSTANCE_Birth3D(gGT->modelPtr[id], name, NULL)' in pads)
enum = read("include/namespace_Instance.h")
logic = read("ap/ap_hub_name_entry_logic.h")
check("A6-3: the hidden model ids are the engine's STATIC_WARPPAD and STATIC_SAVEOBJ",
      "STATIC_WARPPAD = 0x6C," in enum and "STATIC_SAVEOBJ = 0x72," in enum
      and "#define AP_HNE_MODEL_WARPPAD 0x6c" in logic and "#define AP_HNE_MODEL_SAVEOBJ 0x72" in logic)
check("A6-3: retail births still hide the same two markers (what the backdrop copies)",
      "t->inst->flags |= HIDE_MODEL;" in body(read("game/232/AH_WarpPad.c"), "static int AH_WarpPad_BeginBirth(")
      and "savInst->flags |= HIDE_MODEL;" in body(read("game/232/AH_SaveObj.c"), "void AH_SaveObj_LInB("))

unity = read("game/game_unity.h")
check("the glue is a unity member after the save box unit, its header among the AP headers",
      0 <= unity.find('#include "../ap/ap_hub_savebox.c"') < unity.find('#include "../ap/ap_hub_name_entry.c"')
      and '#include "../ap/ap_hub_name_entry.h"' in unity)

print("%s (%d failure%s)" % ("FAILED" if failures else "PASSED", failures, "" if failures == 1 else "s"))
sys.exit(1 if failures else 0)
