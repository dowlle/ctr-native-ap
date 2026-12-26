#pragma once

#include "../RenderBucket/RenderPose.h"
#if defined(CTR_EXPANDED_AP)
#include "../adventure-rules/ArchipelagoSanity.h"
#endif

struct SceneModel
{
	struct Instance instance;
	struct InstDrawPerPlayer views[len(((struct GameTracker *)0)->pushBuffer)];
	struct RenderPose pose;
#if defined(CTR_EXPANDED_AP)
	int pickupTint;
#endif
};
CTR_STATIC_ASSERT(offsetof(struct SceneModel, instance) == 0);
CTR_STATIC_ASSERT(offsetof(struct SceneModel, views) == sizeof(struct Instance));

static inline void SceneModel_CopyInstance(struct SceneModel *model, struct Instance *source)
{
	model->instance = *source;
#if defined(CTR_EXPANDED_AP)
	// AP keys pickups by the live instance address. The redraw copy has
	// a different address, so resolve its colour before drawing the copy.
	model->pickupTint = ArchipelagoSanity_Tint(source);
#endif
}

#if defined(CTR_EXPANDED_AP)
static inline int SceneModel_PickupTint(struct Instance *inst, bool sample)
{
	// Only SceneRedraw queues samples, always from SceneModel's first member.
	return sample ? ((struct SceneModel *)inst)->pickupTint : ArchipelagoSanity_Tint(inst);
}
#endif
