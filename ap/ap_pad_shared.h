#ifndef AP_PAD_SHARED_H
#define AP_PAD_SHARED_H
// Checks without a pad of their own that a pad can still reach (ap_pad_shared.c).
#include "ap_content_plan.h"
#include "ap_seedcfg.h"

enum { AP_PAD_SHARED_WUMPA, AP_PAD_SHARED_ITEMSANITY, AP_PAD_SHARED_HIT };
#define AP_PAD_SHARED_CHECKS_MAX (1 + 22 + CTR_CFG_HIT_CHARACTER_COUNT + AP_CUSTOM_RACER_MAX)
typedef struct {
	int64_t code;
	int family;
} ap_pad_shared_check;
int AP_ContentPadSharedChecks(const ctr_content_pad *pad, unsigned modes, ap_pad_shared_check *out);
int AP_ContentCupLegSharedChecks(const ctr_content_pad *pad, int leg, ap_pad_shared_check *out);
static inline int AP_ContentCupPadHitDestination(const ctr_content_pad *pad)
{
	return pad->gem_cup ? pad->gem_cup : CTR_CFG_HIT_CONTENT_CUP_DEST + pad->cup_index;
}

#endif
