#ifndef AP_FRAME_CAPTURE_H
#define AP_FRAME_CAPTURE_H

#include "ap_frame_watch_logic.h"
#include "ap_perf.h"

// Rows live in memory until shutdown. CPU and renderer counters can advance
// independently (including load transitions). A missing index stays -1.
typedef struct AP_CaptureRow
{
	unsigned loop, mode, timer, splits, uniforms, swaps;
	int cpu, gpu, level, load, connected, items, checks;
	double total, interval, responseMax;
	unsigned responses;
	unsigned vblanks, catchups, rebases;
	double bucket[AP_FW__COUNT], detail[AP_PERF_SEC__COUNT];
} AP_CaptureRow;

typedef struct AP_CaptureRing
{
	AP_CaptureRow *rows;
	unsigned capacity, count, next, serial;
	double lastSwap;
	int hasSwap;
} AP_CaptureRing;

static inline void AP_CaptureBegin(AP_CaptureRow *row)
{
	memset(row, 0, sizeof *row);
	row->cpu = row->gpu = -1;
}

static inline void AP_CaptureSwap(AP_CaptureRing *ring, AP_CaptureRow *row, double now)
{
	if (ring->hasSwap && now > ring->lastSwap)
		row->interval = now - ring->lastSwap;
	ring->lastSwap = now;
	ring->hasSwap = 1;
	row->swaps++;
}

static inline void AP_CapturePush(AP_CaptureRing *ring, AP_CaptureRow *row)
{
	if (!ring->capacity) return;
	row->loop = ring->serial++;
	ring->rows[ring->next] = *row;
	ring->next = (ring->next + 1) % ring->capacity;
	if (ring->count < ring->capacity) ring->count++;
}

static inline int AP_CaptureWrite(FILE *file, const AP_CaptureRing *ring)
{
	unsigned i;
	if (fprintf(file, "loop,cpu_index,gpu_index,timer,mode,paused,level,load,connected,items,checks,splits,uniforms,swaps,total_ms,interval_ms,"
	                  "ap_ms,dump_ms,log_ms,logic_ms,render_ms,scene_ms,submit_ms,readback_ms,present_ms,swap_ms,vsync_ms,"
	                  "poll_ms,verify_ms,item_ms,state_dump_ms,ap_log_ms,preflight_ms,recovery_ms,unlock_ms,journal_ms,sanity_ms,audio_ms,overlay_ms,assets_ms,responses,response_max_ms,"
	                  "vblanks,catchups,rebases\n") < 0)
		return 0;
	for (i = 0; i < ring->count; i++)
	{
		const AP_CaptureRow *r = &ring->rows[(ring->next + ring->capacity - ring->count + i) % ring->capacity];
		int k;
		if (fprintf(file, "%u,%d,%d,%u,%s,%d,%d,%d,%d,%d,%d,%u,%u,%u,%.3f,%.3f",
		            r->loop, r->cpu, r->gpu, r->timer, AP_FwModeName(r->mode, r->load),
		            AP_FwPaused(r->mode), r->level, r->load, r->connected, r->items, r->checks,
		            r->splits, r->uniforms, r->swaps, r->total, r->interval) < 0) return 0;
		for (k = 0; k < AP_FW__COUNT; k++)
			if (fprintf(file, ",%.3f", r->bucket[k]) < 0) return 0;
		for (k = 0; k < AP_PERF_SEC__COUNT; k++)
			if (fprintf(file, ",%.3f", r->detail[k]) < 0) return 0;
		if (fprintf(file, ",%u,%.3f,%u,%u,%u\n", r->responses, r->responseMax,
		            r->vblanks, r->catchups, r->rebases) < 0) return 0;
	}
	return 1;
}
#endif
