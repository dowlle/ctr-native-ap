"""Exercise the actual VRAM tile, palette, split and upload logic without a GL context."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
gpu = (root / "platform/native_gpu.c").read_text()
renderer = (root / "platform/native_renderer.c").read_text()


def section(source, start, stop):
    i = source.index(start)
    return source[i:source.index(stop, i)]


fixture = r"""
#include <assert.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "platform/native_renderer.h"
#include "platform/native_gpu.h"
#include "platform/native_gpu_split_budget_logic.h"
#include "platform/native_gpu_vertex_budget_logic.h"
#define SDL_memcpy memcpy
#define SDL_memcmp memcmp
static int s_previousOffscreenState, g_dbg_texturelessMode;
"""
fixture += section(renderer, "#define NATIVE_VRAM_DIRTY_RECT_CAP", "struct NativeRenderTarget")
fixture += section(renderer, "internal int NativeRenderer_ClipVRAMRect(", "void NativeRenderer_ClearVRAM(")
fixture += r"""
static int uploads;
void NativeRenderer_UpdateVRAM(void) {
    uploads += s_vram.cpuDirtyRectCount;
    s_vram.cpuDirtyRectCount = 0;
}
static void NativeRenderer_ResolveVRAMRead(int x,int y,int w,int h) { assert(false); }
"""
fixture += section(renderer, "void NativeRenderer_CopyVRAM(", "void NativeRenderer_ReadVRAM(")
fixture += section(gpu, "typedef struct\n{\n\tDRAWENV drawenv;", "struct NativeGpuSnapshot")
fixture += section(gpu, "internal bool NativeGpu_OnlyOpaquePass(", "internal void SetPSXMaskState(")
fixture += r"""
static int calls, pass, start[8192], size[8192], passes[8192];
static BlendMode blend;
TextureID NativeRenderer_GetVRAMTexture(void) { return 1; }
void NativeRenderer_SetStencilMode(int a) {}
void NativeRenderer_SetTexture(TextureID t, TexFormat f) {}
void NativeRenderer_SetOverrideTextureSize(int a, int b) {}
void NativeRenderer_SetPSXDrawMaskSet(int a) {}
void NativeRenderer_SetPSXTextureOutputSTP(int a) {}
void NativeRenderer_SetupClipMode(const RECT16 *r,const DISPENV *e,int a) {}
void NativeRenderer_SetOffscreenState(const RECT16 *r,int a) { s_previousOffscreenState=a; }
void NativeRenderer_SetProjection(const RECT16 *r,const DISPENV *e,int a) {}
void NativeRenderer_SetBlendMode(BlendMode b) { blend=b; }
void NativeRenderer_SetPSXTextureSemiTransPass(int p) { pass=p; }
void NativeRenderer_PushDebugLabel(const char *text) {}
void NativeRenderer_PopDebugLabel(void) {}
void NativeRenderer_DrawTriangles(int first,int triangles) {
    assert(calls < 8192);
    assert(pass!=1 || blend==BM_NONE);
    assert(pass!=2 || blend!=BM_NONE);
    start[calls]=first;
    size[calls]=3*triangles;
    passes[calls++]=pass;
}

static void test_tiles(void) {
    for(int l=0;l<128;l++) for(int r=l;r<128;r++) {
        memset(s_vram.gpuNewerTiles,0,sizeof s_vram.gpuNewerTiles);
        NativeRenderer_MarkGpuVRAMNewer(l*8+3,7,(r-l)*8+1,2);
        for(int x=0;x<128;x++) {
            int dirty = x>=l && x<=r;
            assert(NativeRenderer_GpuNewer(x,0,x,0)==dirty);
            assert(NativeRenderer_GpuNewer(x,1,x,1)==dirty);
            assert(!NativeRenderer_GpuNewer(x,2,x,2));
        }
    }
    memset(s_vram.gpuNewerTiles,0,sizeof s_vram.gpuNewerTiles);
    NativeRenderer_MarkGpuVRAMNewer(1023,511,8,8);
    assert(NativeRenderer_GpuNewer(0,0,127,63));
    assert(!NativeRenderer_GpuNewer(0,0,126,63));
    assert(!NativeRenderer_GpuNewer(0,0,127,62));
}

static void test_upload(void) {
    u16 palette[256]={1,2,3};
    memset(&s_vram,0,sizeof s_vram);
    for(int i=0;i<120;i++) {
        NativeRenderer_CopyVRAM(palette,0,0,256,1,240,16);
        NativeRenderer_UpdateVRAM();
    }
    assert(uploads==1);
    int clut=16*64+15;
    assert(NativeRenderer_PaletteHasNoSTP(TF_8_BIT,clut));
    for(int i=0;i<256;i++) {
        palette[i]|=0x8000;
        NativeRenderer_CopyVRAM(palette,0,0,256,1,240,16);
        assert(!NativeRenderer_PaletteHasNoSTP(TF_4_BIT,clut)); // pending upload
        NativeRenderer_UpdateVRAM();
        assert(!NativeRenderer_PaletteHasNoSTP(TF_8_BIT,clut));
        assert(NativeRenderer_PaletteHasNoSTP(TF_4_BIT,clut)==(i>=16));
        palette[i]&=0x7fff;
    }
    NativeRenderer_CopyVRAM(palette,0,0,256,1,240,16);
    NativeRenderer_UpdateVRAM();
    assert(NativeRenderer_PaletteHasNoSTP(TF_8_BIT,clut));
    NativeRenderer_MarkGpuVRAMNewer(495,17,1,1);
    assert(!NativeRenderer_PaletteHasNoSTP(TF_8_BIT,clut));
    assert(NativeRenderer_PaletteHasNoSTP(TF_4_BIT,clut));
    NativeRenderer_CopyVRAM(palette,0,0,256,1,240,16);
    assert(s_vram.cpuDirtyRectCount==1); // old CPU bytes cannot prove GPU equality
    NativeRenderer_UpdateVRAM();
    assert(!NativeRenderer_PaletteHasNoSTP(TF_16_BIT,clut));
    assert(!NativeRenderer_PaletteHasNoSTP(TF_32_BIT_RGBA,clut));
    assert(!NativeRenderer_PaletteHasNoSTP(TF_8_BIT,63));
    assert(!NativeRenderer_PaletteHasNoSTP(TF_4_BIT,-1));
    assert(!NativeRenderer_PaletteHasNoSTP(TF_4_BIT,32768));
}

static void setup(int n) {
    calls=0;
    memset(&s_vram,0,sizeof s_vram);
    s_gpu.vertexIndex=6*n;
    s_gpu.splitIndex=n;
    for(int i=1;i<=n;i++) {
        int base=(i-1)*6;
        s_gpu.splits[i]=(GPUDrawSplit){.drawenv={.dfe=1,.clip={0,0,320,240}},
            .dispenv={.disp={0,0,320,240}},.textureId=1,.psxTexturedSemiTrans=true,
            .psxTextureOutputSTP=true,.startVertex=base,.numVerts=6,.blendMode=BM_ADD};
        for(int v=0;v<6;v++) s_gpu.vertexBuffer[base+v].clut=i%2;
    }
}

static void test_runs(void) {
    setup(4095);
    NativeGpu_DrawSplitTable();
    assert(calls==1 && start[0]==0 && size[0]==6*4095 && passes[0]==1);
    assert(blend==BM_ADD && pass==0);
    calls=0;
    s_vram.cpuPixels[15]=0x8000;
    NativeGpu_DrawSplitTable();
    assert(calls==4095+2047);
    for(int i=0,k=0;i<4095;i++) {
        assert(start[k]==6*i && size[k]==6 && passes[k]==1);
        k++;
        if(i%2) {
            assert(start[k]==6*i && size[k]==6 && passes[k]==2);
            k++;
        }
    }
    setup(3);
    s_gpu.vertexBuffer[6].clut=1;
    NativeGpu_DrawSplitTable();
    assert(calls==4 && start[2]==6 && passes[2]==2);
    setup(3);
    s_gpu.splits[2].psxDrawMaskSet=true;
    NativeGpu_DrawSplitTable();
    assert(calls==3);
    setup(3);
    s_gpu.splits[2].drawenv.dfe=0;
    NativeGpu_DrawSplitTable();
    assert(calls==5 && passes[2]==2 && passes[4]==2);
    setup(3);
    g_dbg_texturelessMode=1;
    NativeGpu_DrawSplitTable();
    assert(calls==6);
    g_dbg_texturelessMode=0;
    setup(3);
    s_gpu.splits[2].drawenv.clip.x=1;
    NativeGpu_DrawSplitTable();
    assert(calls==3);
    setup(3);
    s_gpu.splits[2].dispenv.disp.w=400;
    NativeGpu_DrawSplitTable();
    assert(calls==3);
    setup(3);
    s_gpu.splits[2].texFormat=TF_16_BIT;
    NativeGpu_DrawSplitTable();
    assert(calls==4 && passes[2]==2);
}

int main(void) {
    test_tiles();
    test_upload();
    test_runs();
    puts("PASS VRAM tile masks, palette updates and ordered transparency batches");
}
"""

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as d:
        binary = Path(d) / "vram-batches"
        subprocess.run(["cc", "-m32", "-O2", "-std=gnu99", "-DCTR_NATIVE", "-DBUILD=926",
                        "-Iinclude", "-x", "c", "-", "-o", binary], input=fixture,
                       text=True, cwd=root, check=True)
        subprocess.run([binary], check=True)
