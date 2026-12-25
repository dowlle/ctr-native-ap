#pragma once

#include <common.h>
#include <platform.h>
#include <ap_net.h>
#include <platform/archipelago_card.h>
#include <stdio.h>
#include <stdlib.h>

void AP_LogLine(const char *msg);

// Private AP diagnostic. Keep numeric samples in memory until normal exit:
// Platform_Log flushes each line, which can itself interrupt music. Nested
// timers include callbacks on the main thread only, not the SDL mixer.
enum APStallPhase
{
	AP_STALL_QUEUE,
	AP_STALL_LOAD,
	AP_STALL_CARD,
	AP_STALL_INIT,
	AP_STALL_PRE,
	AP_STALL_LINK,
	AP_STALL_SESSION,
	AP_STALL_REPORTS,
	AP_STALL_HUB,
	AP_STALL_PADS,
	AP_STALL_SETUP,
	AP_STALL_GAME,
	AP_STALL_BOXES,
	AP_STALL_PLATFORM,
	AP_STALL_SCENE,
	AP_STALL_VSYNC,
	AP_STALL_SUBMIT,
	AP_STALL_PRESENT,
	AP_STALL_TAIL,
	AP_STALL_PHASES
};

struct APStallSample
{
	int level, endLevel, frame, state, stage, endStage;
	uint32_t mode, tick, total, gap, vblanks, host, audio, poll, journal;
	uint32_t ms[AP_STALL_PHASES];
	uint32_t net[AP_NET_PHASE_COUNT], writes;
};

static struct
{
	bool active, consecutive;
	uint32_t lastEnd, start, mark, pollStart, journalStart;
	uint32_t netStart[AP_NET_PHASE_COUNT];
	struct APStallSample current;
	struct APStallSample samples[256];
	unsigned count;
} s_apStall;

static void APStall_Flush(void)
{
	const unsigned capacity = len(s_apStall.samples);
	const unsigned first = s_apStall.count > capacity ? s_apStall.count - capacity : 0;
	for (unsigned i = first; i < s_apStall.count; i++)
	{
		const struct APStallSample *s = &s_apStall.samples[i % capacity];
		const uint32_t *ms = s->ms;
		char line[1024];
		snprintf(line, sizeof line,
		         "[AP STALL ms] level=%d end_level=%d frame=%d state=%d stage=%d end_stage=%d mode=%08x "
		         "tick=%u total=%u gap=%u queue=%u load=%u card=%u init=%u pre=%u link=%u "
		         "session=%u reports=%u hub=%u pads=%u setup=%u game=%u boxes=%u platform=%u "
		         "scene=%u vsync=%u submit=%u present=%u tail=%u vblanks=%u nested_host_input=%u nested_audio=%u "
		         "nested_poll=%u nested_journal=%u slot=%u parse=%u scouts=%u items=%u checks=%u "
		         "storage=%u solo_append=%u hosted_record=%u journal_calls=%u\n",
		         s->level, s->endLevel, s->frame, s->state, s->stage, s->endStage, s->mode,
		         s->tick, s->total, s->gap, ms[AP_STALL_QUEUE], ms[AP_STALL_LOAD], ms[AP_STALL_CARD],
		         ms[AP_STALL_INIT], ms[AP_STALL_PRE], ms[AP_STALL_LINK], ms[AP_STALL_SESSION],
		         ms[AP_STALL_REPORTS], ms[AP_STALL_HUB], ms[AP_STALL_PADS], ms[AP_STALL_SETUP],
		         ms[AP_STALL_GAME], ms[AP_STALL_BOXES], ms[AP_STALL_PLATFORM], ms[AP_STALL_SCENE],
		         ms[AP_STALL_VSYNC], ms[AP_STALL_SUBMIT], ms[AP_STALL_PRESENT], ms[AP_STALL_TAIL],
		         s->vblanks, s->host, s->audio, s->poll, s->journal,
		         s->net[AP_NET_CONNECT_SLOT], s->net[AP_NET_PARSE_SLOT], s->net[AP_NET_SCOUT_REPLY],
		         s->net[AP_NET_ITEMS_REPLY], s->net[AP_NET_CHECK_REPLY], s->net[AP_NET_STORAGE_REPLY],
		         s->net[AP_NET_SOLO_APPEND], s->net[AP_NET_HOSTED_RECORD], s->writes);
		AP_LogLine(line);
	}
	s_apStall.count = 0;
}

static void APStall_Net(enum APNetPhase phase, int begin)
{
	if (!s_apStall.active) { return; }
	uint32_t now = Platform_GetTicksMS();
	if (begin) { s_apStall.netStart[phase] = now; }
	else { s_apStall.current.net[phase] += now - s_apStall.netStart[phase]; }
}

static void APStall_Journal(int begin)
{
	if (!s_apStall.active) { return; }
	if (begin)
	{
		s_apStall.current.writes++;
		s_apStall.journalStart = Platform_GetTicksMS();
	}
	else { s_apStall.current.journal += Platform_GetTicksMS() - s_apStall.journalStart; }
}

static void APStall_Poll(bool begin)
{
	if (!s_apStall.active) { return; }
	if (begin) { s_apStall.pollStart = Platform_GetTicksMS(); }
	else { s_apStall.current.poll += Platform_GetTicksMS() - s_apStall.pollStart; }
}

static void APStall_Begin(const struct GameTracker *g)
{
	s_apStall.active = APCard_Active();
	if (!s_apStall.active)
	{
		s_apStall.consecutive = false;
		return;
	}
	s_apStall.start = s_apStall.mark = Platform_GetTicksMS();
	s_apStall.current = (struct APStallSample){
	    .level = g->levelID, .state = sdata->mainGameState, .stage = sdata->Loading.stage, .mode = g->gameMode1,
	    .gap = s_apStall.consecutive ? s_apStall.start - s_apStall.lastEnd : 0,
	};
	s_apStall.consecutive = false;
}

static void APStall_Split(enum APStallPhase phase)
{
	if (!s_apStall.active) { return; }
	uint32_t now = Platform_GetTicksMS();
	s_apStall.current.ms[phase] += now - s_apStall.mark;
	s_apStall.mark = now;
}

static void APStall_End(const struct GameTracker *g)
{
	if (!s_apStall.active) { return; }
	APStall_Split(AP_STALL_TAIL);
	s_apStall.active = false;
	s_apStall.consecutive = true;
	struct APStallSample *s = &s_apStall.current;
	s->tick = s_apStall.lastEnd = s_apStall.mark;
	s->total = s->tick - s_apStall.start + s->gap;
	if (s->total <= 50) { return; }
	s->frame = sdata->frameCounter;
	s->endLevel = g->levelID;
	s->endStage = sdata->Loading.stage;
	// Keep the worst stall per second. A slow load must not suppress a
	// longer first hub frame immediately after it.
	const unsigned capacity = len(s_apStall.samples);
	if (s_apStall.count)
	{
		struct APStallSample *last = &s_apStall.samples[(s_apStall.count - 1) % capacity];
		if (last->tick / 1000 == s->tick / 1000)
		{
			if (last->total < s->total) { *last = *s; }
			return;
		}
	}
	s_apStall.samples[s_apStall.count++ % capacity] = *s;
}
