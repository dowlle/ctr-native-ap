#ifndef AP_RELIC_ART_H
#define AP_RELIC_ART_H

struct Model;
struct Instance;

// Warm up during idle preflight. Unknown or absent disc data cannot supply
// the models. The caller must refuse the race rather than substitute values.
#if defined(CTR_AP) && defined(CTR_CUSTOM_TRACKS)
int AP_RelicArtPrepare(void);
struct Model *AP_RelicArtModel(int value, int warning);
int AP_RelicArtIsFill(const struct Instance *inst);
#else
static inline int AP_RelicArtPrepare(void) { return 0; }
static inline struct Model *AP_RelicArtModel(int value, int warning)
{
	(void)value; (void)warning;
	return 0;
}
static inline int AP_RelicArtIsFill(const struct Instance *inst) { (void)inst; return 0; }
#endif

#endif
