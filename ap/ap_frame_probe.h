#ifndef AP_FRAME_PROBE_H
#define AP_FRAME_PROBE_H

// Main-thread detail for the frame watchdog. These scopes are exclusive of
// one another. They overlap the original watchdog and must not be added to it.
#include <stdio.h>
#include <string.h>

enum {
	AP_PROBE_FLIP, AP_PROBE_DRAW, AP_PROBE_WAIT, AP_PROBE_EVENTS,
	AP_PROBE_PUMP, AP_PROBE_REFRESH, AP_PROBE_INPUT, AP_PROBE_PAD, AP_PROBE_HOWL,
	AP_PROBE_AUDIO, AP_PROBE_COUNT
};

typedef struct {
	double total, accounted, ms[AP_PROBE_COUNT], peak[AP_PROBE_COUNT];
	unsigned calls[AP_PROBE_COUNT];
} AP_ProbeFrame;

typedef struct {
	double start, accounted;
} AP_ProbeMark;

static inline AP_ProbeMark AP_ProbeBegin(const AP_ProbeFrame *frame, double now)
{
	AP_ProbeMark mark = {now, frame->accounted};
	return mark;
}

static inline void AP_ProbeEnd(AP_ProbeFrame *frame, int id, AP_ProbeMark mark, double now)
{
	// All nested calls have already credited their own time by this point.
	double self = now - mark.start - (frame->accounted - mark.accounted);
	frame->calls[id]++;
	if (self <= 0.0) return;
	frame->accounted += self;
	frame->ms[id] += self;
	if (self > frame->peak[id]) frame->peak[id] = self;
}

// Keep two neighbours on each side. Emit the preceding frames and the stall
// immediately, then both following frames together after they complete.
#define AP_PROBE_SIDE 2
#define AP_PROBE_ROWS (AP_PROBE_SIDE + 1)
#define AP_PROBE_LINE 640
typedef struct {
	AP_ProbeFrame rows[AP_PROBE_ROWS];
	int current, count, following;
	unsigned serial;
} AP_ProbeWindow;

static inline AP_ProbeFrame *AP_ProbeNext(AP_ProbeWindow *window)
{
	window->current = (window->current + 1) % AP_PROBE_ROWS;
	if (window->count < AP_PROBE_ROWS) window->count++;
	AP_ProbeFrame *frame = &window->rows[window->current];
	memset(frame, 0, sizeof *frame);
	return frame;
}

static inline void AP_ProbeFormat(char *out, size_t cap, const AP_ProbeFrame *frame,
                                  unsigned serial, int offset)
{
	static const char *const names[AP_PROBE_COUNT] = {
		"flip", "draw", "wait", "events", "pump", "refresh", "input", "pad", "howl", "audio"
	};
	int n = snprintf(out, cap, "[AP PERF] detail #%u frame=%+d total=%.2fms self/peak/calls",
	                 serial, offset, frame->total);
	if (n < 0 || (size_t)n >= cap) return;
	size_t used = (size_t)n;
	for (int i = 0; i < AP_PROBE_COUNT; ++i)
	{
		if (!frame->calls[i]) continue;
		n = snprintf(out + used, cap - used, " %s=%.2f/%.2f/%u",
		             names[i], frame->ms[i], frame->peak[i], frame->calls[i]);
		if (n < 0 || (size_t)n >= cap - used) return;
		used += (size_t)n;
	}
	snprintf(out + used, cap - used, "\n");
}

// A second reported stall supersedes any pending follow-up. Its preceding
// frames already cover the intervening samples.
static inline int AP_ProbeFinish(AP_ProbeWindow *window, double total, int report,
                                 char *out, size_t cap)
{
	window->rows[window->current].total = total;
	int end, count;
	if (report)
	{
		window->serial++;
		window->following = AP_PROBE_SIDE;
		end = 0;
		count = window->count;
	}
	else
	{
		if (!window->following || --window->following) return 0;
		end = count = AP_PROBE_SIDE;
	}
	for (int back = count - 1; back >= 0; --back)
	{
		if (!cap) return 0;
		int row = (window->current + AP_PROBE_ROWS - back) % AP_PROBE_ROWS;
		AP_ProbeFormat(out, cap, &window->rows[row], window->serial, end - back);
		size_t len = strlen(out);
		out += len;
		cap -= len;
	}
	return 1;
}

#endif
