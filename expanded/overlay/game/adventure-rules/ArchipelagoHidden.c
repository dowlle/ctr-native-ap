// Part of ArchipelagoSession.c. Hidden Mode: the room lists the shuffled pads,
// garages and cup legs it keeps secret, and the player finds each by racing
// there. What was found is kept in the room (ap_discovery.h).
#include "ArchipelagoHub.h"
#include <ap_discovery.h>

#define HOST_HIDDEN_TITLE "??????" // as Expanded names a hidden pad

// `node` is a physical pad, or AP_CONTENT_GARAGE_CUP_PAD + garage.
static bool HostHiddenNode(int node)
{
	const ctr_content_hidden *hidden = ap_content_plan_hidden();
	const int garage = node - AP_CONTENT_GARAGE_CUP_PAD;
	const bool listed = garage >= 0 ? garage < (int)len(hidden->garage) && hidden->garage[garage]
	                                : node >= 0 && node < (int)len(hidden->pad) && hidden->pad[node];
	return listed && !ap_net_discovered(AP_DiscoveryNode(node));
}

// `leg` counts from 1. Leg 0 is the cup itself.
static bool HostHiddenLeg(int node, int leg)
{
	const ctr_content_hidden *hidden = ap_content_plan_hidden();
	const int garage = node - AP_CONTENT_GARAGE_CUP_PAD;
	const bool listed = garage >= 0 ? garage < (int)len(hidden->garage_leg) && hidden->garage_leg[garage]
	                                : node >= 0 && node < (int)len(hidden->leg) && hidden->leg[node];
	return listed && leg > 0 && !ap_net_discovered(AP_DiscoveryLeg(node, leg));
}

static void HostFoundNode(int node)
{
	if (HostHiddenNode(node)) { ap_net_discover(AP_DiscoveryNode(node)); }
}

static void HostFoundLeg(int node, int leg)
{
	if (HostHiddenLeg(node, leg)) { ap_net_discover(AP_DiscoveryLeg(node, leg)); }
}

// Whether naming this check at this place would give the place away. A cup's
// check stays secret while every leg here that can pay it is.
bool APHidden_Check(int node, int64_t code)
{
	if (HostHiddenNode(node)) { return true; }
	bool legs = false;
	for (int leg = 1; leg <= AP_CONTENT_CUP_LEGS; ++leg) { legs = legs || HostHiddenLeg(node, leg); }
	if (!legs) { return false; }
	int count;
	const ctr_tracker_route *routes = ap_content_plan_routes(code, &count);
	for (int i = 0; i < count; ++i)
	{
		if (routes[i].node == node && !HostHiddenLeg(node, routes[i].leg)) { return false; }
	}
	return true;
}

// "??????: Trophy Race". A check's name ends in what to do, after the track.
static const char *HostHiddenCheck(const char *title)
{
	static char line[192];
	const char *what = NULL;
	for (const char *at = title; at && (at = strstr(at, ": ")) != NULL; at += 2) { what = at; }
	snprintf(line, sizeof(line), "%s", what ? HOST_HIDDEN_TITLE : "HIDDEN CHECK");
	if (what) { snprintf(line, sizeof(line), HOST_HIDDEN_TITLE "%s", what); }
	return line;
}
