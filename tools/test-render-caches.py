"""Compile production tracker rasterization and uniform setters against stub GL."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
tracker = (root / "ap/ap_tracker.c").read_text()
renderer = (root / "platform/native_renderer.c").read_text()


def section(source, start, stop):
    i = source.index(start)
    return source[i:source.index(stop, i)]


fixture = r"""
#include <assert.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define TRACKER_W 32
#define TRACKER_H 32
static uint32_t pixels[TRACKER_W * TRACKER_H];
static struct { uint32_t *canvas; } ap_tracker = { pixels };
static uint32_t AP_TrackerRGBA(unsigned char r, unsigned char g, unsigned char b, unsigned char a)
{
    return r | (g << 8) | (b << 16) | ((uint32_t)a << 24);
}
"""
fixture += section(tracker, "static void AP_TrackerPaintRect(", "static AP_TrackerSprite *AP_TrackerGlyph(")
fixture += r"""
static int extra, glyph;
static uint32_t sprites[] = {0xffff0000u, 0xff00ff00u};
static void AP_TrackerDraw(void)
{
    AP_TrackerBorder(0,0,32,32,7,1);
    AP_TrackerLine(0,0,3,3,8,1);
    AP_TrackerCircle(12,12,2,9,0);
    AP_TrackerBlit(&sprites[glyph],1,1,16,16,1,1,0xffffffffu);
    for (int i=0; i<extra; ++i) AP_TrackerRect(1,23,1,1,i+1);
}
"""
fixture += section(tracker, "static void AP_TrackerRender(", "int AP_TrackerOpen(")
fixture += r"""
static void tracker_test(void)
{
    AP_TrackerRender();
    assert(ap_tracker_revision==1 && pixels[0]==8 && pixels[31]==7);
    assert(pixels[12*32+12]==9 && pixels[16*32+16]==sprites[0]);
    AP_TrackerRender();
    assert(ap_tracker_revision==1);
    glyph=1;
    AP_TrackerRender();
    assert(ap_tracker_revision==2 && pixels[16*32+16]==sprites[1]);
    extra=1;
    AP_TrackerRender();
    assert(ap_tracker_revision==3 && pixels[23*32+1]==1);
    extra=0;
    AP_TrackerRender();
    assert(ap_tracker_revision==4 && pixels[23*32+1]==0);
    extra=TRACKER_MAX_OPS+1;
    AP_TrackerRender();
    assert(ap_tracker_revision==5 && pixels[23*32+1]==(uint32_t)extra);
    extra=0;
    AP_TrackerRender();
    assert(ap_tracker_revision==6 && pixels[23*32+1]==0);
    AP_TrackerRender();
    assert(ap_tracker_revision==6);
}

#define internal static
#define global_variable static
#define CTR_AP
typedef int ShaderID, TextureID, GLint;
typedef enum {TF_4_BIT, TF_8_BIT, TF_16_BIT, TF_32_BIT_RGBA} TexFormat;
typedef struct { int w, h; } RECT16;
typedef struct { RECT16 disp; } DISPENV;
static struct { int dithering; } g_config;
static unsigned writes, s_drawSplits;
static int s_previousShader=-1, s_lastBoundTexture=-1;
static int g_cfg_bilinearFiltering, g_dbg_texturelessMode, s_whiteTexture;
#define Widescreen_DitherUniform(x) (x)
#define COUNT_PSX_UNIFORM() ((void)0)
#define glUseProgram(...) ((void)0)
#define glActiveTexture(...) ((void)0)
#define glBindTexture(...) ((void)0)
#define glUniformMatrix4fv(a,b,c,d) ((void)(d), ++writes)
#define glUniform2fv(a,b,c) ((void)(c), ++writes)
#define glUniform1i(...) (++writes)
void NativeRenderer_SetPSXTextureSemiTransPass(int);
"""
fixture += section(renderer, "typedef struct { int value, valid; } NativeUniformInt;", "internal int NativeRenderer_Shader_CheckShaderStatus(")
fixture += section(renderer, "global_variable GTEShader s_gteShader4;", "#define GPU_SAMPLE_TEXTURE_4BIT_FUNC")
fixture += section(renderer, "internal void NativeRenderer_Ortho2D(float left, float right, float bottom, float top, float znear, float zfar)\n{", "void NativeRenderer_SetupClipMode(")
fixture += section(renderer, "internal void NativeRenderer_SetShader(const ShaderID shader)\n{", "internal void NativeRenderer_DestroyTexture(")
fixture += section(renderer, "void NativeRenderer_SetProjection(", "// NOTE(aalhendi): Pack an RGBA")
fixture += r"""
static void split(TexFormat format)
{
    RECT16 clip = {16,16};
    DISPENV display = {{320,240}};
    NativeRenderer_SetTexture(42,format);
    NativeRenderer_SetPSXDrawMaskSet(0);
    NativeRenderer_SetPSXTextureOutputSTP(1);
    NativeRenderer_SetProjection(&clip,&display,0);
    NativeRenderer_SetPSXTextureSemiTransPass(0);
}
int main(void)
{
    tracker_test();
    s_gteShader4.shader=1;
    s_gteShader8.shader=2;
    split(TF_4_BIT);
    assert(writes==6);
    split(TF_4_BIT);
    assert(writes==6);
    split(TF_8_BIT);
    split(TF_4_BIT);
    assert(writes==12 && s_drawSplits==4);
    NativeRenderer_SetPSXTextureSemiTransPass(1);
    NativeRenderer_SetPSXTextureSemiTransPass(2);
    NativeRenderer_SetPSXTextureSemiTransPass(0);
    assert(writes==15);
    g_config.dithering=1;
    split(TF_4_BIT);
    assert(writes==16);
    RECT16 clip = {16,16};
    NativeRenderer_SetProjection(&clip,NULL,1);
    assert(writes==17);
    NativeRenderer_ResetPSXUniforms();
    split(TF_4_BIT);
    assert(writes==23);
    NativeRenderer_SetTexture(98,TF_32_BIT_RGBA);
    NativeRenderer_SetOverrideTextureSize(16,16);
    NativeRenderer_SetOverrideTextureSize(16,16);
    NativeRenderer_SetOverrideTextureSize(32,16);
    assert(writes==28);
    return 0;
}
"""
with tempfile.TemporaryDirectory() as tmp:
    target = Path(tmp) / "render-caches"
    subprocess.run(["cc", "-std=c99", "-Wall", "-Wextra", "-Werror", "-x", "c",
                    "-", "-o", target], input=fixture, text=True, check=True)
    subprocess.run([target], check=True)
print("PASS: tracker replay, overflow, shader changes, pass ordering, projection and reset")
