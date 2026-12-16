#include <platform.h>

#include <macros.h>

#include "platform/native_audio.h"
#include "platform/native_glad.h"
#include "platform/native_gpu.h"
#include "platform/native_input.h"
#include "platform/native_log.h"
#include "platform/native_perf.h"
#include "platform/native_renderer.h"
#include "platform/native_config.h"
#include "platform/native_replay_scheduler.h"
#include "platform/native_savestate.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#ifdef CTR_XDELTA_IMPORT
#include <platform/native_xdelta_pick.h>
#endif
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

SDL_Window *g_window = NULL;
int g_dbg_polygonSelected = 0;

extern int g_cfg_bilinearFiltering;
extern int g_dbg_emulatorPaused;
extern int g_dbg_texturelessMode;
extern int g_dbg_wireframeMode;
extern int g_windowHeight;
extern int g_windowWidth;

#define HOST_ALT_LEFT  (1 << 0)
#define HOST_ALT_RIGHT (1 << 1)
global_variable int s_hostAltKeyState = 0;
global_variable int s_platformInitialized = 0;
global_variable int s_platformBeginScene = 0;
global_variable int s_pinnedVramDisplayFrames = 0;
global_variable int s_pinnedVramDisplayCustomRect = 0;
global_variable int s_pinnedVramDisplayX = 0;
global_variable int s_pinnedVramDisplayY = 0;
global_variable int s_pinnedVramDisplayW = 0;
global_variable int s_pinnedVramDisplayH = 0;
// Whether the game window currently has input focus, for the "mute when
// unfocused" option (g_config.muteWhenUnfocused). -1 = not read from SDL yet;
// NativeFocusMute_GainPure treats that as focused, so a start-up frame before
// the window exists can never silence the game. It is seeded once from the
// window's SDL_WINDOW_INPUT_FOCUS flag -- covering a window that starts
// unfocused, e.g. launched behind another client -- and kept up to date by the
// SDL focus events in Platform_PollHostEvents.
global_variable int s_windowFocused = -1;
global_variable int s_fullscreenRequested = -1;

#define NATIVE_FPS_REPORT_FRAME_WINDOW 2000
global_variable int s_fpsFrameCount = 0;
global_variable u64 s_fpsLastCounter = 0;

internal void Platform_CalcFPS(void)
{
#if defined(CTR_INTERNAL)
	const u64 freq = SDL_GetPerformanceFrequency();
	const u64 now = SDL_GetPerformanceCounter();

	if (freq == 0)
	{
		return;
	}

	if (s_fpsLastCounter == 0)
	{
		s_fpsLastCounter = now;
		s_fpsFrameCount = 0;
		return;
	}

	s_fpsFrameCount++;
	if (s_fpsFrameCount < NATIVE_FPS_REPORT_FRAME_WINDOW)
	{
		return;
	}

	if (now > s_fpsLastCounter)
	{
		const f64 elapsedSeconds = (f64)(now - s_fpsLastCounter) / (f64)freq;
		const f64 fps = (f64)s_fpsFrameCount / elapsedSeconds;

		Platform_Log("[CTR Native] FPS: %.2f (last %d frames)\n", fps, s_fpsFrameCount);
	}

	s_fpsFrameCount = 0;
	s_fpsLastCounter = now;
#endif
}

internal void Platform_GetWindowName(const char *appName, char *buffer, size_t bufferSize)
{
#if defined(CTR_AP_AUTHORING)
	// The separate box authoring download must never pass for a player client.
	snprintf(buffer, bufferSize, "%s | BOX AUTHORING BUILD (no Archipelago)", appName);
#elif defined(CTR_AUTHORING_CLIENT)
	snprintf(buffer, bufferSize, "%s | AUTHORING CLIENT (no Archipelago)", appName);
#elif defined(CTR_INTERNAL) && !defined(CTR_RELEASE_BUILD)
	// Dev marker for local builds. CI release builds define CTR_RELEASE_BUILD
	// and show the plain title; package-client.py fails a release binary that
	// still contains this string.
	snprintf(buffer, bufferSize, "%s | Internal", appName);
#else
	snprintf(buffer, bufferSize, "%s", appName);
#endif
}

internal void Platform_UpdateCursorVisibility(void)
{
	if (g_window == NULL)
	{
		return;
	}

	if ((SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0)
	{
		SDL_HideCursor();
	}
	else
	{
		SDL_ShowCursor();
	}
}

internal void Platform_HandleFullscreenToggle(void)
{
	bool fullscreen = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0;

	// Capture BEFORE the switch: entering fullscreen, this is the last moment the
	// windowed rect is readable; leaving fullscreen, it is a no-op and the rect
	// remembered from before stays. Capturing after the switch would skip the
	// first case and could read a transitional size in the second.
	NativeRenderer_CaptureWindowGeometry();
	g_config.fullscreen = NativeConfig_FullscreenToggledFromWindow(fullscreen);
	SDL_SetWindowFullscreen(g_window, g_config.fullscreen);
	s_fullscreenRequested = g_config.fullscreen ? 1 : 0;
	Platform_UpdateCursorVisibility();
	NativeRenderer_ResetDevice();
	NativeConfig_Save();
}

// Clean-exit path for SDL_EVENT_QUIT / SDL_EVENT_WINDOW_CLOSE_REQUESTED:
// capture the window's current geometry (issue: remember window position/size
// between sessions) and flush config.ini before the process ends, exactly
// like every other point that already saves it (Platform_HandleFullscreenToggle,
// the options menu, the connection fields). Falling straight through to exit(0)
// as before would drop a resize/move that never revisited the menu.
internal void Platform_ExitClean(void)
{
	NativeRenderer_CaptureWindowGeometry();
	NativeConfig_Save();
#ifdef CTR_AP
	AP_Solo_Shutdown(); // #89: let a solo server save and exit
#if defined(CTR_CUSTOM_TRACKS) && defined(CTR_CUSTOM_PACKAGES)
	AP_ContentShutdownPreflight();
#endif
#endif
	exit(0);
}

internal void Platform_UpdateHostAltKeyState(const s32 key, const s8 down)
{
	s32 altKeyBit = 0;

	if (key == SDL_SCANCODE_LALT)
	{
		altKeyBit = HOST_ALT_LEFT;
	}
	else if (key == SDL_SCANCODE_RALT)
	{
		altKeyBit = HOST_ALT_RIGHT;
	}

	if (altKeyBit == 0)
	{
		return;
	}

	if (down != 0)
	{
		s_hostAltKeyState |= altKeyBit;
	}
	else
	{
		s_hostAltKeyState &= ~altKeyBit;
	}
}

#if defined(CTR_INTERNAL)
internal void Platform_TakeScreenshot(void)
{
	u8 *pixels = (u8 *)malloc(g_windowWidth * g_windowHeight * 4);

	glReadPixels(0, 0, g_windowWidth, g_windowHeight, GL_BGRA, GL_UNSIGNED_BYTE, pixels);

	SDL_Surface *surface = SDL_CreateSurfaceFrom(g_windowWidth, g_windowHeight, SDL_PIXELFORMAT_BGRA8888, pixels, g_windowWidth * 4);

	SDL_SaveBMP(surface, "SCREENSHOT.BMP");
	SDL_DestroySurface(surface);

	free(pixels);
}
#endif

internal void Platform_HandleKey(int key, char down)
{
	if (down == 0)
	{
		SubmitName_UseKeyboard(0);
	}
	else
	{
		SubmitName_UseKeyboard(key);
	}

#ifdef CTR_INTERNAL
	if (!down)
	{
		switch (key)
		{
		case SDL_SCANCODE_F1:
			g_dbg_wireframeMode ^= 1;
			Platform_LogWarn("[CTR Native] wireframe mode: %d\n", g_dbg_wireframeMode);
			break;

		case SDL_SCANCODE_F2:
			g_dbg_texturelessMode ^= 1;
			Platform_LogWarn("[CTR Native] textureless mode: %d\n", g_dbg_texturelessMode);
			break;
		case SDL_SCANCODE_UP:
		case SDL_SCANCODE_DOWN:
			if (g_dbg_emulatorPaused)
			{
				g_dbg_polygonSelected += (key == SDL_SCANCODE_UP) ? 3 : -3;
			}
			break;
		case SDL_SCANCODE_F9:
			if (NativeReplayScheduler_RequestStart() != 0)
			{
				break;
			}
			break;
		case SDL_SCANCODE_F10:
			NativeReplayScheduler_RequestStop();
			break;
		case SDL_SCANCODE_F7:
			Platform_LogWarn("[CTR Native] saving VRAM.TGA\n");
			NativeRenderer_SaveVRAM("VRAM.TGA", 0, 0, VRAM_WIDTH, VRAM_HEIGHT, 1);
			break;
		case SDL_SCANCODE_F12:
			Platform_LogWarn("[CTR Native] Saving screenshot...\n");
			Platform_TakeScreenshot();
			break;
		case SDL_SCANCODE_F3:
			// Debug toggle for the same option the menu edits; the per-frame
			// sync in Platform_BeginFrame pushes it into the renderer.
			g_config.textureFiltering = !g_config.textureFiltering;
			Platform_LogWarn("[CTR Native] filtering mode: %d\n", g_config.textureFiltering ? 1 : 0);
			break;
		case SDL_SCANCODE_F5:
			NativeSaveState_RequestSave();
			break;
		case SDL_SCANCODE_F8:
			NativeSaveState_RequestLoad();
			break;
		}
	}
#endif
}

void Platform_Init(const char *title, int width, int height)
{
	char windowName[128];

	Platform_LogInit(title);
	Platform_GetWindowName(title, windowName, sizeof(windowName));

	Platform_Log("[CTR Native] Initialising platform\n");

	if (SDL_Init(SDL_INIT_VIDEO) == 0)
	{
		Platform_LogError("[CTR Native] Failed to initialise SDL\n");
		Platform_LogShutdown();
		// Platform_Init is void, so a return here would let the caller run on
		// into the frame loop and dereference the never-created window/renderer.
		// Exit nonzero after the error instead of falling through to a crash.
		exit(EXIT_FAILURE);
	}

	s_platformInitialized = 1;

	// Apply the persisted texture-filtering choice before the renderer builds
	// its shaders and first textures; the per-frame sync in Platform_BeginFrame
	// keeps later menu/F3 edits live.
	g_cfg_bilinearFiltering = g_config.textureFiltering ? 1 : 0;

	if (!NativeRenderer_InitialiseRender(windowName, width, height, g_config.fullscreen))
	{
		Platform_LogError("[CTR Native] Failed to initialise window\n");
		Platform_Shutdown();
		exit(EXIT_FAILURE);
	}

	if (!NativeRenderer_InitialisePSX())
	{
		Platform_LogError("[CTR Native] Failed to initialise PSX renderer state\n");
		Platform_Shutdown();
		exit(EXIT_FAILURE);
	}

	atexit(Platform_Shutdown);
	Platform_UpdateCursorVisibility();
	Platform_InputInit();
}

// Unrecoverable mid-load failure: leave a log line, a visible diagnostic, then
// tear down cleanly and exit nonzero. Platform_Shutdown is idempotent and also
// registered with atexit, so the later automatic call is a no-op.
void Platform_Fatal(const char *title, const char *message)
{
	Platform_LogError("[CTR Native] FATAL: %s\n", message ? message : "(no message)");
	Platform_LogFlush();
	SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR,
	                         title ? title : "CTR Native",
	                         message ? message : "", NULL);
	Platform_Shutdown();
	exit(EXIT_FAILURE);
}

void Platform_Shutdown(void)
{
	if (s_platformInitialized == 0)
	{
		return;
	}

	s_platformInitialized = 0;
#ifdef CTR_AP
	AP_ShutdownFiles(); // last queued ap-state.json snapshot reaches the disk
	AP_Discord_Shutdown(); // clear the Discord activity (no-op if never enabled)
#endif
#if defined(CTR_INTERNAL)
	NativeRenderer_FinishGpuMeasurements();
	NativePerf_Shutdown();
	NativeReplayScheduler_Shutdown();
#endif
	Platform_InputShutdown();
	NativeAudio_Shutdown();
	NativeRenderer_Shutdown();

	if (g_window != NULL)
	{
		SDL_DestroyWindow(g_window);
		g_window = NULL;
	}

	SDL_Quit();

	Platform_LogShutdown();
}

void Platform_BeginFrame(void)
{
	// Texture filtering follows the persisted option (menu row or the F3 debug
	// toggle); the GTE shaders read the renderer flag per draw, so this sync is
	// all a live edit needs.
	g_cfg_bilinearFiltering = g_config.textureFiltering ? 1 : 0;

	// Sync g_config.fullscreen with actual window state (ported from
	// thecodingbob/ctr-native, branch fullscreen-option). The option can be set
	// in the options menu or toggled with F11 / Alt+Enter; this keeps the
	// config value and the real SDL window state agreeing every frame, and
	// re-lays the presentation viewport out when the window size changes.
	bool isFullscreen = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0;
	if (NativeConfig_FullscreenNeedsReapply(g_config.fullscreen, isFullscreen, s_fullscreenRequested))
	{
		SDL_SetWindowFullscreen(g_window, g_config.fullscreen);
		s_fullscreenRequested = g_config.fullscreen ? 1 : 0;
		Platform_UpdateCursorVisibility();
		NativeRenderer_ResetDevice();
	}
}

int Platform_BeginScene(void)
{
	if (s_platformBeginScene)
	{
		return 0;
	}

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_PLATFORM_BEGIN_SCENE);
	// NOTE(aalhendi): CTR already throttles through the retail VSync/draw-sync
	// path. Do not add a second SDL swap wait; some GL drivers charge that wait
	// to the next frame's first clear instead of SDL_GL_SwapWindow.
	//
	// That is why the VSync option (g_config.vsync) defaults to Off, which
	// requests interval 0 on state changes and periodically. On and Adaptive
	// are opt-in: the game clock never follows the display, so a display rate
	// close to but not equal to the game's frame rate can show as a periodic
	// hitch, and a display slower than the game clock would slow the game.
	NativeRenderer_UpdateSwapIntervalState(g_config.vsync);

	// "Mute When Unfocused" (issue 348): read the live option and the live
	// focus state every frame and let the audio layer decide whether the SDL
	// output gain has to change. Doing it here rather than only from the focus
	// events is what makes toggling the option take effect immediately, in
	// either direction, without waiting for the next alt-tab.
	if ((s_windowFocused < 0) && (g_window != NULL))
	{
		s_windowFocused = ((SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS) != 0) ? 1 : 0;
	}
	NativeAudio_UpdateFocusMuteState(g_config.muteWhenUnfocused ? 1 : 0, s_windowFocused);

	NativeRenderer_BeginScene();

	if (activeDrawEnv.isbg)
	{
		const RECT16 clipenv = activeDrawEnv.clip;
		const u8 r = activeDrawEnv.r0;
		const u8 g = activeDrawEnv.g0;
		const u8 b = activeDrawEnv.b0;

		NativeRenderer_Clear(clipenv.x, clipenv.y, clipenv.w, clipenv.h, r, g, b);
	}

	s_platformBeginScene = 1;

#ifdef CTR_AP
	AP_FrameWatchLogFlushBegin(); // a synchronous fflush on the render thread
#endif
	Platform_LogFlush();
#ifdef CTR_AP
	AP_FrameWatchLogFlushEnd();
#endif

	NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_BEGIN_SCENE);
	return 1;
}

void Platform_EndScene(void)
{
	if (!s_platformBeginScene)
	{
		return;
	}

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_PLATFORM_END_SCENE);
	s_platformBeginScene = 0;

	NativeRenderer_EndScene();

	if (s_pinnedVramDisplayFrames > 0)
	{
		if (s_pinnedVramDisplayCustomRect)
		{
			NativeRenderer_PresentVRAMRect(s_pinnedVramDisplayX, s_pinnedVramDisplayY, s_pinnedVramDisplayW, s_pinnedVramDisplayH);
		}
		else
		{
			NativeRenderer_PresentVRAMDisplay();
		}
		NativeRenderer_EndGpuFrame();
		NativeRenderer_SwapWindow();
		s_pinnedVramDisplayFrames--;
		if (s_pinnedVramDisplayFrames <= 0)
		{
			s_pinnedVramDisplayCustomRect = 0;
		}
		NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_END_SCENE);
		return;
	}

	// NOTE(aalhendi): Keep the displayed VRAM region current for screen-copy
	// effects without forcing a CPU readback.
	NativeRenderer_StoreFrameBuffer(activeDispEnv.disp.x, activeDispEnv.disp.y, activeDispEnv.disp.w, activeDispEnv.disp.h);
	if (NativeRenderer_UsesDirectPresent())
	{
		// Render-scale modes other than Original: the PSX-sized VRAM copy above
		// keeps every feedback effect fed, but the presented image comes
		// straight from the scaled main target instead of the 15-bit VRAM
		// roundtrip. The pinned VRAM-display paths earlier in this function
		// deliberately keep presenting VRAM: their content exists only there.
		NativeRenderer_PresentMainRenderTarget();
	}
	else
	{
		NativeRenderer_PresentVRAMRect(activeDispEnv.disp.x, activeDispEnv.disp.y, activeDispEnv.disp.w, activeDispEnv.disp.h);
	}
#ifdef CTR_AP
	if (AP_TrackerOpen())
	{
		AP_PerfSectionBegin(AP_PERF_SEC_OVERLAY);
		AP_TrackerPresent();
		AP_PerfSectionEnd(AP_PERF_SEC_OVERLAY);
	}
#endif
	NativeRenderer_EndGpuFrame();
	NativeRenderer_SwapWindow();
	NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_END_SCENE);
}

// NOTE(aalhendi): Frame timing is handled by VSync() in the platform layer,
// matching PS1 hardware behavior. Platform_EndFrame only does buffer swap + FPS.
void Platform_EndFrame(void)
{
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_PLATFORM_END_FRAME);
	Platform_EndScene();
	Platform_CalcFPS();
	NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_END_FRAME);
}

void Platform_PresentVRAMDisplay(void)
{
	Platform_PinVRAMDisplayFrames(1);
	Platform_BeginScene();
	Platform_EndFrame();
}

void Platform_PinVRAMDisplayFrames(int frameCount)
{
	if (frameCount > s_pinnedVramDisplayFrames)
	{
		s_pinnedVramDisplayFrames = frameCount;
		s_pinnedVramDisplayCustomRect = 0;
	}
}

void Platform_PinVRAMDisplayRect(int x, int y, int w, int h, int frameCount)
{
	if ((frameCount <= 0) || (w <= 0) || (h <= 0))
	{
		return;
	}

	s_pinnedVramDisplayX = x;
	s_pinnedVramDisplayY = y;
	s_pinnedVramDisplayW = w;
	s_pinnedVramDisplayH = h;
	s_pinnedVramDisplayFrames = frameCount;
	s_pinnedVramDisplayCustomRect = 1;
}

// ---- In-game text entry (native connection manager) ---------------------
// While a NativeText session is active, host keyboard input is captured into the
// caller's buffer instead of reaching the game: SDL_EVENT_TEXT_INPUT inserts
// printable ASCII at the cursor, Left/Right/Home/End move it, Backspace deletes
// before it, Delete deletes under it, Enter commits, Escape cancels, and Ctrl+V
// pastes the host clipboard at the cursor. The keys are consumed in
// Platform_PollHostEvents so gameplay / menu input is suppressed while typing.
// The cursor is a byte offset on a codepoint boundary; the editing rules are
// pure and shared with the host harness through native_text_edit_logic.h.
// Length is tracked here to avoid a <string.h> dependency in this file.
#include "platform/native_text_edit_logic.h"
global_variable char *s_textBuf = NULL;
global_variable int s_textCap = 0;
global_variable int s_textLen = 0;
global_variable int s_textCursor = 0;
global_variable int s_textCursorNav = 0; // the hosting menu draws the cursor, so arrows may move it
global_variable int s_textActive = 0;
global_variable int s_textResult = 0; // 0 none, 1 commit (Enter), 2 cancel (Escape)

// Hand SDL the window-space rectangle of the row being edited. SDL passes it on
// to the platform's on-screen keyboard: the Steam Deck backend puts it straight
// into the steam://open/keyboard deeplink, and the floating keyboard uses it to
// avoid covering the field. Without it the rectangle stays all zeroes and the
// keyboard is placed against the window origin, on top of the menu.
internal void Platform_SetTextInputArea(int fieldX, int fieldY, int fieldW, int fieldH)
{
	SDL_Rect area;

	if (NativeRenderer_DisplayRectToWindow(fieldX, fieldY, fieldW, fieldH, &area.x, &area.y, &area.w, &area.h) == 0)
	{
		Platform_LogWarn("*Text input: no display geometry, leaving the input area unset\n");
		return;
	}

	SDL_SetTextInputArea(g_window, &area, 0);

	// Logged because it is the only way to tell, from a support bundle, whether a
	// missing on-screen keyboard means the host never offered one or means it was
	// raised somewhere unhelpful.
	Platform_Log("*Text input: area %d,%d %dx%d (drawable %dx%d, screen keyboard support: %d)\n",
		area.x, area.y, area.w, area.h, g_windowWidth, g_windowHeight, NativeText_ScreenKeyboardAvailable());
}

void NativeText_Begin(char *buf, int cap, int fieldX, int fieldY, int fieldW, int fieldH, int password)
{
	s_textBuf = buf;
	s_textCap = cap;
	s_textLen = 0;
	while ((buf != NULL) && (s_textLen < cap - 1) && (buf[s_textLen] != '\0'))
	{
		s_textLen++;
	}
	// The cursor opens at the end, where the old append-only path typed.
	s_textCursor = s_textLen;
	s_textCursorNav = 0;
	s_textActive = 1;
	s_textResult = 0;
	if (g_window != NULL)
	{
		// Order matters: the input area has to be set before text input starts,
		// because starting it is what raises the on-screen keyboard.
		Platform_SetTextInputArea(fieldX, fieldY, fieldW, fieldH);

		SDL_PropertiesID props = SDL_CreateProperties();

		if (props != 0)
		{
			// Every connection field is a single line of literal text: no
			// autocorrect and no auto-capitalisation, or a slot name gets
			// "helpfully" rewritten. Single-line also makes the Steam keyboard
			// dismiss on Enter instead of waiting for an explicit close.
			SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_TYPE_NUMBER,
				(password != 0) ? SDL_TEXTINPUT_TYPE_TEXT_PASSWORD_HIDDEN : SDL_TEXTINPUT_TYPE_TEXT);
			SDL_SetNumberProperty(props, SDL_PROP_TEXTINPUT_CAPITALIZATION_NUMBER, SDL_CAPITALIZE_NONE);
			SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_AUTOCORRECT_BOOLEAN, false);
			SDL_SetBooleanProperty(props, SDL_PROP_TEXTINPUT_MULTILINE_BOOLEAN, false);
			SDL_StartTextInputWithProperties(g_window, props);
			SDL_DestroyProperties(props);
		}
		else
		{
			SDL_StartTextInput(g_window);
		}
	}
}

void NativeText_End(void)
{
	if ((s_textActive != 0) && (g_window != NULL))
	{
		SDL_StopTextInput(g_window);
	}
	s_textBuf = NULL;
	s_textCap = 0;
	s_textLen = 0;
	s_textCursor = 0;
	s_textCursorNav = 0;
	s_textActive = 0;
	s_textResult = 0;
}

int NativeText_Active(void)
{
	return s_textActive;
}

int NativeText_Result(void)
{
	return s_textResult;
}

// Byte offset of the cursor, always on a codepoint boundary. Menus use it to
// draw the cursor; meaningful only while a session is active and unresolved.
int NativeText_Cursor(void)
{
	return s_textCursor;
}

// Opt the session into cursor navigation (keyboard arrows, Home/End, Delete).
// A menu calls this only when it draws the cursor at NativeText_Cursor: the
// other text rows keep the original append-only field with a trailing cursor,
// where an invisible moved cursor would surprise. Without the opt-in the
// cursor never leaves the end, so insert and backspace behave exactly as the
// old append/delete path.
void NativeText_EnableCursor(void)
{
	if (s_textActive != 0)
	{
		s_textCursorNav = 1;
	}
}

// Move the cursor one codepoint from a menu (controller Left/Right; the
// keyboard arrows reach the same rules through Platform_PollHostEvents).
// A resolved session (Enter/Escape already pressed) ignores movement, the way
// NativeText_Resolve ignores a stray pad press.
void NativeText_MoveCursor(int dir)
{
	if ((s_textActive == 0) || (s_textResult != 0) || (s_textBuf == NULL))
	{
		return;
	}
	if (dir < 0)
	{
		s_textCursor = NativeTextEdit_CursorLeft(s_textBuf, s_textCursor);
	}
	else if (dir > 0)
	{
		s_textCursor = NativeTextEdit_CursorRight(s_textBuf, s_textLen, s_textCursor);
	}
}

// Resolve an active session from outside the keyboard path, with the same result
// codes Enter / Escape produce (1 commit, 2 cancel). Used by the connection
// manager's gamepad escape hatch so a controller-only device can finish an edit;
// the session still ends the normal way, via NativeText_End on the menu side.
// A session that is already resolved is left alone, so a stray pad press cannot
// turn a keyboard commit into a cancel or the reverse.
void NativeText_Resolve(int result)
{
	if ((s_textActive == 0) || (s_textResult != 0))
	{
		return;
	}
	if ((result != 1) && (result != 2))
	{
		return;
	}
	s_textResult = result;
}

// True on hosts that can raise an on-screen keyboard for text input (the Steam
// Deck, primarily). Logged when an edit starts, and available to the menu if a
// hint about the keyboard is ever worth drawing.
int NativeText_ScreenKeyboardAvailable(void)
{
	return SDL_HasScreenKeyboardSupport() ? 1 : 0;
}

internal void Platform_HandleTextInput(const char *utf8)
{
	if ((s_textActive == 0) || (s_textResult != 0) || (s_textBuf == NULL) || (utf8 == NULL))
	{
		return;
	}

	for (const char *p = utf8; *p != '\0'; p++)
	{
		unsigned char c = (unsigned char)*p;
		// Printable ASCII only; reject control bytes and non-ASCII (UTF-8 >= 0x80).
		if ((c < 0x20) || (c >= 0x7F))
		{
			continue;
		}
		if (s_textLen >= s_textCap - 1)
		{
			break;
		}
		s_textLen = NativeTextEdit_Insert(s_textBuf, s_textCap, s_textLen, &s_textCursor, (char)c);
	}
}

// Paste path (Ctrl+V while a text-entry session is active and unresolved -- the
// only time it can fire, so it can never touch gameplay or other menus). The
// clipboard is treated as untrusted input: leading and trailing whitespace is
// trimmed (addresses are usually copied from a surrounding line of text), then
// the remainder goes through the same appender as typed input, so newlines and
// other control bytes are dropped, non-ASCII is dropped, and the field's length
// cap holds. Interior spaces survive the trim on purpose: Archipelago slot
// names may legitimately contain them.
internal void Platform_HandleTextPaste(void)
{
	if ((s_textActive == 0) || (s_textResult != 0) || (s_textBuf == NULL))
	{
		return;
	}

	char *clip = SDL_GetClipboardText(); // owned; must go back through SDL_free
	if (clip == NULL)
	{
		return;
	}

	char *start = clip;
	while ((*start != '\0') && ((unsigned char)*start <= 0x20))
	{
		start++;
	}
	int n = 0;
	while (start[n] != '\0')
	{
		n++;
	}
	while ((n > 0) && ((unsigned char)start[n - 1] <= 0x20))
	{
		n--;
	}
	start[n] = '\0';

	Platform_HandleTextInput(start);
	SDL_free(clip);
}

void Platform_PollHostEvents(void)
{
	SDL_Event event;

	while (SDL_PollEvent(&event))
	{
		switch (event.type)
		{
		case SDL_EVENT_GAMEPAD_ADDED:
			AP_PROBE_CALL(AP_PROBE_REFRESH, Platform_InputControllerAdded(event.gdevice.which));
			break;
		case SDL_EVENT_GAMEPAD_REMOVED:
			AP_PROBE_CALL(AP_PROBE_REFRESH, Platform_InputControllerRemoved(event.gdevice.which));
			break;
		case SDL_EVENT_QUIT:
			Platform_ExitClean();
			break;
		case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
			if (event.window.windowID == SDL_GetWindowID(g_window))
				NativeRenderer_ResetDevice();
			break;
		case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
		case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
			Platform_UpdateCursorVisibility();
			break;
		// Reapply the swap interval after switching back to this window.
		case SDL_EVENT_WINDOW_FOCUS_GAINED:
			NativeRenderer_InvalidateSwapInterval();
			s_windowFocused = 1;
			break;
		case SDL_EVENT_WINDOW_FOCUS_LOST:
			s_windowFocused = 0;
			break;
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			Platform_ExitClean();
			break;
		case SDL_EVENT_TEXT_INPUT:
			Platform_HandleTextInput(event.text.text);
			break;
#ifdef CTR_XDELTA_IMPORT
		// An xdelta patch dropped on the window (decision 35): kept for the
		// import screen, which opens with it on Options > Custom Content.
		case SDL_EVENT_DROP_FILE:
			XdeltaPick_Drop(event.drop.data);
			break;
#endif
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
		{
			int key = event.key.scancode;
			char down = (event.type == SDL_EVENT_KEY_UP) ? 0 : 1;

			// A text-entry session owns the keyboard: edit the buffer and consume the
			// key so it never reaches the game's key state. The session stays active
			// (NativeText_Active stays 1) until the menu acknowledges the result via
			// NativeText_End -- so the frame that commits/cancels is still "editing"
			// from the menu's point of view, avoiding a one-frame nav race (pad state
			// is polled from the live keyboard, not from these events).
			if (s_textActive != 0)
			{
				if ((down != 0) && (s_textResult == 0))
				{
					if (key == SDL_SCANCODE_BACKSPACE)
					{
						s_textLen = NativeTextEdit_Backspace(s_textBuf, s_textLen, &s_textCursor);
					}
					else if ((key == SDL_SCANCODE_DELETE) && (s_textCursorNav != 0))
					{
						s_textLen = NativeTextEdit_Delete(s_textBuf, s_textLen, s_textCursor);
					}
					else if ((key == SDL_SCANCODE_LEFT) && (s_textCursorNav != 0))
					{
						s_textCursor = NativeTextEdit_CursorLeft(s_textBuf, s_textCursor);
					}
					else if ((key == SDL_SCANCODE_RIGHT) && (s_textCursorNav != 0))
					{
						s_textCursor = NativeTextEdit_CursorRight(s_textBuf, s_textLen, s_textCursor);
					}
					else if ((key == SDL_SCANCODE_HOME) && (s_textCursorNav != 0))
					{
						s_textCursor = 0;
					}
					else if ((key == SDL_SCANCODE_END) && (s_textCursorNav != 0))
					{
						s_textCursor = s_textLen;
					}
					else if ((key == SDL_SCANCODE_RETURN) || (key == SDL_SCANCODE_KP_ENTER))
					{
						s_textResult = 1; // commit; menu ends the session next
					}
					else if (key == SDL_SCANCODE_ESCAPE)
					{
						s_textResult = 2; // cancel; menu ends the session next
					}
					else if ((key == SDL_SCANCODE_V) && ((event.key.mod & SDL_KMOD_CTRL) != 0))
					{
						Platform_HandleTextPaste();
					}
				}
				break;
			}

			Platform_UpdateHostAltKeyState(key, down);

			if (key == SDL_SCANCODE_F11)
			{
				if ((down != 0) && (event.key.repeat == 0))
				{
					Platform_HandleFullscreenToggle();
				}
				break;
			}

			if (key == SDL_SCANCODE_RETURN)
			{
				if ((s_hostAltKeyState != 0) && (down != 0) && (event.key.repeat == 0))
				{
					Platform_HandleFullscreenToggle();
				}
				break;
			}

			if (key == SDL_SCANCODE_RSHIFT)
			{
				key = SDL_SCANCODE_LSHIFT;
			}
			else if (key == SDL_SCANCODE_RCTRL)
			{
				key = SDL_SCANCODE_LCTRL;
			}
			else if (key == SDL_SCANCODE_RALT)
			{
				key = SDL_SCANCODE_LALT;
			}

			if ((key == SDL_SCANCODE_F4 || key == SDL_SCANCODE_F6) && (down == 0))
			{
#ifdef CTR_INTERNAL
				// Assignment is owned by the controls module and editable on the
				// Options -> Controls page, so these only report what it resolved.
				Platform_InputLogAssignment();
#endif
				break;
			}

			Platform_HandleKey(key, down);
			break;
		}
		}
	}
}

int Platform_PollInput(void)
{
	AP_PROBE_CALL(AP_PROBE_EVENTS, Platform_PollHostEvents());
	AP_PROBE_CALL(AP_PROBE_INPUT, Platform_InputUpdate());
	return 1;
}

int Platform_SetClipboardText(const char *text)
{
	if (text == NULL || text[0] == '\0')
		return 0;
	if (!SDL_SetClipboardText(text))
	{
		Platform_LogWarn("[CTR Native] Could not set clipboard: %s\n", SDL_GetError());
		return 0;
	}
	return 1;
}

int Platform_OpenURL(const char *url)
{
	if (url == NULL || url[0] == '\0')
		return 0;
	if (!SDL_OpenURL(url))
	{
		Platform_LogWarn("[CTR Native] Could not open URL: %s\n", SDL_GetError());
		return 0;
	}
	return 1;
}

int NikoGetEnterKey(void)
{
	const bool *kb = SDL_GetKeyboardState(NULL);
	return (kb && kb[SDL_SCANCODE_RETURN]) ? 1 : 0;
}

// Escape as held state, for name entry's held-input guard (A4-87b).
int NikoGetEscapeKey(void)
{
	const bool *kb = SDL_GetKeyboardState(NULL);
	return (kb && kb[SDL_SCANCODE_ESCAPE]) ? 1 : 0;
}

// NOTE(aalhendi): VSyncCallback uses the PSX facade, but native owns the VBlank
// clock that emits the registered callback.
// NOTE(aalhendi): Native paces VBlank from PS1 NTSC video timing instead of
// rounded 60Hz. PSX-SPX lists NTSC as 263 scanlines/frame and about 3413 video
// cycles/scanline. With the NTSC GPU clock used here, this is ~59.817Hz, making
// VSync(2) roughly 29.909 FPS. This affects host wall pacing; game state still
// advances from emitted VBlank counts and retail RCNT1 ticks.
#define NATIVE_VBLANK_GPU_CYCLES 897619ull // 3413 * 263
#define NATIVE_GPU_CLOCK_HZ      53693175ull
#define NATIVE_VSYNC_CATCHUP_MAX 8
// NOTE(aalhendi): SDL_DelayPrecise handles most of the wait; the final window
// spins against SDL's performance counter so pacing follows the VBlank target.
#define NATIVE_VSYNC_SPIN_US     200

global_variable u64 s_nextVBlankCounter = 0;
global_variable u64 s_vblankRemainder = 0;
global_variable int s_nativeVBlankCount = 0;

internal u64 Native_CounterFromMicroseconds(u64 freq, u64 microseconds)
{
	return (freq * microseconds) / 1000000;
}

internal void Native_AdvanceVBlankTarget(void)
{
	const u64 freq = SDL_GetPerformanceFrequency();
	// counter ticks per vblank = freq * (897619 / 53693175) sec, kept exact with a
	// running remainder. freq*897619 fits u64 for any realistic QPC frequency.
	const u64 numer = freq * NATIVE_VBLANK_GPU_CYCLES;

	s_nextVBlankCounter += numer / NATIVE_GPU_CLOCK_HZ;
	s_vblankRemainder += numer % NATIVE_GPU_CLOCK_HZ;
	if (s_vblankRemainder >= NATIVE_GPU_CLOCK_HZ)
	{
		s_nextVBlankCounter++;
		s_vblankRemainder -= NATIVE_GPU_CLOCK_HZ;
	}
}

internal void Native_EnsureVBlankTarget(void)
{
	const u64 now = SDL_GetPerformanceCounter();

	if (s_nextVBlankCounter == 0)
	{
		s_nextVBlankCounter = now;
		s_vblankRemainder = 0;
		Native_AdvanceVBlankTarget();
	}
}

internal void Native_WaitUntilVBlankTarget(void)
{
	const u64 freq = SDL_GetPerformanceFrequency();
	const u64 spinWindow = Native_CounterFromMicroseconds(freq, NATIVE_VSYNC_SPIN_US);

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_VSYNC_WAIT);
	while (1)
	{
		const u64 now = SDL_GetPerformanceCounter();
		u64 remaining;
		u64 sleepUs;

		if (now >= s_nextVBlankCounter)
		{
			NativePerf_EndScope(NATIVE_PERF_BUCKET_VSYNC_WAIT);
			return;
		}

		remaining = s_nextVBlankCounter - now;
		if (remaining <= spinWindow)
		{
			// NOTE(penta3): OS sleeps can wake late. Sleep while safely far from
			// the VBlank target (high-res waitable timer), then spin only this
			// final small window so the native VBlank emitter is paced by our
			// clock, not the OS scheduler.
			while (SDL_GetPerformanceCounter() < s_nextVBlankCounter)
			{
			}

			NativePerf_EndScope(NATIVE_PERF_BUCKET_VSYNC_WAIT);
			return;
		}

		sleepUs = ((remaining - spinWindow) * 1000000) / freq;
		if (sleepUs > 0)
		{
			// Cross-platform precise sleep: SDL_DelayPrecise uses the best per-OS
			// primitive (Win32 high-res waitable timer, Linux clock_nanosleep) and
			// yields the CPU instead of busy-waiting. Waking slightly late is safe:
			// the vblank schedule is absolute, so no drift accumulates and the loop
			// re-checks against the target.
			SDL_DelayPrecise(sleepUs * 1000ull);
		}
	}
}

internal void Native_EmitVBlank(void)
{
	NativeRCnt_EmitVBlank();

	if (vsync_callback != NULL)
	{
		vsync_callback();
	}

	AP_PROBE_CALL(AP_PROBE_AUDIO, NativeAudio_StepVBlank());
	s_nativeVBlankCount++;
}

internal int Native_CatchUpDueVBlanks(void)
{
	int emittedVBlanks = 0;

	Native_EnsureVBlankTarget();

	// NOTE(aalhendi): Native host stalls can be much longer than retail frame
	// stalls, for example during window dragging or a debugger break. Replay a few
	// late VBlanks normally, but rebase pathological stalls instead of bursting
	// many callbacks into one host frame.
	{
		const u64 now = SDL_GetPerformanceCounter();

		if (now >= s_nextVBlankCounter)
		{
			const u64 freq = SDL_GetPerformanceFrequency();
			const u64 step = (freq * NATIVE_VBLANK_GPU_CYCLES) / NATIVE_GPU_CLOCK_HZ;
			const u64 dueApprox = ((now - s_nextVBlankCounter) / step) + 1;

			if (dueApprox > NATIVE_VSYNC_CATCHUP_MAX)
			{
#ifdef CTR_AP
				AP_PerfVBlank(0, 1);
#endif
				s_nextVBlankCounter = now;
				s_vblankRemainder = 0;
				Native_AdvanceVBlankTarget();
				return 0;
			}
		}
	}

	while (SDL_GetPerformanceCounter() >= s_nextVBlankCounter)
	{
		const u64 now = SDL_GetPerformanceCounter();

		Native_EmitVBlank();
		emittedVBlanks++;
#ifdef CTR_AP
		AP_PerfVBlank(1, 0);
#endif

		if (emittedVBlanks >= NATIVE_VSYNC_CATCHUP_MAX)
		{
#ifdef CTR_AP
			AP_PerfVBlank(0, 1);
#endif
			// NOTE(aalhendi): Keep normal late frames faithful, but rebase if the
			// due count grew past the cap while we were replaying.
			s_nextVBlankCounter = now;
			s_vblankRemainder = 0;
			Native_AdvanceVBlankTarget();
			break;
		}

		Native_AdvanceVBlankTarget();
	}

	return emittedVBlanks;
}

internal void Native_WaitAndEmitVBlank(void)
{
	Native_EnsureVBlankTarget();
	AP_PROBE_CALL(AP_PROBE_WAIT, Native_WaitUntilVBlankTarget());
	Native_EmitVBlank();
#ifdef CTR_AP
	AP_PerfVBlank(0, 0);
#endif
	Native_AdvanceVBlankTarget();
}

int VSync(int mode)
{
	int requestedVBlanks;
	int emittedVBlanks;

	if (mode < 0)
	{
		return s_nativeVBlankCount;
	}

	requestedVBlanks = (mode == 0) ? 1 : mode;
	emittedVBlanks = 0;

#if defined(CTR_INTERNAL)
	if (NativeReplayScheduler_ConsumeVSyncPacket(requestedVBlanks, &emittedVBlanks))
	{
		for (s32 i = 0; i < emittedVBlanks; i++)
		{
			Native_WaitAndEmitVBlank();
		}

		return s_nativeVBlankCount;
	}
#endif

	emittedVBlanks += Native_CatchUpDueVBlanks();

	for (s32 i = 0; i < requestedVBlanks; i++)
	{
		Native_WaitAndEmitVBlank();
		emittedVBlanks++;
	}

#if defined(CTR_INTERNAL)
	NativeReplayScheduler_RecordVSyncPacket(emittedVBlanks);
#endif

	return s_nativeVBlankCount;
}

int Platform_GetVBlankCount(void)
{
	return s_nativeVBlankCount;
}

void Platform_WaitUntilVBlank(int targetVBlank)
{
	int emittedVBlanks = 0;
	int requestedVBlanks = targetVBlank - s_nativeVBlankCount;

	if (requestedVBlanks <= 0)
	{
		return;
	}

#if defined(CTR_INTERNAL)
	if (NativeReplayScheduler_ConsumeVSyncPacket(requestedVBlanks, &emittedVBlanks))
	{
		for (s32 i = 0; i < emittedVBlanks; i++)
		{
			Native_WaitAndEmitVBlank();
		}

		return;
	}
#endif

	emittedVBlanks += Native_CatchUpDueVBlanks();

	while (s_nativeVBlankCount < targetVBlank)
	{
		Native_WaitAndEmitVBlank();
		emittedVBlanks++;
	}

#if defined(CTR_INTERNAL)
	NativeReplayScheduler_RecordVSyncPacket(emittedVBlanks);
#endif
}

#if defined(CTR_AP)
// Monotonic wall-clock in milliseconds for the AP frame-stall watchdog
// (ap/ap_perf.c). The ap/ module stays SDL-header-free (see the extern
// declaration precedent for Platform_InputRawKeyDown in ap/ap_hooks.c), so the
// SDL performance counter is read here and handed over as a plain double. The
// counter frequency is fixed for the process lifetime, so it is cached on first
// use. CTR_AP-only: the vanilla build (CTR_AP=OFF) never sees this.
double Platform_PerfNowMs(void)
{
	static Uint64 s_freq = 0; // SDL_GetPerformanceFrequency(), cached once
	if (s_freq == 0)
		s_freq = SDL_GetPerformanceFrequency();
	return (double)SDL_GetPerformanceCounter() * 1000.0 / (double)s_freq;
}
#endif // CTR_AP
