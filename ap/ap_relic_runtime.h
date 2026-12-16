#ifndef AP_RELIC_RUNTIME_H
#define AP_RELIC_RUNTIME_H

struct GameTracker;
struct Instance;
struct Driver;

int AP_RelicRuntimePrepare(void);
void AP_RelicRuntimeReset(void);
void AP_RelicRuntimeRegisterHud(struct GameTracker *g);
void AP_RelicRuntimeStart(struct GameTracker *g);
int AP_RelicRuntimeActive(void);
int AP_RelicRuntimeFailed(void);
void AP_RelicRuntimeTick(struct GameTracker *g);
int AP_RelicRuntimeHit(struct GameTracker *g, struct Driver *driver, struct Instance *inst);
int AP_RelicPickupLabel(char *text, int capacity, int value);
int AP_RelicFreezeLabel(char *text, int capacity, int ticks);

#ifdef CTR_INTERNAL
unsigned AP_RelicQuickSaveId(void);
void AP_RelicQuickSaved(unsigned id);
int AP_RelicQuickCanRestore(unsigned id);
void AP_RelicQuickRestore(void);
#endif

#endif
