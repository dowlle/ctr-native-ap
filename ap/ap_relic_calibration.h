#ifndef AP_RELIC_CALIBRATION_H
#define AP_RELIC_CALIBRATION_H
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The report is a strict allowlist. No room, network, player or free-text fields.
// Keep only values, never engine pointers, across a restart or map change.
#ifdef CTR_EXPANDED_AP
#define AP_CALIBRATION_TARGET(ctx, tier) ((ctx)->targets[tier])
#define AP_CALIBRATION_RACER(ctx) ((ctx)->racer)
#define AP_CALIBRATION_RANK(chain) AP_RelicHostRank(chain)
#else
#define AP_CALIBRATION_TARGET(ctx, tier) AP_StandaloneRelicTarget(tier)
#define AP_CALIBRATION_RACER(ctx) data.characterIDs[0]
#define AP_CALIBRATION_RANK(chain) ((chain) ? AP_CapabilityAppliedStatRankFor(chain) : AP_CapabilityAppliedBoostTier())
#endif

typedef struct {
    int restart, consent, active, closed, retail, cortex, laps, fill, targets[3], total, racer;
    int ranks[4], changed, weakened, ticks, frozen, unused, penalty, count;
    int hitTick[127], value[127], overflow, broken, clock;
    int rank, slot[127], raw[127], quarter[127];
    int freezeLeft[6], simulated[6];
    char lev[65], vrm[65];
    ctr_relic_config boxes;
} AP_CalibrationRun;
static AP_CalibrationRun apCalibration;

static void AP_CalibrationHash(char out[65], const char *src)
{
    if (strlen(src) == 64 && strspn(src, "0123456789abcdef") == 64)
        memcpy(out, src, 65);
}

#include <stdarg.h>
typedef struct { char bytes[8192]; size_t used; } AP_ReportBuffer;
static void AP_ReportAppend(AP_ReportBuffer *f, const char *format, ...)
{
    if (f->used >= sizeof f->bytes) return;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(f->bytes + f->used, sizeof f->bytes - f->used, format, args);
    va_end(args);
    f->used = n < 0 ? sizeof f->bytes : f->used + (size_t)n;
}

static int AP_CalibrationWrite(AP_ReportBuffer *f, const AP_CalibrationRun *a, int finished, int result)
{
    AP_ReportAppend(f, "{\"schema\":%d,\"status\":\"%s\",\"retail\":%d,\"cortex\":%d,"
               "\"lev\":\"%s\",\"vrm\":\"%s\",\"laps\":%d,\"fill\":%d,\"racer\":%d,"
               "\"ranks\":[%d,%d,%d,%d],\"ranks_changed\":%d,\"weakened\":%d,"
               "\"targets\":[%d,%d,%d],\"ticks_per_second\":960,"
               "\"driving\":%d,\"frozen\":%d,\"unused_freeze\":%d,\"penalty\":%d,"
               "\"clock\":%d,\"broken\":%d,\"total\":%d,\"missed\":%d,",
            a->boxes.levels ? 2 : 1, finished ? "finish" : a->restart ? "restart" : "interrupted", a->retail, a->cortex, a->lev, a->vrm,
            a->laps, a->fill, a->racer, a->ranks[0], a->ranks[1], a->ranks[2], a->ranks[3],
            a->changed, a->weakened, a->targets[0], a->targets[1], a->targets[2],
            a->ticks, a->frozen, a->unused, a->penalty, a->clock, a->broken,
            a->total, a->total - a->broken);
    if (finished) {
        AP_ReportAppend(f, "\"final\":%d,\"bonus\":%d,\"tiers\":%u,\"margin\":[%d,%d,%d],",
                result, a->clock - result, ap_content_relic_tiers(result, a->targets),
                a->targets[0] - result, a->targets[1] - result, a->targets[2] - result);
    }
    const ctr_relic_config *b = &a->boxes;
    if (b->levels) {
        AP_ReportAppend(f, "\"crate_level\":%d,\"crate_max\":%d,\"simulated_clock\":[", a->rank, b->levels);
        for (int k = 0; k <= 5; ++k)
            AP_ReportAppend(f, "%s%d", k ? "," : "", a->simulated[k]);
        AP_ReportAppend(f, "],");
    }
    AP_ReportAppend(f, "\"mode\":%d,\"behavior\":%d,\"interval_ms\":[%d,%d,%d],"
               "\"balanced\":%d,\"weights\":[", b->mode, b->behavior, b->interval_ms,
            b->min_ms, b->max_ms, b->track_balanced);
    for (int i = 0; i < 21; ++i) AP_ReportAppend(f, "%s%d", i ? "," : "", b->weights[i]);
    AP_ReportAppend(f, "],\"incomplete_hits\":%d,\"hits\":[", a->overflow || a->count != a->broken);
    for (int i = 0; i < a->count; ++i)
        if (b->levels)
            AP_ReportAppend(f, "%s[%d,%d,%d,%d,%d]", i ? "," : "", a->hitTick[i], a->value[i],
                            a->slot[i], a->raw[i], a->quarter[i]);
        else
            AP_ReportAppend(f, "%s[%d,%d]", i ? "," : "", a->hitTick[i], a->value[i]);
    AP_ReportAppend(f, "]}\n");
    return f->used < sizeof f->bytes;
}

static void AP_CalibrationHit(int value)
{
    AP_CalibrationRun *a = &apCalibration;
    if (!a->active) return;
    if (value < 0) a->penalty += -value * 960;
    if (a->count >= 127) { a->overflow = 1; return; }
    a->hitTick[a->count] = a->ticks;
    if (a->boxes.levels) {
        int i = apRelicRun.last;
        if (i < 0 || i >= apRelicRun.count) { a->overflow = 1; return; }
        a->slot[a->count] = i;
        int raw = a->raw[a->count] = apRelicRun.boxes[i].cycle.value;
        int q = a->quarter[a->count] = apRelicRun.boxes[i].quarter;
        for (int k = 0; k <= 5; ++k) {
            int reward = ctr_relic_reward(raw, q, k);
            if (reward > 0) a->freezeLeft[k] += reward * 960;
            else a->simulated[k] -= reward * 960;
        }
    }
    a->value[a->count++] = value;
}

static void AP_CalibrationClock(struct GameTracker *g)
{
    AP_CalibrationRun *a = &apCalibration;
    struct Driver *d = g->drivers[0];
    if (a->closed || !d || (g->gameMode1 & (END_OF_RACE | PAUSE_ALL)) ||
        !(g->gameMode1 & ADVENTURE_MODE) || (d->actionsFlagSet & ACTION_BOT) ||
        sdata->Loading.stage != LOAD_IDLE) return;
    if (!a->active) {
#ifdef CTR_EXPANDED_AP
        const AP_RelicRaceContext *ctx = AP_RelicHostRace(g);
        if (!ctx || !ctr_cfg_active()) return;
        const ctr_content_pad *p = ctx->pad;
        if (!p || AP_RelicRuntimeFailed()) return;
#else
        const struct CustomTrackRaceContext *ctx = CustomTrack_StandaloneContext(g->levelID);
        if (!ctx || ctx->mode != AP_CONTENT_MODE_RELIC || !ctr_cfg_active()) return;
        const ctr_content_pad *p = AP_StandaloneRoutePad(ctx);
        if (!p || AP_RelicRuntimeFailed() || AP_TrackFillFailed(g)) return;
#endif
        if (getenv("CTR_DISABLE_RELIC_REPORT")) { a->closed = 1; return; }
#if defined(CTR_AP_LAP_UPLOAD) || defined(CTR_EXPANDED_AP)
        a->consent = apShareRelics;
#endif
        a->retail = p->retail_id;
        a->cortex = p->cortex;
        if (p->retail_id < 0 && !p->cortex) {
            const ctr_content_package *pkg = ap_content_plan_package(p->package_index);
            if (!pkg) return;
            AP_CalibrationHash(a->lev, pkg->has_relic_files ? pkg->relic_lev_sha256 : pkg->lev_sha256);
            AP_CalibrationHash(a->vrm, pkg->has_relic_files ? pkg->relic_vrm_sha256 : pkg->vrm_sha256);
        }
        a->fill = AP_TrackFillRaceActive(g);
        a->laps = ctx->laps;
        a->total = g->timeCratesInLEV;
        a->racer = AP_CALIBRATION_RACER(ctx);
        for (int i = 0; i < 3; ++i) a->targets[i] = AP_CALIBRATION_TARGET(ctx, i);
        if (AP_RelicRuntimeActive()) {
            a->boxes = apRelicSettings;
            a->rank = apRelicRun.rank;
        }
    }
    for (int i = 0; i < 4; ++i) {
        int rank = AP_CALIBRATION_RANK(i);
        if (!a->active) a->ranks[i] = rank;
        else if (rank != a->ranks[i]) a->changed = 1;
    }
    a->active = 1;
    a->weakened |= !!AP_TrapWeakenedActive(d);
    a->ticks += g->elapsedTimeMS;
    // Same driving and pickups at all six ranks. Consume a whole freeze
    // frame even when the remaining freeze is shorter than the frame.
    if (a->boxes.levels) for (int k = 0; k <= 5; ++k) {
        if (a->freezeLeft[k] > 0) a->freezeLeft[k] -= g->elapsedTimeMS;
        else a->simulated[k] += g->elapsedTimeMS;
        if (a->freezeLeft[k] < 0) a->freezeLeft[k] = 0;
    }
    // The engine freezes the whole crossing frame even when fewer ticks remain.
    if (g->frozenTimeRemaining > 0) a->frozen += g->elapsedTimeMS;
    a->unused = g->frozenTimeRemaining;
    a->clock = d->timeElapsedInRace;
    a->broken = d->numTimeCrates;
}

static void AP_CalibrationEnd(int finished, int finalTime)
{
    AP_CalibrationRun *a = &apCalibration;
    if (a->active) {
        if (finished) {
            struct GameTracker *g = sdata->gGT;
            a->clock = g->drivers[0]->timeElapsedInRace;
            a->broken = g->drivers[0]->numTimeCrates;
            a->unused = g->frozenTimeRemaining;
        }
        AP_ReportBuffer row = {0};
        int valid = AP_CalibrationWrite(&row, a, finished, finalTime);
#if defined(CTR_AP_LAP_UPLOAD) || defined(CTR_EXPANDED_AP)
        if (valid && a->consent && apShareRelics)
            AP_ContributeRelic(row.bytes, row.used);
#endif
#ifndef CTR_EXPANDED_AP
        // The playtest file. Expanded keeps an attempt only to share it.
        FILE *f = valid ? fopen(a->boxes.levels ? "relic-calibration-v2.jsonl" : "relic-calibration-v1.jsonl", "ab") : NULL;
        int ok = f && fwrite(row.bytes, 1, row.used, f) == row.used;
        if (f && fclose(f)) ok = 0;
        if (!ok) AP_LogLine("[Relic] Local calibration report could not be saved.\n");
#endif
    }
    memset(a, 0, sizeof *a);
    a->closed = finished;
}

static void AP_CalibrationRestart(void)
{
    apCalibration.restart = 1;
    AP_CalibrationEnd(0, 0);
}

static void AP_CalibrationRestore(void)
{
    // A resumed clock lacks the first part of the driving and pickup timeline.
    AP_CalibrationEnd(0, 0);
    apCalibration.closed = 1;
}
#endif
