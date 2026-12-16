// cc -std=gnu99 tools/test-navrec-adaptive.c -lm -o /tmp/nav-adaptive
#include <stdio.h>
#include <assert.h>
#include "../ap/ap_navrec_format.h"
static struct AP_NavRecSample samples[5000];
static struct AP_NavRecNode nodes[AP_NAVREC_MAX_NODES];
static unsigned int stamps[AP_NAVREC_MAX_NODES];

static double measure(int adaptive, unsigned count) {
    unsigned n = AP_NavRecFormat_SampleLane(adaptive, samples, 5000, count, nodes, stamps);
    assert(n == count && AP_NavRecFormat_LapClosed(nodes,n));
    double peak = 0;
    unsigned hill = 0;
    for (unsigned i=0; i<n; ++i) {
        unsigned j = (i+1)%n;
        double gap = hypot(nodes[i].posX-nodes[j].posX, nodes[i].posZ-nodes[j].posZ);
        assert(gap > 0 && (!i || stamps[i] >= stamps[i-1]));
        if (stamps[i]<1250) ++hill;
        if (gap>peak) peak=gap;
    }
    if (adaptive) assert(hill > count/4);
    return peak;
}
int main(void) {
    assert(AP_NavRecAdaptiveTarget(samples,5000)==230);
    assert(!AP_NavRecFormat_SampleLane(1,samples,5000,230,nodes,stamps));
    for (int i=0;i<5000;++i) {
        double a = 6.28318530718*i/5000;
        samples[i].x = lround(cos(a)*24000*256);
        samples[i].z = lround(sin(a)*24000*256);
        samples[i].y = i<1250 ? lround(sin(4*a)*2400*256) : 0;
        samples[i].rotY = i*4096/5000;
        samples[i].flags = i>300 && i<370 ? 0x400 : 0;
        samples[i].checkpoint = i/40;
    }
    unsigned target = AP_NavRecAdaptiveTarget(samples,5000);
    assert(target>230 && target<=1024);
    double old = measure(0,230), trial = measure(1,target);
    printf("Synthetic loop: 230 -> %u nodes, max XZ gap %.1f -> %.1f\n", target, old, trial);
    assert(trial<old);
    for (int i=0;i<5000;++i) samples[i].x=(i%2)*500*256;
    assert(AP_NavRecAdaptiveTarget(samples,5000)==1024);
    return 0;
}
