#ifndef GAME_UNITY_H
#define GAME_UNITY_H

#include <common.h>
#ifdef CTR_AP_LAP_UPLOAD
#include "../ap/ap_lap_upload.h"
#endif

// Archipelago hook declarations (CTR_AP build only; see ap/ap_hooks.h)
#ifndef CTR_AP
#define AP_PROBE_CALL(id, call) call
#endif
#ifdef CTR_AP
#include "../ap/ap_hooks.h"
#include "../ap/ap_save_room.h"
#include "../ap/ap_perf.h"      // whole-frame stall watchdog, bracketed in MainMain.c
#include "../ap/ap_link.h"      // one-click-connect glue (#334 slice 3)
#include "../ap/ap_update.h"    // signed in-game updater (#301)
#include "../ap/ap_pad_state.h" // tier-2 pad routing is consumed by AH_WarpPad.c
#include "../ap/ap_pad_stage2_line.h" // A4-59 stage 2 line, drawn by AH_WarpPad.c
#include "../ap/ap_hit_policy.h"    // freestanding Hit Character encounter decisions (ticket 06)
#include "../ap/ap_hit_chooser.h"   // freestanding ordinary chooser state machine (ticket 06)
#include "../ap/ap_hit_encounter.h" // Hit Character gather: roster + dispatch (ticket 06)
#include "../ap/ap_roster_swap.h"   // roster swap: guest racers, gauntlet seat, chaos field
#include "../ap/ap_traps.h"    // trap-effect framework (declares the engine hooks)
#include "../ap/ap_democam.h"  // Demo Camera trap: CAM.c skips the L2 zoom toggle while engaged (#454)
#include "../ap/ap_shortcut.h" // Shortcutless mechanism
#include "../ap/ap_surface.h"  // natural-surface comfort items (#14/#15)
#include "../ap/ap_deathlink.h" // DeathLink (issue #6): send/receive semantics
#include "../ap/ap_marker_model.h" // STATIC_AP marker model id + tint strength (#124)
#include "../ap/ap_capability.h" // progressive boost + progressive stats (#12/#13)
#ifdef CTR_AP_RELIC_CALIBRATION
static void AP_CalibrationClock(struct GameTracker *g);
static void AP_CalibrationHit(int value);
static void AP_CalibrationRestore(void);
static void AP_CalibrationRestart(void);
static void AP_CalibrationEnd(int finished, int finalTime);
#endif
#include "../ap/ap_item_aliases.h" // native display aliases (#324); racer short name for AH_WarpPad.c (#362)
#include "../ap/ap_blue_fire.h" // Retro-Fueled Blue Fire palette state (#12)
#include "../ap/ap_charseat.h"   // stored-racer seat state machine (#54/#209)
#include "../ap/ap_charswap.h"   // character phase: hub picker + swap (#54/#209)
#include "../ap/ap_tizi.h"       // Papu's Pyramid mask helper (#223)
#include "../ap/ap_tizi_madness.h" // always a Mask on Tizi Madness (A4-96)
#include "../ap/ap_turbogrant.h" // in-race Turbo hand-out (#224)
#include "../ap/ap_reserve_top_up.h"
#include "../ap/ap_look_logic.h" // character looks table and rules (JL2)
#include "../ap/ap_looks.h"      // character looks at runtime (JL2)
#include "../ap/ap_spoiler_items.h" // reveal items for pad previews and box colours (#459)
#include "../ap/ap_spoiler_items_logic.h"
#include "../ap/ap_useful.h"     // queued one-shot useful grants
#include "../ap/ap_pauserow.h"   // hub pause menu SELECT CHARACTER / TRACKER / TRAVEL row wiring (#238, A3-16)
#include "../ap/ap_tracker.h"    // hub pause menu TRACKER row
#include "../ap/ap_kartsetup.h" // race pause menu KART SETUP row (2026-11-18)
#include "../ap/ap_fasttravel.h" // hub fast travel (A3-16)
#include "../ap/ap_garageskip.h" // adventure-start garage skip session latch (#54/#209)
#include "../ap/ap_hub_name_entry.h" // A4-60c random hub behind adventure name entry
#include "../ap/ap_oxide_cutscene.h" // Oxide Final-Challenge presentation readiness (WO-A4)
#include "../ap/ap_oxide_weapon_schedule.h"
#include "../ap/ap_statbar.h"    // Garage stat bar, shared with the hub picker (#220)
#include "../ap/ap_charstatrow.h" // picker stat rows vs package slots (#54/#209)
#include "../ap/ap_spawn.h"     // additive model loader (#109 / #124 groundwork)
#include "../ap/ap_trial_letters.h"
#include "../ap/ap_author.h"    // in-game box placement author mode (#182)
#include "../ap/ap_boxes.h"     // AP item boxes: spawn, player-break, check (#109)
#include "../ap/ap_navrec.h"    // AI lap recorder, and recorded-lap playback for the bots
#include "../ap/ap_wumpa_residency_logic.h" // freestanding Wumpa animation transition (#222)
#else
// The authoring client without Archipelago: the same authoring modules, driven
// by ap/ap_authoring_host.c instead of the AP layer. Each header is empty
// unless its own option is on.
#include "../ap/ap_authoring_host.h"
#include "../ap/ap_marker_model.h" // CTR_BOX_AUTHORING
#include "../ap/ap_spawn.h"
#include "../ap/ap_author.h"
#if defined(CTR_AI_LAP_RECORDER)
#include "../ap/ap_navrec.h"
#endif
#endif

#include "226/R226.c"
#include "227/R227.c"
#include "228/R228.c"
#include "229/R229.c"
#include "226/226_00_DrawLevelOvr1P.c"
#include "227/227_00_DrawLevelOvr2P.c"
#include "228/228_00_DrawLevelOvr3P.c"
#include "229/229_00_DrawLevelOvr4P.c"
#include "DrawConfetti.c"
#include "DrawSky.c"

#include "RenderBucket/RenderBucket_08_InitDepthGTE.c"
#include "RenderBucket/RenderBucket_QueueExecute.c"
#include "RenderLevel/AnimateWater.c"
#include "RenderLevel/RenderLists.c"
#include "DrawTires.c"
#include "RenderStars.c"
#include "Torch.c"
#include "RenderWeather/RedBeaker_RenderRain.c"
#include "RenderWeather/RenderWeather.c"

#include "CAM.c"

#include "BOTS.c"
#include "CDSYS.c"

#include "COLL.c"

#include "CTR/CTR_Box.c"
#include "CTR/CTR_CycleTex.c"
#include "CTR/CTR_RenderLists.c"
#include "CTR/CTR_Error.c"
#include "CTR/CTR_Visibility.c"
#include "CTR/CTR_Matrix.c"
#include "CTR/CTR_Ghost.c"

#include "DebugFont.c"

#include "DecalFont.c"
#include "DecalFontBox.c"

#include "DecalGlobal.c"

#include "DecalHUD.c"

#include "DecalMP.c"

#include "Display.c"

#include "DotLights.c"

#include "DropRain.c"

#include "ElimBG.c"

#include "FLARE.c"

#include "GAMEPAD.c"

#include "GAMEPROG.c"

#include "GhostReplay.c"

#include "GhostTape.c"

#include "HOWL/HOWL_OtherFX.c"
#include "HOWL/HOWL_AudioLR.c"
#include "HOWL/HOWL_OtherFXRecycle.c"
#include "HOWL/HOWL_LevelAudio.c"
#include "HOWL/HOWL_Engine.c"
#include "HOWL/HOWL_Reverb.c"
#include "HOWL/HOWL_CseqMusic.c"
#include "HOWL/HOWL_Bank.c"
#include "HOWL/HOWL_Load.c"
#include "HOWL/HOWL_CseqOpcode.c"
#include "HOWL/HOWL_SongPool.c"
#include "HOWL/HOWL_Settings.c"
#include "HOWL/HOWL_Channel.c"
#include "HOWL/HOWL_Playback.c"
#include "HOWL/HOWL_Voiceline.c"
#include "HOWL/HOWL_AudioState.c"
#include "HOWL/HOWL_Music.c"
#include "HOWL/HOWL_Garage.c"

#include "INSTANCE.c"

#include "LHMatrix.c"

#include "JitPool.c"

#include "LevInstDef.c"

#include "LibraryOfModels.c"

#include "LinkedCollide.c"

#include "LIST.c"

#include "LOAD/LOAD_Callbacks.c"
#include "LOAD/LOAD_ModelPtrs.c"
#include "LOAD/LOAD_File.c"
#include "LOAD/LOAD_Howl.c"
#include "LOAD/LOAD_Assets.c"
#include "LOAD/LOAD_Queue.c"
#include "LOAD/LOAD_Hub.c"
#include "LOAD/LOAD_Overlays.c"
#include "LOAD/LOAD_TenStages.c"
#include "LOAD/LOAD_Level.c"
#include "LOAD/LOAD_IsOpen.c"

#include "MAIN/MainInit.c"
#include "MAIN/MainKillGame.c"
#include "MAIN/MainLoadVLC.c"
#include "MAIN/MainMain.c"
#include "MAIN/MainDB.c"
#include "MAIN/MainDrawCb.c"

#include "MAIN/MainFrame.c"
#include "MAIN/MainFrame_RenderFrame.c"

#include "MAIN/MainFreeze.c"

#include "MAIN/MainGameStart.c"
#include "MAIN/MainGameEnd.c"
#include "MAIN/MainStats.c"

#include "MAIN/MainRaceTrack.c"

#include "MATH/MATH_0_Sin.c"
#include "MATH/MATH_1_Cos.c"
#include "MATH/TRIG_AngleSinCos.c"
#include "MATH/MATH_2_FastSqrt.c"
#include "MATH/MATH_3_HitboxMatrix.c"
#include "MATH/MATH_7_MatrixStubs.c"
#include "MATH/MATH_MatrixRotate.c"
#include "MATH/MATH_6_MatrixMul.c"

#include "MEMCARD/MEMCARD_Icon.c"
#include "MEMCARD/MEMCARD_Checksum.c"
#include "MEMCARD/MEMCARD_String.c"
#include "MEMCARD/MEMCARD_Card.c"
#include "MEMCARD/MEMCARD_Events.c"
#include "MEMCARD/MEMCARD_FileIO.c"

// NOTE(aalhendi): Retail card operations use PSX card/event/file APIs. Native
// provides the same game-facing MEMCARD_* API from platform/native_memcard_adapter.c.
#if !defined(CTR_NATIVE)
#include "MEMCARD/MEMCARD_RetailCard.c"
#include "MEMCARD/MEMCARD_RetailEvents.c"
#include "MEMCARD/MEMCARD_RetailTransfer.c"
#endif

#include "MEMPACK.c"

#include "MixRNG/PSX_BIOS_Rand.c"
#include "MixRNG/RngDeadCoed.c"
#include "MixRNG/MixRNG.c"

#include "Particle.c"

#include "PickupBots.c"

#include "PROC.c"

#include "PushBuffer.c"

#include "QueueLoadTrack.c"

#include "Podium.c"

#include "RaceFlag.c"

#include "RECTMENU.c"

#include "RaceConfig.c"

#include "RefreshCard.c"

#include "SelectProfile.c"

#include "TakeCupProgress.c"

#include "SubmitName.c"

#include "Timer.c"

#include "prim.c"
#include "math.c"
#include "MATH/MATH_4_VectorLength.c"
#include "MATH/MATH_5_VectorNormalize.c"
#include "UI/UI_Reward.c"
#include "UI/UI_Convert.c"
#include "UI/UI_Instance.c"
#include "UI/UI_Map.c"
#include "UI/UI_Icon.c"
#include "UI/UI_Lerp2D.c"
#include "UI/UI_Clock.c"
#include "UI/UI_RaceHud.c"
#include "UI/UI_Weapon.c"
#include "UI/UI_DrawNum.c"
#include "UI/UI_Speedometer.c"
#include "UI/UI_Meter.c"
#include "UI/UI_Rank.c"
#include "UI/UI_RenderFrame.c"
#include "UI/UI_VsQuip.c"
#include "UI/UI_TrackName.c"
#include "UI/UI_RaceFlow.c"
#include "UI/UI_CupStandings.c"

#include "Vehicle/VehBirth.c"
#include "Vehicle/VehCalc.c"
#include "Vehicle/VehAfterColl.c"
#include "Vehicle/VehEmitter.c"
#include "Vehicle/VehFire.c"
#include "Vehicle/VehFrame.c"
#include "Vehicle/VehLap.c"
#include "Vehicle/VehPhysCrash.c"

#include "Vehicle/VehPhysForce.c"
#include "Vehicle/VehGroundShadow.c"
#include "Vehicle/VehPhysGeneral.c"
#include "Vehicle/VehPhysJoystick.c"
#include "Vehicle/VehGroundSkids.c"

#include "Vehicle/VehPhysProc.c"

#include "Vehicle/VehPickupItem.c"
#include "Vehicle/VehPickState.c"

#include "Vehicle/VehStuckProc.c"

#include "Vehicle/VehTurbo.c"
#include "Vehicle/VehTalkMask.c"

#include "Vector.c"

#include "221.c"
#include "222.c"
#include "223.c"
#include "224.c"
#include "225.c"

#include "221_225_EndEvent.c"

#include "PlayLevel.c"

#include "230/R230.c"
#include "230/D230.c"
#include "230/MM_Battle.c"
#include "230/MM_MenuFlow.c"
#include "230/MM_ConfigMenu.c"
#include "230/MM_Title.c"
#include "230/MM_CheatCodes.c"
#include "230/MM_Characters.c"
#include "230/MM_TrackSelect.c"
#include "230/MM_CupSelect.c"
#include "230/MM_HighScore.c"
#include "230/MM_Scrapbook.c"
#include "230/MM_Video.c"

#include "231/R231.c"
#include "231/D231.c"
#include "231/RB_Instance.c"
#include "231/RB_Player.c"
#include "231/RB_MinePool.c"
#include "231/RB_Hazard.c"
#include "231/RB_Potion.c"
#include "231/RB_GenericMine.c"
#include "231/RB_TNT.c"
#include "231/RB_Explosion.c"
#include "231/RB_MovingExplosive.c"
#include "231/RB_Warpball.c"
#include "231/RB_MaskShieldCloud.c"
#include "231/RB_Blowup.c"
#include "231/RB_Burst.c"
#include "231/RB_Tracker.c"
#include "231/RB_Baron.c"
#include "231/RB_Blade.c"
#include "231/RB_Bubbles.c"
#include "231/RB_Crate.c"
#include "231/RB_Crystal.c"
#include "231/RB_Default.c"
#include "231/RB_CtrLetter.c"
#include "231/RB_Banner.c"
#include "231/RB_Armadillo.c"
#include "231/RB_Fireball.c"
#include "231/RB_FlameJet.c"
#include "231/RB_Follower.c"
#include "231/RB_Fruit.c"
#include "231/RB_Minecart.c"
#include "231/RB_Orca.c"
#include "231/RB_Plant.c"
#include "231/RB_Seal.c"
#include "231/RB_Snowball.c"
#include "231/RB_Spider.c"
#include "231/RB_StartText.c"
#include "231/RB_Teeth.c"
#include "231/RB_Turtle.c"

#include "232/R232.c"
#include "232/D232.c"

#include "232/AH_WarpPad.c"
#include "232/AH_Garage.c"
#include "232/AH_SaveObj.c"
#include "232/AH_Door.c"
#include "232/AH_Map.c"
#include "232/AH_Pause.c"
#include "232/AH_HintMenu.c"
#include "232/AH_MaskHint.c"
#include "232/AH_Sign.c"

#include "233/CS_Instance.c"
#include "233/CS_ScriptCmd.c"
#include "233/CS_Podium.c"
#include "233/CS_Thread.c"
#include "233/CS_LoadBoss.c"
#include "233/CS_Camera.c"
#include "233/CS_BoxScene.c"
#include "233/CS_Cutscene.c"
#include "233/CS_Credits.c"
#include "233/CS_Garage.c"
#include "233/R233.c"
#include "233/D233.c"

// Archipelago module definition (CTR_AP build only)
#ifdef CTR_AP
#include "../ap/ap_hooks.c"
#include "../ap/ap_hooks_reward_display.c"
#include "../ap/ap_hooks_pads.c"
#include "../ap/ap_hooks_goal.c"
#include "../ap/ap_hooks_ceremony.c"
#include "../ap/ap_hooks_feed.c"
#include "../ap/ap_hooks_location_events.c"
#include "../ap/ap_hooks_received.c"
#include "../ap/ap_hooks_gates.c"
#include "../ap/ap_hooks_apply_items.c"
#include "../ap/ap_hooks_custom_content.c"
#include "../ap/ap_hooks_seed_content.c" // #133 PR 7 Current Seed
#include "../ap/ap_hooks_net.c"
#include "../ap/ap_hooks_race.c"
#include "../ap/ap_hooks_itemsanity.c"
#include "../ap/ap_hooks_race_checks.c"
#include "../ap/ap_hooks_frame.c"
#include "../ap/ap_hooks_cup_sweeps.c"
#include "../ap/ap_hooks_content_cups.c" // #133 PR 5 content-plan cups
#include "../ap/ap_hooks_laps.c" // #344 lap completion checks
#include "../ap/ap_hooks_sanity.c"
#include "../ap/ap_podium_skip.c"  // #285 podium-skip runtime (host-linkable)
#include "../ap/ap_oxide_scene.c"  // #377 once-per-seed Oxide scene decision (host-linkable)
#include "../ap/ap_boss_door_scene.c" // #377 once-per-hub boss-door scene decision (host-linkable)
#include "../ap/ap_hit_encounter.c" // ticket 06 gather: eligibility + roster + dispatch
#include "../ap/ap_hit_bots.c"      // ticket 06 BOTS-side gather (host-linkable)
#include "../ap/ap_perf.c"
#include "../ap/ap_discord.c"      // #366 Discord Rich Presence glue (I/O lives in ap_net)
#include "../ap/ap_crash.c"
#include "../ap/ap_verify.c"
#include "../ap/ap_traps.c"
#include "../ap/ap_democam.c"
#include "../ap/ap_shortcut.c"
#include "../ap/ap_surface.c"
#include "../ap/ap_wumpa.c"
#include "../ap/ap_wumpa_shop_ui.c" // #249 shop page (after ap_hooks_feed.c and ap_wumpa.c)
#include "../ap/ap_deathlink.c"
#include "../ap/ap_win_logic.c" // #449 race-loss DeathLink stakes (after ap_hooks.c: reads its statics)
#include "../ap/ap_marker_model.c"
#include "../ap/ap_box_model.c"
#include "../ap/ap_box_texture.c"
#include "../ap/ap_retail_asset.c"
#include "../ap/ap_retail_crystal.c"
#include "../ap/ap_retail_wumpa.c"
#include "../ap/ap_capability.c"
#include "../ap/ap_blue_fire.c"
#include "../ap/ap_charseat.c"
#include "../ap/ap_charswap.c"
#include "../ap/ap_kartsetup.c" // in-race Kart Setup page (after the picker it reuses)
#include "../ap/ap_tizi.c"
#include "../ap/ap_tizi_madness.c"
#include "../ap/ap_turbogrant.c"
#include "../ap/ap_reserve_top_up.c"
#include "../ap/ap_looks.c"
#include "../ap/ap_spoiler_items.c"
#include "../ap/ap_useful.c"
#include "../ap/ap_statbar.c"
#include "../ap/ap_spawn.c"
#include "../ap/ap_trial_letters.c"
#include "../ap/ap_arcade_crystals.c"
#include "../ap/ap_track_fill.c"
#include "../ap/ap_relic_runtime.c"
#ifdef CTR_AP_RELIC_CALIBRATION
#include "../ap/ap_relic_calibration.h"
#endif
#include "../ap/ap_author.c"
#include "../ap/ap_boxes.c"
#include "../ap/ap_navrec.c"
#include "../ap/ap_tracker.c"
#include "../ap/ap_tracker_launch.c" // #375 tracker pad start
#include "../ap/ap_fasttravel.c"     // A3-16 hub fast travel (after the tracker: refuses while a start is pending)
#include "../ap/ap_hub_savebox.c"    // A4-58 hub save box closes on a load (after travel, tracker and shop page)
#include "../ap/ap_hub_name_entry.c" // A4-60c random hub behind adventure name entry (after the save box)
#include "../ap/ap_link.c"     // one-click-connect glue (#334 slice 3)
#include "../ap/ap_update.c"   // signed in-game updater (#301)
#else
// The authoring client without Archipelago (see the header block above). Each
// unit compiles to nothing unless its own option is on.
#include "../ap/ap_marker_model.c"  // CTR_BOX_AUTHORING: AP-logo fallback marker
#include "../ap/ap_box_measure.c"   // CTR_BOX_AUTHORING: crate mesh measurement
#include "../ap/ap_box_spawn_pos.c" // CTR_BOX_AUTHORING: marker spawn height
#include "../ap/ap_spawn.c"         // CTR_BOX_AUTHORING: additive model loader
#include "../ap/ap_author.c"        // CTR_BOX_AUTHORING: Box Author Mode
#include "../ap/ap_navrec.c"        // CTR_AI_LAP_RECORDER: AI lap recorder
#include "../ap/ap_authoring_host.c"
#endif

#endif
