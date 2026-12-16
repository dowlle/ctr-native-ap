#ifndef NATIVE_RENDERER_H
#define NATIVE_RENDERER_H

#include <platform/native_renderer_types.h>

int NativeRenderer_InitialiseRender(char *windowName, int width, int height, int fullscreen);
int NativeRenderer_InitialisePSX(void);
void NativeRenderer_Shutdown(void);
void NativeRenderer_ResetDevice(void);
// GL_RENDERER / GL_VENDOR / GL_VERSION as read at init ("?" before that).
void NativeRenderer_GetAdapterInfo(const char **renderer, const char **vendor, const char **version);
// Persist the window's current position/size/maximized state into g_config
// (see include/platform/native_window_geometry.h for the capture rule). Call
// right before any NativeConfig_Save that happens while the window is live,
// and right before a clean process exit.
void NativeRenderer_CaptureWindowGeometry(void);
void NativeRenderer_BeginScene(void);
void NativeRenderer_EndScene(void);
void NativeRenderer_EndGpuFrame(void);
void NativeRenderer_FinishGpuMeasurements(void);
// Applies g_config.vsync (see include/platform/native_vsync.h) to the GL
// context's swap interval. Requests the interval every frame, as the constant
// 0 call always did; only the resolved interval is cached, so an unsupported
// Adaptive request falls back to On once instead of failing every frame.
void NativeRenderer_UpdateSwapIntervalState(int vsyncOption);
void NativeRenderer_InvalidateSwapInterval(void);
void NativeRenderer_SwapWindow(void);
// Native UI canvas, composited after the PS1 framebuffer presentation.
void NativeRenderer_PresentOverlayRGBA(const unsigned char *pixels, int width, int height, u32 revision);
void NativeRenderer_StoreFrameBuffer(int x, int y, int w, int h);
void NativeRenderer_PresentVRAMDisplay(void);
void NativeRenderer_PresentVRAMRect(int x, int y, int w, int h);
// Present the main render target directly to the window viewport, skipping the
// VRAM roundtrip. Used by every render-scale mode except Original; the packed
// PSX-sized VRAM copy is still produced for feedback effects.
void NativeRenderer_PresentMainRenderTarget(void);
// True when the player's render-scale mode presents through the direct blit
// (any mode except Original). Platform_EndScene picks its present path off it.
int NativeRenderer_UsesDirectPresent(void);
void NativeRenderer_SaveVRAM(const char *outputFileName, int x, int y, int width, int height, int readFromFramebuffer);
void NativeRenderer_Clear(int x, int y, int w, int h, u8 r, u8 g, u8 b);
// Map a rectangle expressed in display-space game coordinates (the space menu
// primitives are drawn in, origin at the top-left of the visible display area)
// to top-left-origin window coordinates. Returns 0 when there is no usable
// display or window geometry yet, in which case the outputs are untouched.
int NativeRenderer_DisplayRectToWindow(int x, int y, int w, int h, int *outX, int *outY, int *outW, int *outH);
void NativeRenderer_ClearVRAM(int x, int y, int w, int h, u8 r, u8 g, u8 b);
void NativeRenderer_CopyVRAM(u16 *src, int x, int y, int w, int h, int dstX, int dstY);
void NativeRenderer_ReadVRAM(u16 *dst, int x, int y, int dstW, int dstH);
void NativeRenderer_UpdateVRAM(void);
// Live palette proof for an on-screen draw. Never triggers a GPU readback.
int NativeRenderer_PaletteHasNoSTP(TexFormat format, int clut);
int NativeRenderer_GetVRAMStateSize(void);
int NativeRenderer_CaptureVRAMState(void *dst, int dstSize);
int NativeRenderer_RestoreVRAMState(const void *src, int srcSize);
TextureID NativeRenderer_CreateRGBATexture(int width, int height, u8 *data);
TextureID NativeRenderer_CreateRGBATextureChecked(int width, int height, u8 *data);
TextureID NativeRenderer_GetVRAMTexture(void);
TextureID NativeRenderer_GetWhiteTexture(void);
void NativeRenderer_SetBlendMode(BlendMode blendMode);
void NativeRenderer_SetStencilMode(int drawPrim);
void NativeRenderer_SetOffscreenState(const RECT16 *offscreenRect, int enable);
void NativeRenderer_SetProjection(const RECT16 *drawRect, const DISPENV *displayEnv, int offscreen);
void NativeRenderer_SetupClipMode(const RECT16 *clipRect, const DISPENV *displayEnv, int enable);
void NativeRenderer_SetTexture(TextureID texture, TexFormat texFormat);
void NativeRenderer_SetOverrideTextureSize(int width, int height);
void NativeRenderer_SetPSXTextureSemiTransPass(int pass);
void NativeRenderer_SetPSXTextureOutputSTP(int enabled);
void NativeRenderer_SetPSXDrawMaskSet(int maskSet);
void NativeRenderer_UpdateVertexBuffer(const GrVertex *vertices, int count);
void NativeRenderer_DrawTriangles(int startVertex, int triangles);
void NativeRenderer_PushDebugLabel(const char *label);
void NativeRenderer_PopDebugLabel(void);

#endif
