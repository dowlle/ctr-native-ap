"""Run the production flip loop and VBlank scheduler on a synthetic NTSC clock."""
from pathlib import Path
import tempfile
import subprocess

root = Path(__file__).resolve().parents[1]


def section(path, start, end):
    text = (root / path).read_text()
    i = text.index(start)
    return text[i:text.index(end, i)]


code = r"""
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include "platform/native_vsync.h"
#define CTR_AP
#define CTR_NATIVE
#define CTR_INTERNAL
#define CTR_GCC_OPTIMIZE_O0
#define global_variable static
#define internal static
typedef uint64_t u64;
typedef int s32;
static struct { int vsyncTillFlip; } data, *sdata=&data;
struct GameTracker { int renderFlags, bool_DrawOTag_InProgress, clockDurationStall, vSync_between_drawSync; };
static u64 now;
static int ticks, audio, caught, rebased, playback, recorded, requests, last;
static u64 SDL_GetPerformanceFrequency(void) {return 1000000;}
static u64 SDL_GetPerformanceCounter(void) {return now++;}
static void SDL_DelayPrecise(u64 ns) {now+=ns/1000;}
static bool SDL_GL_SetSwapInterval(int v) {++requests; last=v; return v!=-1;}
static void NativeRCnt_EmitVBlank(void) {ticks++;}
static void NativeAudio_StepVBlank(void) {audio++;}
static void callback(void) {data.vsyncTillFlip--;}
static void (*vsync_callback)(void)=callback;
static int NativeReplayScheduler_ConsumeVSyncPacket(int n,int *out) {
    if (!playback) return 0;
    *out=playback; playback=0; return 1;
}
static void NativeReplayScheduler_RecordVSyncPacket(int n) {recorded+=n;}
static void AP_PerfVBlank(int c,int r) {caught+=c; rebased+=r;}
#define NativePerf_BeginScope(x) ((void)0)
#define NativePerf_EndScope(x) ((void)0)
#include "ap_perf.h"
static AP_ProbeFrame probes;
AP_ProbeMark AP_PerfProbeStart(void) {return AP_ProbeBegin(&probes, now / 1000.0);}
void AP_PerfProbeStop(int id, AP_ProbeMark mark) {AP_ProbeEnd(&probes, id, mark, now / 1000.0);}
#define Timer_GetTime_Total() 0
#define DrawSync(x) ((void)0)
"""
code += section("platform/native_renderer.c", "static int s_vsyncResolvedOption", "void NativeRenderer_BeginScene(")
code += section("platform/native_platform.c", "#define NATIVE_VBLANK_GPU_CYCLES", "// Monotonic wall-clock").rsplit("#if", 1)[0]
code += section("game/MAIN/MainFrame_RenderFrame.c", "CTR_GCC_OPTIMIZE_O0 int ReadyToFlip", "#ifndef CTR_NATIVE\nvoid RenderFMV")
code += r"""
static void reset(int due, int toFlip) {
    now=1000000;
    memset(&probes,0,sizeof probes);
    s_nextVBlankCounter=now+1000-due*16718;
    s_vblankRemainder=0;
    ticks=audio=caught=rebased=recorded=playback=s_nativeVBlankCount=0;
    data.vsyncTillFlip=toFlip;
}
int main(void) {
    struct GameTracker game={0};
    for (int i=0;i<300;i++) NativeRenderer_UpdateSwapIntervalState(0);
    assert(requests==10 && last==0);
    NativeRenderer_UpdateSwapIntervalState(2);
    assert(requests==12 && last==1);
    NativeRenderer_InvalidateSwapInterval();
    NativeRenderer_UpdateSwapIntervalState(1);
    assert(requests==13 && last==1);
    for (int due=0;due<=7;due++) {
        reset(due,2);
        RenderVSYNC(&game);
        assert(caught==due && !rebased && data.vsyncTillFlip<=0);
        assert(ticks==(due>2?due:2) && ticks==recorded && ticks==audio);
        assert(probes.calls[AP_PROBE_AUDIO]==(unsigned)audio);
        assert(probes.calls[AP_PROBE_WAIT]==(unsigned)(ticks-due));
        if (due>=2) assert(now<1000500);
    }
    reset(10,2);
    RenderVSYNC(&game);
    assert(rebased==1 && ticks==2 && !caught);
    reset(0,2);
    playback=3;
    RenderVSYNC(&game);
    assert(ticks==3 && !recorded && audio==3);
    reset(2,2);
    game.renderFlags=0x1000;
    RenderVSYNC(&game);
    assert(ticks==3 && caught==2);
    game.renderFlags=0;
    reset(2,2);
    VSync(0);
    u64 old=now;
    reset(2,2);
    RenderVSYNC(&game);
    assert(old>now);
    printf("PASS VBlank waits, late recovery, stall, replay, flag, adaptive fallback, 300 scenes/10 sets. Synthetic late wait saved %llu us\n",(unsigned long long)(old-now));
}
"""
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / "pacing"
    subprocess.run(["cc", "-std=c99", "-I", str(root / "include"), "-I", str(root / "ap"),
                    "-x", "c", "-", "-o", str(exe)],
                   input=code, text=True, check=True)
    subprocess.run([exe], check=True)
