// Included by native_platform.c after g_window is declared.
// SDL updates the focus flag as it pumps events, on every video driver, so no
// event has to be tracked here. Without a window the game counts as focused.
static void Platform_SyncWindowMute(void)
{
	// A minimized window can retain input focus under Wine.
	const SDL_WindowFlags flags = g_window ? SDL_GetWindowFlags(g_window) : 0;
	const bool background = g_window && (!(flags & SDL_WINDOW_INPUT_FOCUS) || (flags & SDL_WINDOW_MINIMIZED));
	NativeAudio_SetOutputMuted(g_config.muteInBackground && background);
}
