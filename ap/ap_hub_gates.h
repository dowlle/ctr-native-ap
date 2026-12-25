#ifndef AP_HUB_GATES_H
#define AP_HUB_GATES_H
/* Hub gates with a drawn price (0.4.0, `hub_gates_v1`). The four gates use the
 * bits the door history records. A room without drawn prices has `present` 0
 * and asks the Keys of ap_pad_activity_logic.h. */
#include "ap_pad_activity_logic.h"

enum
{
	AP_GATE_VALLEY = 1,  /* N. Sanity Beach to Gemstone Valley and The Lost Ruins */
	AP_GATE_GLACIER = 2, /* Glacier Park, by either of its doors */
	AP_GATE_CITADEL = 4, /* Glacier Park to Citadel City */
	AP_GATE_CUPS = 8,    /* Gemstone Valley to the Cups Room */
	AP_GATE_COUNT = 4
};

/* `mask` counts the AP_IDX_* items the gate takes together. */
typedef struct AP_HubGate { unsigned mask; int count; } AP_HubGate;
typedef struct AP_HubGates { int present; AP_HubGate gate[AP_GATE_COUNT]; } AP_HubGates;

/* The gates on the way to a pad or garage. `hub` counts from Gemstone Valley. */
static inline unsigned AP_GateRoute(int hub, int physicalPad)
{
	static const unsigned route[5] = {AP_GATE_VALLEY, 0, AP_GATE_VALLEY, AP_GATE_GLACIER, AP_GATE_GLACIER | AP_GATE_CITADEL};
	if (physicalPad >= 100 && physicalPad < 105)
		return AP_GATE_VALLEY | AP_GATE_CUPS;
	return hub >= 0 && hub < 5 ? route[hub] : 0;
}

static inline int AP_GateOwned(const AP_HubGate *gate, const int *counts)
{
	int i, owned = 0;
	for (i = 0; i < 15; i++)
		if (gate->mask & (1u << i))
			owned += counts[i];
	return owned;
}

static inline int AP_GateMet(const AP_HubGate *gate, const int *counts)
{
	return AP_GateOwned(gate, counts) >= gate->count;
}

/* May the player drive there? */
static inline int AP_HubOpen(const AP_HubGates *gates, int hub, int physicalPad, const int *counts)
{
	const unsigned route = AP_GateRoute(hub, physicalPad);
	int i;
	if (hub < 0 || hub >= 5)
		return 0;
	if (!gates->present)
		return counts[14] >= AP_PadActivityHubKeys(hub, physicalPad);
	for (i = 0; i < AP_GATE_COUNT; i++)
		if (route & (1u << i) && !AP_GateMet(&gates->gate[i], counts))
			return 0;
	return 1;
}

#endif
