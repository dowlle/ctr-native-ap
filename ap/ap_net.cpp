// Archipelago networking for CTR-Native.
//
// Compiled as an isolated C++17 static library (see the CTR_AP block in
// CMakeLists.txt) and called from the C unity build (ap_hooks.c) through the C
// API in ap_net.h. Supports ws:// and wss:// (TLS) with permessage-deflate
// compression; the transport is picked from the URI scheme, so the caller only
// varies the uri passed to ap_net_init(). Schema validation stays disabled
// (AP_NO_SCHEMA). TLS uses OpenSSL; compression uses zlib.
//
// apclientpp's poll() is single-threaded: handlers fire inline during the
// ap_net_poll() call on the game thread, so no locking is needed around the
// shared item queue.

#include "apclient.hpp" // pulls wswrap + websocketpp + asio + nlohmann/json
#include "ap_net.h"
#include "ap_retry_budget.h" // bounded pre-connect reconnect budget (pure logic)
#include "ap_received_batch_logic.h"
#include "ap_seedcfg.h"   // ap_seedcfg_parse_json() -- per-seed slot_data (Phase 2)
#include "ap_content_plan.h"
#if defined(CTR_EXPANDED_AP)
#include "ap_expanded_venue.h"
#include "ap_arena_content.h"
#include "ap_expanded_support.hpp"
#endif
#include "ap_seed_refusal.hpp"
#include "ap_locations.h" // AP_LOCATION_TABLE -- the 99 CTR codes to scout on connect
#include "ap_box_map.h"   // AP_BOX_CODE_BASE / AP_BOX_LOCATION_COUNT -- the #109 block
#include "ap_held_checks.h"
#include "ap_hosted_journal.hpp"
#include "ap_door_history.h"
#include "ap_fxmarker_logic.h" // AP_FXM_STORE_* states for the #299 effect markers
#include "ap_oxide_scene_seen.h" // #377 once-per-seed Final Challenge scene flag
#include "ap_boss_door_scene_seen.h" // #377 once-per-hub boss-door scene flag
#include "ap_boss_won_flags.h" // #458 personally won boss races and Oxide's Challenge
#include "ap_wumpa_ledger.h" // #249 Wumpa Shop wallet
#include "ap_pad_hint_latch.h" // #124 Pad Approach Hints
#include "ap_pad_hints_logic.h"
#include "ap_discovery.h"
#include "ap_hit_policy.h" // AP_HitFallbackConflictPure -- the block schema 3 check
#include "ap_win_logic.h" // AP_WinStakesIdentHash: full-name identity for the race stakes latch
#include "ap_deathlink_inbox.h" // inbound DeathLink bounces until the game thread drains them
#include "ap_stat_select_logic.h" // AP_StatSel_ValueOk: the stored rank selection bound
#include "ap_solo_logic.hpp" // #89 solo check journal parse and resend set

#include <chrono>
#include <algorithm>
#include <limits>
#include <tuple>
#include <random>

static APDoorHistory g_doors;
static unsigned g_doors_sent = 0;
static void ap_doors_flush();
static APOxideSceneSeen g_oxide_scene;
static void ap_oxide_scene_flush();
static APBossDoorSceneSeen g_boss_door_scene;
static void ap_boss_door_scene_flush();
static APBossWonFlags g_boss_won;
// Keep the v1 boss mask readable for older clients. A collected location
// is never evidence of a personal Final Challenge win.
static APSceneSeenFlags g_final_won("ctr_final_won_v1", 1);
static std::string g_goal_key;
static int g_slot_goal = -1;
static bool g_goal_cleanup;

static void ap_goal_status(const nlohmann::json &value)
{
	// Older AP servers may not implement the read-only status key. A missing
	// status lets a locally verified completion send its usual StatusUpdate.
	if (value == static_cast<int>(APClient::ClientStatus::GOAL)) { g_slot_goal = 1; }
	else if (g_slot_goal < 0) { g_slot_goal = 0; }
}

static void ap_boss_won_flush();
static APWumpaLedger g_wumpa;
static APDiscovery g_discovery; // Hidden Mode: the places found
static void ap_discovery_flush();
static APPadHintLatch g_pad_hints; // #124: codes already hinted by pad approach
// This read-only snapshot is independent of the pad hint latch. Both Get
// and SetReply deliver the complete server set, in no guaranteed order.
struct APStoredHint {
	int finder, recipient;
	int64_t location, item;
	bool found;
};
static std::string g_hint_key;
static std::vector<APStoredHint> g_hints;
static int g_hint_state = AP_HINTS_UNAVAILABLE;

static void ap_replace_hints(const nlohmann::json &value)
{
	g_hints.clear();
	g_hint_state = AP_HINTS_UNAVAILABLE;
	if (!value.is_array() || value.size() > 65536) return;
	std::vector<APStoredHint> rows;
	rows.reserve(value.size());
	auto integer = [](const nlohmann::json &v) {
		return v.is_number_integer() && (!v.is_number_unsigned() ||
		       v.get<uint64_t>() <= (uint64_t)std::numeric_limits<int64_t>::max());
	};
	for (const auto &h : value) {
		for (const char *name : {"finding_player", "receiving_player", "location", "item"})
			if (!h.contains(name) || !integer(h[name])) return;
		if (!h.contains("found") || !h["found"].is_boolean()) return;
		int64_t finder = h["finding_player"], recipient = h["receiving_player"];
		if (finder < 0 || recipient < 0 || finder > INT32_MAX || recipient > INT32_MAX) return;
		rows.push_back({(int)finder, (int)recipient, h["location"].get<int64_t>(),
		                h["item"].get<int64_t>(), h["found"].get<bool>()});
	}
	std::sort(rows.begin(), rows.end(), [](const APStoredHint &a, const APStoredHint &b) {
		return std::tie(a.found, a.finder, a.location, a.recipient, a.item) <
		       std::tie(b.found, b.finder, b.location, b.recipient, b.item);
	});
	g_hints.swap(rows);
	g_hint_state = (int)g_hints.size();
}
static void ap_wumpa_flush();
static void ap_wumpa_resend_paid();
static unsigned ap_boss_won_migration_bits();

// #299: room-scoped one-shot effect markers. Keys are per team+slot inside the
// room's own DataStorage, so a fresh room of the same seed starts with them
// absent. The game side (ap_hooks.c, ap_turbogrant.c) owns the rules.
struct APFxStore
{
	const char *prefix;
	std::string key;
	int         state; // AP_FXM_STORE_*
	long long   value;
	unsigned    rev;
};
static APFxStore g_fx_store[AP_NET_FX_COUNT] = {
	{"ctr_fx_", "", AP_FXM_STORE_PENDING, 0, 0},
	{"ctr_turbo_fired_", "", AP_FXM_STORE_PENDING, 0, 0},
	{"ctr_reserve_spent_", "", AP_FXM_STORE_PENDING, 0, 0},
};
static void ap_fx_store_clear()
{
	for (auto &s : g_fx_store)
	{
		s.key.clear();
		s.state = AP_FXM_STORE_PENDING;
		s.value = 0;
		s.rev++;
	}
}

#include <deque>
#include <vector>
#include <algorithm>
#include <cctype>
#include <list>
#include <string>
#include <set>
#include <map>
#include <unordered_map>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <ctime>

#ifndef _WIN32
#include <openssl/x509.h> // X509_get_default_cert_file/dir: the compiled-in OPENSSLDIR
#include <unistd.h>       // access(): the overflow-free existence test, see below
#include <dirent.h>
#endif

// ctr-ap.log shim from ap_hooks (resolved at final link). Connection-health
// events must reach the persistent log, not just stderr: the Steam launch
// path does not capture stderr, and support bundles read ctr-ap.log (#103).
extern "C" void AP_LogLine(const char *msg);

#if defined(CTR_EXPANDED_AP)
// Trace only the seven arena wins, never the individual pickup stream.
static void ap_log_arena_check(const char *phase, int64_t code)
{
	for (int level = 18; level <= 24; ++level)
	{
		if (code != AP_ArenaCompletionCode(level)) continue;
		char line[100];
		std::snprintf(line, sizeof line, "[AP TRACE] arena %s level=%d location=%lld\n", phase, level, (long long)code);
		AP_LogLine(line);
		break;
	}
}
#endif

static APClient            *g_ap = nullptr;

// #376: apclientpp returns get_checked_locations()/get_missing_locations() BY
// VALUE (apclient.hpp), so binding a const reference to either one still copies
// and frees the whole set on every call. The hub warp pads ask "does this box
// location exist / is it checked" hundreds of times per frame, which made that
// copy the dominant per-frame cost on long seeds. These two sets are our own
// snapshot of the library's state. They are refreshed lazily, on the first read
// after ap_locs_invalidate(), and never per probe. Every change to the library's
// sets goes through a point that invalidates: a new or deleted client, the
// slot-connected handler (Connected packet replaces both sets), our own
// solo sends, and the location-checked handler (RoomUpdate). A hosted send
// updates our overlay directly until the server confirms the code. Nothing
// else writes them (apclient.hpp _checkedLocations/_missingLocations).
static std::set<int64_t>     g_locs_chk;
static std::set<int64_t>     g_locs_miss;
static APHostedJournal       g_hosted_journal;
extern "C" void ap_net_set_save_card_directory(const char *directory)
{
	if (directory && *directory)
		g_hosted_journal.setCardDirectory(directory);
}
// Keep the game's existing immediate checked-state feedback while retaining
// the transport's authoritative set for pruning the persisted queue.
static std::set<int64_t>     g_sent_unconfirmed;
static bool                  g_locs_stale = true;

static unsigned              g_locs_revision = 0;
static unsigned              g_send_attempts = 0;
static void (*g_journal_timer)(int) = nullptr;
#ifdef CTR_EXPANDED_AP
static void (*g_phase_timer)(APNetPhase, int) = nullptr;
extern "C" void ap_net_set_phase_timer(void (*timer)(APNetPhase, int)) { g_phase_timer = timer; }
// A handler may refuse a room or throw during parsing. Always close its timer.
struct NetPhaseScope {
	const APNetPhase phase;
	explicit NetPhaseScope(APNetPhase p) : phase(p) { if (g_phase_timer) { g_phase_timer(phase, 1); } }
	~NetPhaseScope() { if (g_phase_timer) { g_phase_timer(phase, 0); } }
};
#define AP_TIME_NET_PHASE(name, phase) NetPhaseScope name(phase)
#else
#define AP_TIME_NET_PHASE(name, phase)
#endif

// Bound outstanding timings even when a server never echoes a check.
// Hosted rooms report RoomUpdate. Solo can mark locations locally and
// instead provides ReceivedItems for checks returning to this player.
static void (*g_response_timer)(double) = nullptr;
static struct CheckTiming
{
	int64_t code;
	std::chrono::steady_clock::time_point start;
} g_check_started[256];
static unsigned g_check_next;

static void ap_reset_timings()
{
	for (auto &entry : g_check_started) entry.code = 0;
	g_check_next = 0;
}

static void ap_measure_send(int64_t code)
{
	if (!g_response_timer || code <= 0) return;
	for (const auto &entry : g_check_started)
		if (entry.code == code) return;
	g_check_started[g_check_next] = {code, std::chrono::steady_clock::now()};
	g_check_next = (g_check_next + 1) % 256;
}

extern "C" void ap_net_set_response_timer(void (*timer)(double))
{
	g_response_timer = timer;
	ap_reset_timings();
}

static void ap_measure_response(int64_t code)
{
	if (!g_response_timer || code <= 0) return;
	for (auto &entry : g_check_started)
	{
		if (entry.code != code) continue;
		entry.code = 0;
		g_response_timer(std::chrono::duration<double, std::milli>(
		    std::chrono::steady_clock::now() - entry.start).count());
		return;
	}
}

extern "C" unsigned ap_net_send_attempts(void) { return g_send_attempts; }
extern "C" void ap_net_set_journal_timer(void (*timer)(int)) { g_journal_timer = timer; }

static void ap_locs_invalidate(void)
{
	g_locs_stale = true;
	g_locs_revision++;
}

// Moves with every change to the checked sets, including a RoomUpdate from the
// server that no local event announces (A3-37: the pad's logic look reads it).
extern "C" unsigned ap_net_locations_revision(void)
{
	return g_locs_revision;
}

// Only called with g_ap non-null; the public readers keep their own
// g_rejected / !g_ap admission guard in front of it.
static void ap_locs_refresh(void)
{
	if (!g_locs_stale)
		return;
	g_locs_chk = g_ap->get_checked_locations();
	g_locs_miss = g_ap->get_missing_locations();
	for (int64_t code : g_sent_unconfirmed)
	{
		g_locs_chk.insert(code);
		g_locs_miss.erase(code);
	}
	g_locs_stale = false;
}
static std::deque<long long> g_items;        // received item ids, drained by the game
static std::deque<int>       g_items_player; // parallel: sending player slot
static std::deque<long long> g_items_index;  // parallel: server ReceivedItems index
static std::deque<long long> g_items_location; // parallel: source location (<=0 = starting inv)
static std::deque<unsigned>  g_items_flags;  // parallel: NetworkItem.flags (#195 feed colours)

// Metadata of the most recent ap_net_drain_items() batch, positionally aligned
// with its output and valid until the next drain. Lets the hub item feed resolve
// each drained item's sender + server index without changing the drain signature
// (the shared item-id drain loop in ap_hooks stays a plain both-add seam).
static int       g_recv_batch_player[64];
static long long g_recv_batch_index[64];
static long long g_recv_batch_location[64]; // #85: source location for foreign classifier
static unsigned  g_recv_batch_flags[64];    // #195: NetworkItem.flags for feed colours
static int       g_recv_batch_n = 0;
static std::string           g_slot;
static std::string           g_password;
static bool                  g_connected = false;
static bool                  g_hold_checks = false; // see ap_net_hold_checks

// Coarse status + last refusal reason for the in-game connection manager (read
// through ap_net_status / ap_net_last_error). Maintained entirely from the socket
// / slot handlers below so it needs no apclientpp State enum names.
static int                   g_status = AP_NET_STATUS_IDLE;
static std::string           g_last_error;

// Issue #146: the status could only ever leave CONNECTING towards CONNECTED or a
// slot refusal, so an unreachable host, a wrong port, a firewall/DNS problem or a
// server that is not up yet all rendered as an indefinite "Connecting...". Count
// failed connect attempts; past the threshold the status names the host it cannot
// reach. apclientpp keeps retrying exactly as before -- only the message changes.
//
// The count comes from the socket ERROR handler, not the disconnect handler: a
// connect that never opens leaves apclientpp in SOCKET_CONNECTING, and its
// onclose() only calls the disconnect handler from a state past that, so a
// refused or unroutable host fires the error handler alone. Cleared whenever the
// socket does come up, on a slot connect, and on fresh connect parameters.
// Attempts back off 1.5s / 3s / 6s / ... (capped at 15s), so three failures is
// at least nine seconds of trying before the line changes -- longer when the
// attempts themselves have to time out rather than being refused outright.
//
// 2026-08-30 ruling (bounded automatic reconnect): while the current client run
// has never reached SLOT_CONNECTED (startup or a manual dial), the same
// AP_NET_UNREACHABLE_FAILS boundary is now a hard retry BUDGET, not a message
// toggle. The budgeted failures are each logged once, the terminal one emits a
// single summary line, and the client is torn down after the poll that burns the
// last attempt so no fourth attempt is ever made. The pure state machine lives in
// ap_retry_budget.h (driven by tools/test-retry-budget.cpp); g_stop_pending is
// the deferred-teardown flag set inside the socket-error handler and consumed by
// ap_net_poll() after g_ap->poll() returns (deleting g_ap from inside its own
// callback is unsafe). Once the run HAS connected, a later drop keeps the old
// background recovery (status UNREACHABLE, still retrying) so a player mid-seed
// is not stranded; only the message changes.
static const int             AP_NET_UNREACHABLE_FAILS = 3;
static APRetryBudget         g_retry(AP_NET_UNREACHABLE_FAILS);
static bool                  g_stop_pending = false; // deferred retry-stop teardown
static std::string           g_host;
static std::string           g_room_endpoint;
static std::string           g_feed_room_key;
static uint64_t              g_feed_room_instance;
static bool                  g_feed_room_known;

// Seed admission (ticket 05). A slot_data the parser refuses (a REQUIRED block
// absent/contradictory/malformed/unknown) must never activate: no door storage,
// no held-check send, no scout, no item application. g_rejected latches the
// refusal until a manual reconnect (ap_net_shutdown/init clear it) so a stale
// APClient state cannot read as connected. g_reject_stop_pending defers the
// teardown to after g_ap->poll() returns -- deleting g_ap from inside its own
// slot-connected callback is unsafe.
static bool                  g_rejected = false;
static void ap_solo_journal_resend(const std::string &seed); // #89, defined below
static std::string g_solo_journal_path; // #89 solo check journal (see ap_net_set_check_journal)
static int (*g_solo_session)(void) = nullptr; // #89 is a solo session running: no DeathLink on the wire
static bool ap_net_in_solo_session(void) { return g_solo_session && g_solo_session(); }
static std::string g_solo_journal_seed;
static bool                  g_reject_stop_pending = false;

// "ws://host:port/path" -> "host". The connection menu's uri row already carries
// the full address, and the status row it shares only has room for a short host,
// so scheme, port and path are dropped here. Carries apclientpp's own uri caveat:
// a bare (bracket-less) IPv6 literal is mangled by the port strip.
static std::string ap_net_host_of(const std::string &uri)
{
	std::string h = uri;
	const auto scheme = h.find("://");
	if (scheme != std::string::npos)
		h.erase(0, scheme + 3);
	const auto slash = h.find('/');
	if (slash != std::string::npos)
		h.erase(slash);
	const auto colon = h.rfind(':');
	if (colon != std::string::npos)
		h.erase(colon);
	return h;
}

static std::string ap_net_endpoint_of(const std::string &uri)
{
	std::string endpoint = uri.empty() ? "localhost" : uri;
	const auto scheme = endpoint.find("://");
	if (scheme != std::string::npos)
		endpoint.erase(0, scheme + 3);
	while (!endpoint.empty() && endpoint.back() == '/')
		endpoint.pop_back();
	std::transform(endpoint.begin(), endpoint.end(), endpoint.begin(),
	               [](unsigned char c) { return (char)std::tolower(c); });
	for (char &c : endpoint)
		if (c == '\t' || c == '\r' || c == '\n')
			c = '_';
	return endpoint;
}

// DataStorage belongs to the saved room. A new server using the same seed
// and address gets a new token. Atomic Set with a default and no operations
// creates the token once, even if two clients connect to the slot together.
static void ap_net_feed_room_connect(int team, int slot)
{
	g_feed_room_key = "ctr_feed_room_v1:" + std::to_string(team) + "_" + std::to_string(slot);
	g_feed_room_instance = 0;
	g_feed_room_known = false;
	uint64_t token = std::chrono::system_clock::now().time_since_epoch().count();
	try {
		std::random_device entropy;
		token ^= (uint64_t(entropy()) << 32) ^ entropy();
	} catch (...) {
		// The clock still gives a room token if the OS RNG is unavailable.
	}
	g_ap->Set(g_feed_room_key, token ? token : 1, true, {});
}

// Set true on every fresh slot-connect (new seed, reconnect, or server switch).
// ap_hooks polls it via ap_net_take_recv_reset() and zeroes its received-item
// tallies before draining, so counts rebuild from the server's authoritative
// ReceivedItems list (resent from index 0 on connect) instead of accumulating on
// top of a previous connection's items. Keyed on the connect event, NOT on
// items_received, so it also fires when the new slot has zero received items.
static bool                  g_recv_reset = false;

// Reward-glow / pad-state support: scouted item placed at each CTR location,
// keyed by AP location_code. Filled by the LocationInfo handler after the
// LocationScouts sent on slot-connect. The warp-pad render reads this to show
// the actual reward in each pad's glow (own CTR item -> its model; foreign item
// -> an "AP" marker). Checked-state is read live from apclientpp instead
// (get_checked_locations), so it needs no separate store here.
static std::unordered_map<int64_t, APClient::NetworkItem> g_scouts;

// True once the connect-time LocationScouts reply has been fully processed (issue
// #85). The server answers a LocationScouts request with exactly one LocationInfo,
// so a single reply completes the cache. ap_net_scouts_ready returns this instead
// of the weaker "cache non-empty" predicate: the verifier now banks own items from
// the scout cache, so reasoning over a partially-filled cache would drop banked
// items. Set in the location_info handler; cleared on slot-connect and shutdown.
static bool g_scouts_done = false;

// Legacy solo verifier only (#85). Expanded tracks outgoing checks with
// g_sent_unconfirmed instead. An item received from a different world can
// have the same location number and tells us nothing about our own send.
// Cleared on slot-connect and shutdown.
static std::set<int64_t> g_pending_checks;

// #188: locations earned while the client could not send (not yet connected, or
// the guarded LocationChecks call itself threw over a dying socket). Since #707
// it also keeps every check that WAS sent, because a send into a socket whose
// network is already gone succeeds locally and is lost; the connect flush drops
// whatever the server reports as checked and sends the rest again. Deliberately
// NOT cleared on slot-connect/shutdown like g_pending_checks above -- these are
// the opposite lifecycle: they must SURVIVE a disconnect and flush on the next
// successful slot-connect. A std::set dedupes a location that re-fires its grant
// path on every frame while offline (the callers already guard on
// ap_net_location_checked, but that reflects server-confirmed state, which never
// advances while offline) down to one resend, matching the server's own
// idempotent LocationChecks handling (requirement 2 of the issue).
static APHeldChecks g_held_checks;
#ifdef CTR_EXPANDED_AP
// Pin the first admitted room until the player explicitly leaves the slot.
static uint64_t g_attached_room;
static uint64_t g_other_room;
extern "C" unsigned long long ap_net_other_room(void) { return g_other_room; }
static ap_net_venue_verifier g_verify_venue;
extern "C" void ap_net_set_venue_verifier(ap_net_venue_verifier verify)
{
	if (!g_connected) g_verify_venue = verify;
}
extern "C" void ap_net_expect_room(unsigned long long room)
{
	if (!g_connected && !g_attached_room)
	{
		g_attached_room = room;
	}
}
#endif

static bool ap_net_try_send_location(int64_t code);

// AI-difficulty option sync. g_diff_value caches the last value learned from the
// server (slot_data default seed, a Get reply, or a SetNotify update); g_diff_known
// gates it. Cleared on shutdown/reconnect so a stale value never survives a server
// switch. Key is per-slot: "ctr_difficulty_<slot name>".
static int         g_diff_value = 0;
static bool        g_diff_known = false;

static std::string ap_diff_key()
{
	return "ctr_difficulty_" + g_slot;
}

// Current racer sync (issues #54/#209), the same per-slot data-storage shape as
// the difficulty override above and for the same reason: the selected racer is
// MUTABLE non-item state, so it cannot ride slot_data (frozen, sent once) and
// it must not ride the local save either -- the 2026-07-23 ruling routes it to
// per-slot server storage precisely so the feature stays machine-agnostic.
// Key: "ctr_character_<slot name>". Value: an ENGINE character id 0..15.
static int         g_char_value = 0;
static bool        g_char_known = false;
// Revision counter, bumped ONLY when the value arrives from the SERVER (a Get
// reply or a SetNotify update) or when the subscribe seeds a default. It exists
// because the game side applies the racer exactly once and a `Get` is
// asynchronous: without it, the seat consumes the seeded default on the first
// frame and a stored racer arriving a few frames later is silently never
// applied. The game side re-arms its one-shot on a revision change.
//
// Our own ap_net_character_set deliberately does NOT bump it: we already
// applied that value locally, and the server's echo carries the same value, so
// a re-seat would be a harmless no-op either way.
static unsigned    g_char_rev = 0;

static std::string ap_char_key()
{
	return "ctr_character_" + g_slot;
}

// Editable stat package (issues #54/#209). Same per-slot data-storage path and
// the same reasoning as the racer above: edited values are mutable non-item
// state and the 2026-07-23 ruling explicitly routes them to the server so they
// survive a reconnect and a change of machine ("edited stats follow the slot on
// the AP server, not the local save").
//
// Shape: a flat JSON array of ap_stats_count() signed ints, each inside the
// documented delta range. Fixed length so a partial or oversized array is
// rejected wholesale rather than applied halfway; layout is owned by the game
// side (ap_charswap.c), which is the only writer and the only reader.
static size_t ap_stats_count() { return AP_NET_EDITSTAT_COUNT + 4 * (size_t)ctr_cfg.custom_racer_count; }
static_assert(AP_NET_EDITSTAT_COUNT == AP_NET_STATSELECT_COUNT, "both packages have one row per racer");
static int         g_edit_value[AP_NET_STATS_MAX];
static bool        g_edit_known = false;
static unsigned    g_edit_rev = 0;

static std::string ap_edit_key()
{
	return "ctr_editstats_" + g_slot;
}

// Read a JSON integer WIDE, without narrowing. nlohmann reports an integer that
// does not fit int64 as unsigned, and get<int>() on either would truncate -- the
// exact silent corruption the bounds check exists to prevent -- so pull the
// widest representation and hand the caller a value it can range-check honestly.
// Returns false when the number cannot even be represented in a long long, which
// is already far outside any delta this client writes.
static bool ap_json_int64(const nlohmann::json &e, long long *out)
{
	if (e.is_number_unsigned())
	{
		unsigned long long u = e.get<unsigned long long>();
		if (u > (unsigned long long)0x7FFFFFFFFFFFFFFFull)
			return false;
		*out = (long long)u;
		return true;
	}
	if (!e.is_number_integer())
		return false;
	*out = e.get<long long>();
	return true;
}

// Accept an array only if it is exactly the expected length, entirely integral,
// and entirely inside the documented delta bound. VALIDATE EVERYTHING FIRST,
// copy nothing until the whole package has passed: a malformed or out-of-range
// package must leave the previous state untouched, not half-applied. A kart
// tuned from someone else's truncated array -- or from a 4294967328 that became
// 32 on the way through `int` and then through `short` -- is worse than a kart
// that ignored the package entirely.
static bool ap_edit_accept(const nlohmann::json &v)
{
	long long staged[AP_NET_STATS_MAX];
	int       i = 0;

	if (!v.is_array() || v.size() != ap_stats_count())
		return false;
	for (const auto &e : v)
	{
		long long n = 0;
		if (!e.is_number_integer() || !ap_json_int64(e, &n) || !ap_editstat_value_ok(n))
			return false;
		staged[i++] = n;
	}
	for (i = 0; i < (int)ap_stats_count(); i++)
		g_edit_value[i] = (int)staged[i];
	g_edit_known = true;
	g_edit_rev++;
	return true;
}

// Progressive rank selection (ruling 2026-09-11, Boost 2026-10-26). Same
// per-slot data-storage path and the same wholesale-reject rule as the editable
// package; the value range is the selector's own (ap_stat_select_logic.h).
static int         g_statsel_value[AP_NET_STATS_MAX];
static bool        g_statsel_known = false;
static unsigned    g_statsel_rev = 0;

static std::string ap_statsel_key()
{
	return "ctr_statselect_" + g_slot;
}

// Our own writes still on their way back. SetNotify echoes every Set to its
// writer too, and with fast presses an older echo can land after a newer local
// write; applying it would roll the selection back and eat a press. The server
// answers in order, so an echo that matches the oldest write in flight is ours
// and is dropped; anything else is a foreign change and wins.
static std::deque<std::vector<int>> g_statsel_inflight;

static bool ap_statsel_parse(const nlohmann::json &v, std::vector<int> &out)
{
	if (!v.is_array() || v.size() != ap_stats_count())
		return false;
	out.clear();
	for (const auto &e : v)
	{
		long long n = 0;
		if (!e.is_number_integer() || !ap_json_int64(e, &n) || !AP_StatSel_ValueOk(n))
			return false;
		out.push_back((int)n);
	}
	return true;
}

static void ap_statsel_store(const std::vector<int> &staged)
{
	for (size_t i = 0; i < staged.size(); i++)
		g_statsel_value[i] = staged[i];
	g_statsel_known = true;
	g_statsel_rev++;
}

// A Get reply: authoritative, applied whole or not at all.
static bool ap_statsel_accept(const nlohmann::json &v)
{
	std::vector<int> staged;
	if (!ap_statsel_parse(v, staged))
		return false;
	g_statsel_inflight.clear();
	ap_statsel_store(staged);
	return true;
}

// A SetNotify update: our own echo is dropped, a foreign change is applied.
static bool ap_statsel_notify(const nlohmann::json &v)
{
	std::vector<int> staged;
	if (!ap_statsel_parse(v, staged))
		return false;
	if (!g_statsel_inflight.empty() && g_statsel_inflight.front() == staged)
	{
		g_statsel_inflight.pop_front();
		return false;
	}
	g_statsel_inflight.clear();
	ap_statsel_store(staged);
	return true;
}

// The stored racer gets the same pre-narrowing treatment for the same reason.
// A raw get<int>() on 4294967301 yields 5, which passes the roster check
// and seats a racer nobody stored.
static bool ap_char_accept(const nlohmann::json &v, int *out)
{
	long long n = 0;
	if (!v.is_number_integer() || !ap_json_int64(v, &n))
		return false;
	if (n < 0 || n >= AP_CUSTOM_RACER_FIRST + ctr_cfg.custom_racer_count)
		return false;
	*out = (int)n;
	return true;
}

// ── DeathLink (issue #6) ──
// Inbound deaths not yet handed to the game thread (ap_deathlink_inbox.h).
// AP_DeathLinkTick drains all of them every frame, oldest first: the newest stays
// pending and each older one gets its ignored popup, so a second death in the
// same frame no longer overwrites the first unseen. The game side does not queue:
// it applies the death inside a live race or drops it. Written in the bounced
// handler and drained by ap_net_deathlink_take on the SAME poll thread
// (apclientpp is single-threaded, the same guarantee the received-item queue
// relies on), so no lock is needed.
static APDeathLinkInbox g_dl_inbox;

// ── TLS trust store (issue #170) ──
//
// The shipped client links OpenSSL statically, so the binary carries the
// OPENSSLDIR of the machine it was BUILT on (Debian convention, /usr/lib/ssl).
// wswrap's non-Windows branch only calls set_default_verify_paths()
// (wswrap_websocketpp.hpp:347-351), so on a distribution that keeps its CA store
// somewhere else the client loads zero trust roots and every wss:// certificate
// verification fails. Measured in the field on SteamOS/Arch, whose store is at
// /etc/ssl/cert.pem + /etc/ssl/certs and which has no /usr/lib/ssl at all: no
// wss connection had ever succeeded from that device, while the same box
// verified the AP server fine with `openssl s_client`.
//
// The fix lives in this wrapper rather than in wswrap because the vendored trees
// are pinned by sha AND tree hash in ap/vendor/versions.lock and re-checked at
// configure time (cmake/APVendorCheck.cmake), so a vendor edit fails the build
// gate. apclientpp already exposes the seam: its certStore constructor argument
// (apclient.hpp:139-152) is handed to wswrap, which load_verify_file()s it in
// place of the compiled-in paths (wswrap_websocketpp.hpp:319-322).
//
// Precedence, highest first:
//   1. SSL_CERT_FILE / SSL_CERT_DIR from the environment. Resolves to an empty
//      store path so OpenSSL's own default-paths handling reads them: an
//      explicit choice by the player (or by the Steam Deck run scripts, where
//      this workaround is live today) has to keep winning over anything probed
//      here.
//   2. the compiled-in OPENSSLDIR locations, whenever they actually exist.
//   3. the first readable bundle among the common distribution locations, or
//      failing that a hashed certs directory via SSL_CERT_DIR.
#ifndef _WIN32
// Neither helper below may touch a 32-bit stat or dirent struct, and that is
// the whole point of how they are written.
//
// The client ships as a 32-bit binary built without large-file support, so
// sizeof(ino_t) is 4. SteamOS keeps /etc on overlayfs, which synthesises inode
// numbers around 2^63. glibc's legacy stat() and readdir() cannot represent
// those and fail with EOVERFLOW, which the obvious implementation reads as
// "file does not exist" and "directory is empty". Measured on the device:
// stat("/etc/ssl/cert.pem") and lstat() both return -1 EOVERFLOW, readdir() on
// the 441-entry /etc/ssl/certs returns NULL EOVERFLOW, and access() and fopen()
// on those very same paths succeed. That is why the first version of this probe
// reported "none found" on a machine whose CA store was present and readable
// the whole time, while pointing SSL_CERT_FILE at the same path worked by hand.
// It is not about the path being a symlink: lstat fails there too, and so does
// the fully resolved target.
static bool ap_tls_file_ok(const char *p)
{
	if (!p || !*p)
		return false;
	if (access(p, R_OK) != 0)
		return false;
	// Readable is not enough on its own: a directory also passes access(R_OK),
	// and an empty bundle is useless. One byte through stdio settles both, since
	// reading a directory fails with EISDIR and so yields EOF immediately.
	FILE *f = std::fopen(p, "rb");
	if (!f)
		return false;
	const bool has_content = std::fgetc(f) != EOF;
	std::fclose(f);
	return has_content;
}

static bool ap_tls_dir_ok(const char *p)
{
	if (!p || !*p)
		return false;
	if (access(p, R_OK | X_OK) != 0)
		return false;
	// opendir() cannot overflow because it fills no dirent; readdir() can, and
	// on the device it does. The previous "is it populated" test is deliberately
	// gone: it was the call that failed, and OpenSSL copes with an empty hash
	// directory anyway.
	DIR *d = opendir(p);
	if (!d)
		return false;
	closedir(d);
	return true;
}

// Single-file CA bundles, which is what apclientpp's certStore takes. Hashed
// directories cannot go through that argument and are handled by SSL_CERT_DIR.
static const char *const AP_TLS_CA_FILES[] = {
    "/etc/ssl/cert.pem",                  // Arch, SteamOS
    "/etc/ssl/certs/ca-certificates.crt", // Debian, Ubuntu
    "/etc/pki/tls/certs/ca-bundle.crt",   // Fedora, RHEL
    "/etc/ssl/ca-bundle.pem",             // openSUSE
    "/etc/pki/tls/cacert.pem",
    "/etc/ssl/certs/ca-bundle.crt",
};
static const char *const AP_TLS_CA_DIRS[] = {
    "/etc/ssl/certs",
    "/etc/pki/tls/certs",
};
#endif

static std::string g_cert_store;      // passed to APClient; "" = OpenSSL's own defaults
static std::string g_cert_store_desc; // one line for the log and the failure diagnostic
static bool        g_cert_store_ok = true; // false once nothing usable was found at all
static bool        g_cert_store_done = false;
static bool        g_cert_store_logged = false;

static void ap_tls_resolve_cert_store(void)
{
	if (g_cert_store_done)
		return;
	g_cert_store_done = true;
#ifdef _WIN32
	// wswrap snapshots the Windows ROOT store straight into the OpenSSL context
	// (wswrap_websocketpp.hpp:325-346), so there is nothing to resolve here and
	// the store path stays empty exactly as before.
	g_cert_store_desc = "Windows ROOT store";
#else
	const char *envFile = std::getenv("SSL_CERT_FILE");
	const char *envDir = std::getenv("SSL_CERT_DIR");
	if ((envFile && *envFile) || (envDir && *envDir))
	{
		g_cert_store_desc = "environment (SSL_CERT_FILE=";
		g_cert_store_desc += (envFile && *envFile) ? envFile : "unset";
		g_cert_store_desc += ", SSL_CERT_DIR=";
		g_cert_store_desc += (envDir && *envDir) ? envDir : "unset";
		g_cert_store_desc += ")";
		return;
	}

	const char *defFile = X509_get_default_cert_file();
	const char *defDir = X509_get_default_cert_dir();
	const std::string builtIn =
	    std::string(defFile ? defFile : "?") + " / " + (defDir ? defDir : "?");
	if (ap_tls_file_ok(defFile) || ap_tls_dir_ok(defDir))
	{
		g_cert_store_desc = "built-in " + builtIn;
		return;
	}

	for (size_t i = 0; i < sizeof AP_TLS_CA_FILES / sizeof AP_TLS_CA_FILES[0]; i++)
		if (ap_tls_file_ok(AP_TLS_CA_FILES[i]))
		{
			g_cert_store = AP_TLS_CA_FILES[i];
			g_cert_store_desc = g_cert_store + " (built-in " + builtIn + " missing)";
			return;
		}

	for (size_t i = 0; i < sizeof AP_TLS_CA_DIRS / sizeof AP_TLS_CA_DIRS[0]; i++)
		if (ap_tls_dir_ok(AP_TLS_CA_DIRS[i]))
		{
			// No single bundle anywhere, but a hashed directory exists. It cannot
			// travel through certStore, so hand it to OpenSSL the way OpenSSL
			// takes directories; set_default_verify_paths reads this at handshake
			// time. Only reachable when the player set neither variable, so this
			// never overwrites an explicit choice.
			setenv("SSL_CERT_DIR", AP_TLS_CA_DIRS[i], 1);
			g_cert_store_desc = std::string("SSL_CERT_DIR=") + AP_TLS_CA_DIRS[i] +
			                    " (built-in " + builtIn + " missing)";
			return;
		}

	g_cert_store_ok = false;
	// Name what was probed, not just that it failed. The first field failure of
	// this resolver looked identical to "this machine has no CA store" when the
	// truth was that the probe could not see one that was there.
	g_cert_store_desc =
	    "none found (built-in " + builtIn + " missing; probed " +
	    std::to_string(sizeof AP_TLS_CA_FILES / sizeof AP_TLS_CA_FILES[0]) +
	    " bundle paths and " +
	    std::to_string(sizeof AP_TLS_CA_DIRS / sizeof AP_TLS_CA_DIRS[0]) +
	    " certs directories)";
#endif
}

// One line per process, and only when a TLS target is actually dialled: a
// bare ws:// room has no use for it. Says which store the client settled on, so
// a field log answers "was this a certificate problem?" without a repro.
static void ap_tls_log_cert_store(void)
{
	if (g_cert_store_logged)
		return;
	g_cert_store_logged = true;
	char line[512];
	if (g_cert_store_ok)
		std::snprintf(line, sizeof line, "[AP NET] TLS trust store: %s\n",
		              g_cert_store_desc.c_str());
	else
		std::snprintf(line, sizeof line,
		              "[AP NET] TLS trust store empty: %s, and no CA bundle exists at "
		              "any known distribution path -- wss:// certificate verification "
		              "will fail until SSL_CERT_FILE names a CA bundle\n",
		              g_cert_store_desc.c_str());
	std::fprintf(stderr, "%s", line);
	AP_LogLine(line);
}

// True when the target is, or will become, wss://. apclientpp upgrades a
// scheme-less uri to wss:// (apclient.hpp:164-179; AP_PREFER_UNENCRYPTED is not
// defined in this build), so a bare "host:port" is a TLS target too.
static bool ap_net_uri_is_secure(const std::string &uri)
{
	if (uri.rfind("wss://", 0) == 0)
		return true;
	if (uri.rfind("ws://", 0) == 0)
		return false;
	return !uri.empty() && uri.find("://") == std::string::npos;
}

// websocketpp reports a failed handshake as "TLS handshake failed"; OpenSSL's
// own detail ("certificate verify failed") reaches the same string on other
// paths. Substring matching keeps this independent of the transport's wording.
static bool ap_net_error_is_tls(const std::string &m)
{
	return m.find("TLS") != std::string::npos || m.find("tls") != std::string::npos ||
	       m.find("SSL") != std::string::npos || m.find("ssl") != std::string::npos ||
	       m.find("certificate") != std::string::npos ||
	       m.find("handshake") != std::string::npos;
}

static bool g_uri_secure = false;      // this client dials a TLS target
static bool g_tls_diag_logged = false; // the TLS verdict below is logged once per client

// Refuse the seed at admission (ticket 05). Drops the accepted latch, clears the
// packet-tail state a refused seed must never carry (the held checks are
// deliberately kept, see the caller), makes the reason visible and defers the
// teardown past the callback. Shared by the parser's own refusal and the block
// schema 3 fallback consistency check that follows it.
static void ap_net_refuse_seed(const std::string &reason, const std::string &player_message = {})
{
	g_connected = false;
	g_rejected = true;
	g_recv_reset = false; // a refused seed resets no game-side tallies
	g_items.clear();
	g_items_player.clear();
	g_items_index.clear();
	g_items_location.clear();
	g_items_flags.clear();
	g_recv_batch_n = 0;
	g_scouts.clear();
	g_scouts_done = false;
	g_pending_checks.clear();
	g_doors.disconnected();
	ap_fx_store_clear();
	g_doors_sent = 0;
	g_oxide_scene.disconnected();
	g_boss_door_scene.disconnected();
	g_boss_won.disconnected();
	g_final_won.disconnected();
	g_slot_goal = -1;
	g_wumpa.disconnected();
	g_pad_hints.disconnected();
	g_discovery.disconnected();
	g_status = AP_NET_STATUS_ERROR;
	g_last_error = player_message.empty() ? reason : player_message;
	const std::string line = "[AP NET] seed REFUSED (" + reason +
	    "); no door storage, held checks or scouts sent; session will not be admitted\n";
	std::fprintf(stderr, "%s", line.c_str());
	AP_LogLine(line.c_str());
	// Deferred teardown: never delete g_ap from inside its own callback.
	g_reject_stop_pending = true;
}

// APClient passes the remote RoomInfo checksum to load even on a cache miss,
// before its RoomInfo callback. Preserve its default cache behavior.
class RefusalDataPackageStore : public DefaultDataPackageStore
{
public:
	std::string ctr_checksum;
	bool load(const std::string &game, const std::string &checksum, nlohmann::json &data) override
	{
		if (game == "Crash Team Racing") ctr_checksum = checksum;
		return DefaultDataPackageStore::load(game, checksum, data);
	}
	// #147: a reconnect keeps the packages already in memory.
	void current(const std::string &game, const std::string &checksum) override
	{
		if (game == "Crash Team Racing") ctr_checksum = checksum;
	}
};
static RefusalDataPackageStore g_refusal_store;

// The four guests that can carry a Key fallback, for the one connect log line
// per fallback guest. Index is guest - 8; the boss guests never carry one.
static const char *kHitGuestNames[CTR_CFG_HIT_TRIGGER_COUNT] = {
	"Pinstripe", "Papu Papu", "Ripper Roo",  "Komodo Joe",
	"N. Tropy",  "Penta Penguin", "Fake Crash", "Nitros Oxide",
};

extern "C" int ap_net_init(const char *uuid, const char *game, const char *uri)
{
	if (g_ap)
		return 0;
#ifdef CTR_AP_AUTHORING
	// The box authoring download never joins a room. Its placement file replaces
	// the whole box table, so a seed played on it could show boxes that do not
	// match the seed's locations. Every dial path (boot, Connect, room link)
	// comes through here, and the reason shows as the connection status.
	(void)uuid;
	(void)game;
	(void)uri;
	g_status = AP_NET_STATUS_ERROR;
	g_last_error = "box authoring build: Archipelago is off";
	AP_LogLine("[AP NET] box authoring build: not connecting to Archipelago\n");
	return -1;
#endif
	// Box Author Mode in the player client (ap_author_gate.h): no room joins
	// while it is on. Same choke point, same visible reason.
	if (ap_net_dial_blocked())
		return -1;
	// Resolve the trust store before the client exists: apclientpp takes it as a
	// constructor argument and hands it to every socket it later builds (#170).
	ap_tls_resolve_cert_store();
	g_uri_secure = ap_net_uri_is_secure(uri ? uri : "");
	g_tls_diag_logged = false;
	if (g_uri_secure)
		ap_tls_log_cert_store();
	try
	{
		g_refusal_store.ctr_checksum.clear();
		g_ap = new APClient(uuid ? uuid : "ctr-native",
		                    game ? game : "Crash Team Racing",
		                    uri ? uri : "ws://localhost:38281",
		                    g_cert_store, &g_refusal_store);
		ap_locs_invalidate(); // a new client starts with empty sets
	}
	catch (...)
	{
		// Leave a status behind instead of the IDLE the failed dial inherits from
		// shutdown: IDLE renders as "not connected", which reads as "nobody tried"
		// and is what a reconnect into a broken client used to look like (#146).
		g_status = AP_NET_STATUS_ERROR;
		g_last_error = "client init failed";
		std::fprintf(stderr, "[AP NET] APClient construction failed\n");
		AP_LogLine("[AP NET] APClient construction failed\n");
		return -1;
	}

	g_ap->set_socket_connected_handler([]() {
		g_refusal_store.ctr_checksum.clear();
		if (g_rejected)
			return; // a refused seed's incompatibility reason/status must survive
		// The room answered a websocket handshake, so it is reachable: any
		// unreachable verdict is stale and the failure run starts over (#146).
		g_retry.onSocketUp();
		if (g_status != AP_NET_STATUS_ERROR)
			g_status = AP_NET_STATUS_CONNECTING; // socket up; slot handshake pending
		std::fprintf(stderr, "[AP NET] socket connected\n");
		AP_LogLine("[AP NET] socket connected\n");
	});
	g_ap->set_socket_disconnected_handler([]() {
		if (g_stop_pending)
			return; // deliberate retry-stop teardown: no "(auto-retrying)" line
		if (g_rejected)
			return; // a refused seed's incompatibility reason/status must survive
		g_connected = false;
		g_hints.clear();
		g_hint_key.clear();
		// Not an error unless the slot was refused; apclientpp will auto-retry.
		if (g_status != AP_NET_STATUS_ERROR)
			g_status = AP_NET_STATUS_CONNECTING;
		std::fprintf(stderr, "[AP NET] socket disconnected\n");
		AP_LogLine("[AP NET] socket disconnected (auto-retrying)\n");
	});
	// One call per failed connect attempt, with the transport's own reason
	// ("Connection refused", a TLS or DNS failure, ...). Until #146 nothing
	// consumed this, so a room that was never reachable produced no ctr-ap.log
	// trace at all and no status change. Attempts back off to one every 15s, so
	// logging each of them cannot flood the file.
	//
	// 2026-08-30: this is where the bounded pre-connect budget lives. Each
	// attempt inside the budget logs once with its own reason (wrong host,
	// refused port, DNS, TLS all ride the same lifecycle and keep their
	// diagnostic reason); the attempt that exhausts the budget logs one terminal
	// summary and defers teardown to ap_net_poll() (deleting g_ap from inside
	// its own callback is unsafe). Post-connect recovery is untouched: it keeps
	// retrying and only renames the status, exactly as before.
	g_ap->set_socket_error_handler([](const std::string &msg) {
		if (g_rejected)
			return; // a refused seed's incompatibility reason/status must survive
		const bool wasStopped = g_retry.stopped();
		const bool budgetExhausted = g_retry.onSocketError();
		if (wasStopped)
			return; // suspended: never count or log again until a manual Connect
		char line[256];
		std::snprintf(line, sizeof line, "[AP NET] connect attempt failed: %s\n",
		              msg.empty() ? "unknown error" : msg.c_str());
		std::fprintf(stderr, "%s", line);
		AP_LogLine(line);
		// #170: an unreachable host and a dead trust store used to produce the
		// same "connect attempt failed" line, so a field log could not tell a
		// certificate problem from a network problem -- which is how a Linux
		// client that had never once completed a wss handshake read as a flaky
		// server. Name it once per client; the retry loop repeats the same
		// message every 15s and this must not flood the log.
		if (g_uri_secure && !g_tls_diag_logged && ap_net_error_is_tls(msg))
		{
			g_tls_diag_logged = true;
			std::snprintf(line, sizeof line,
			              "[AP NET] TLS trust store empty/verification failed: %s "
			              "(trust store: %s)\n",
			              msg.c_str(), g_cert_store_desc.c_str());
			std::fprintf(stderr, "%s", line);
			AP_LogLine(line);
		}
		// A refusal reason or a live slot outranks a stray socket error.
		if (g_status == AP_NET_STATUS_ERROR || g_status == AP_NET_STATUS_CONNECTED)
			return;
		if (budgetExhausted)
		{
			// Pre-connect budget exhausted: stop automatic attempts entirely. The
			// client is torn down after this poll returns (see ap_net_poll); the
			// terminal status + host survive so the menu can say Connect retries.
			g_stop_pending = true;
			g_status = AP_NET_STATUS_RETRY_STOPPED;
			// Give the menu a reason without exposing the endpoint or raw diagnostics.
			if (g_uri_secure && ap_net_error_is_tls(msg))
			{
				g_last_error = "SECURE CONNECTION FAILED. CHECK SERVER TYPE AND CLOCK.";
			}
			else if (msg.find("resolve") != std::string::npos || msg.find("Name or service") != std::string::npos)
			{
				g_last_error = "SERVER NAME NOT FOUND. CHECK SPELLING AND NETWORK.";
			}
			else if (msg.find("refused") != std::string::npos)
			{
				g_last_error = "CONNECTION REFUSED. CHECK SERVER AND PORT.";
			}
			else { g_last_error = "SERVER UNREACHABLE. CHECK NETWORK AND PORT, THEN RETRY."; }
			std::snprintf(line, sizeof line,
			              "[AP NET] cannot reach %s after %d attempts; automatic "
			              "retries stopped (select Connect to retry)\n",
			              g_host.empty() ? "server" : g_host.c_str(), g_retry.fails());
			std::fprintf(stderr, "%s", line);
			AP_LogLine(line);
			return;
		}
		// Post-connect recovery: past the threshold, say what cannot be reached
		// instead of sitting on "Connecting..." forever. Retrying is unchanged;
		// only the message moves. The budget never stops this path.
		if (g_retry.everConnected() && !g_host.empty() &&
		    g_status != AP_NET_STATUS_UNREACHABLE)
		{
			g_status = AP_NET_STATUS_UNREACHABLE;
			std::snprintf(line, sizeof line,
			              "[AP NET] cannot reach %s after %d attempts (still retrying)\n",
			              g_host.c_str(), g_retry.fails());
			AP_LogLine(line);
		}
	});
	g_ap->set_room_info_handler([]() {
		// #89: a solo session expects its own room. A listener that answers
		// with another seed never gets the slot name or the session password;
		// ap_solo.cpp sees the seed mismatch and ends the session.
		if (!g_solo_journal_seed.empty() && g_ap->get_seed() != g_solo_journal_seed)
		{
			AP_LogLine("[AP NET] solo: RoomInfo is for another seed; not connecting the slot\n");
			return;
		}
		std::fprintf(stderr, "[AP NET] RoomInfo; connecting slot '%s'\n", g_slot.c_str());
		// items_handling 0b111 = remote items + own world + starting inventory.
		g_ap->ConnectSlot(g_slot, g_password, 7, {"AP"}, APClient::Version{0, 6, 7});
	});
	g_ap->set_slot_connected_handler([](const nlohmann::json &slotData) {
		AP_TIME_NET_PHASE(connectTimer, AP_NET_CONNECT_SLOT);
		const auto refuse_plan = [&]() {
			const std::string reason = ap_seedcfg_reject_reason();
			const std::string advice = ap_seed_refusal::message(slotData, g_refusal_store.ctr_checksum, reason);
			const std::string diagnostic = ap_seed_refusal::diagnostics(slotData, g_refusal_store.ctr_checksum);
			std::fprintf(stderr, "%s[AP NET] %s\n", diagnostic.c_str(), advice.c_str());
			AP_LogLine(diagnostic.c_str());
			AP_LogLine(("[AP NET] " + advice + "\n").c_str());
			ap_net_refuse_seed(reason, advice);
		};
		// ADMISSION FIRST (ticket 05). Clear the accepted latch BEFORE parsing so
		// the client is never observable as connected while the seed is still
		// being judged, then parse and decide before ANY success side effect: a
		// refused seed must send no door storage, no held checks and no scout.
		// The parser is pure -- it either activates a fully readable schema or
		// leaves schema_version at 0 with the rejection flag set.
		g_connected = false;
		ap_locs_invalidate(); // the Connected packet just replaced both sets
		ap_reset_timings();
		g_sent_unconfirmed.clear();
		g_hosted_journal.clearBinding();
		{
			AP_TIME_NET_PHASE(parseTimer, AP_NET_PARSE_SLOT);
			ap_seedcfg_parse_json(slotData);
		}
		if (ap_seedcfg_rejected())
		{
			// Drop stale packet-tail state from a previous connection. The held
			// checks are deliberately KEPT: a later reconnect to the same
			// seed/slot may still flush them, and the held-check identity check
			// discards them for a different seed.
			refuse_plan();
			return;
		}
		// Schema-18 rooms with known generation versions require a plan.
		// Retain the legacy client advice for the older room envelope.
		if (!ap_content_plan_present())
		{
			if (ap_seed_refusal::expects_plan(slotData))
			{
				ap_seedcfg_reject_late("content_plan record is missing");
				refuse_plan();
				return;
			}
			ap_seedcfg_reject_late("This room was made with v0.2.x. Play it on the v0.2.4 client.");
			ap_net_refuse_seed(ap_seedcfg_reject_reason());
			return;
		}
		if (!ap_content_plan_room_current())
		{
			ap_seedcfg_reject_late("This room was made with 0.3.0. Play it on the 0.3.0 client.");
			ap_net_refuse_seed(ap_seedcfg_reject_reason());
			return;
		}
		{
			std::set<int64_t> locations = g_ap->get_checked_locations();
			const std::set<int64_t> missing = g_ap->get_missing_locations();
			locations.insert(missing.begin(), missing.end());
			const std::vector<int64_t> ids(locations.begin(), locations.end());
			if (!ap_content_plan_bind(g_ap->get_seed().c_str(), g_ap->get_team_number(),
			                          g_ap->get_player_number(), ids.data(), ids.size()))
			{
				refuse_plan();
				return;
			}
#if defined(CTR_EXPANDED_AP)
			// Name every option this host cannot finish before any storage,
			// scout or journal is opened.
			{
				const ap_xsupport_report support = ap_xsupport_check(slotData);
				for (const std::string &option : support.inactive)
					AP_LogLine(("[AP NET] option has no effect in this preview: " + option + "\n").c_str());
				const std::string unsupported = ap_xsupport_message(support);
				if (!unsupported.empty())
				{
					ap_seedcfg_reject_late(unsupported.c_str());
					ap_net_refuse_seed(unsupported);
					return;
				}
			}
			// Check retail too, before scouting or opening the hosted journal.
			char box_error[192] = {};
			if (ap_content_plan_item_boxes()->present && !ap_xvenue_boxes_supported(box_error, sizeof box_error))
			{
				ap_seedcfg_reject_late(box_error);
				ap_net_refuse_seed(ap_seedcfg_reject_reason());
				return;
			}
#elif !defined(CTR_CUSTOM_TRACKS)
			ap_seedcfg_reject_late("content_plan needs a client built with custom-track support");
			ap_net_refuse_seed(ap_seedcfg_reject_reason());
			return;
#endif
		}
		// Block schema 3 consistency (2026-09-18): `fallback_keys` asserts the
		// guest has NO unlock win in this seed. The parser only sees slot_data, so
		// the claim is checked here, where the room's location union is already
		// known (the same checked+missing sets the scout below walks). A fallback
		// standing next to an existing unlock win means the two halves disagree
		// about the seed, which is refused exactly like a malformed block.
		{
			const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
			if (hit != NULL)
			{
				int fallbackKeys[CTR_CFG_HIT_TRIGGER_COUNT];
				unsigned char anyExists[CTR_CFG_HIT_TRIGGER_COUNT];
				ap_locs_refresh();
				const std::set<int64_t> &chk = g_locs_chk;
				const std::set<int64_t> &miss = g_locs_miss;
				for (int gi = 0; gi < CTR_CFG_HIT_TRIGGER_COUNT; gi++)
				{
					const ctr_hit_trigger &t = hit->triggers[gi];
					fallbackKeys[gi] = t.fallback_keys;
					anyExists[gi] = 0;
					for (int k = 0; k < t.count; k++)
					{
						const int64_t code = (int64_t)t.any_of[k];
						if (chk.count(code) || miss.count(code))
						{
							anyExists[gi] = 1;
							break;
						}
					}
				}
				const int bad = AP_HitFallbackConflictPure(fallbackKeys, anyExists);
				if (bad >= 0)
				{
					char why[192];
					std::snprintf(why, sizeof why,
					              "unlock_triggers[%d].fallback_keys is set, but one of "
					              "that guest's unlock wins exists in this room",
					              bad);
					ap_seedcfg_reject_late(why);
					ap_net_refuse_seed(why);
					return;
				}
			}
		}
		g_rejected = false;
		g_hints.clear();
		g_hint_state = AP_HINTS_WAITING;
		g_hint_key = "_read_hints_" + std::to_string(g_ap->get_team_number()) + "_" +
		             std::to_string(g_ap->get_player_number());
#ifdef CTR_EXPANDED_AP
		const uint64_t room = ap_content_plan_room_identity();
		if (!room || (g_attached_room && room != g_attached_room))
		{
			g_other_room = room;
			ap_seedcfg_reject_late("The connected room changed. Leave this slot before joining a different room.");
			ap_net_refuse_seed(ap_seedcfg_reject_reason());
			return;
		}
		// Do not scout, publish door state or flush checks until Expanded
		// verifies the actual installed venue. Recheck on every reconnect.
		if (ap_content_plan_package(0) || ap_content_plan_cortex() || ap_xvenue_final_source(0) >= 0)
		{
			const char *reason = g_verify_venue ? g_verify_venue() : "This client only supports original tracks.";
			if (reason)
			{
				ap_seedcfg_reject_late(reason);
				ap_net_refuse_seed(ap_seedcfg_reject_reason());
				return;
			}
		}
		g_attached_room = room;
#endif
		g_connected = true;
		g_status = AP_NET_STATUS_CONNECTED;
		g_last_error.clear();
		// One line per Key-fallback guest, once at connect. Eligibility itself is
		// already visible in the per-race [AP HIT] roster line, so nothing is
		// logged per frame when a fallback guest later becomes eligible.
		{
			const ctr_hit_encounters *hit = ap_seedcfg_hit_encounters();
			for (int gi = 0; hit != NULL && gi < CTR_CFG_HIT_TRIGGER_COUNT; gi++)
			{
				if (hit->triggers[gi].fallback_keys <= 0)
					continue;
				char line[160];
				std::snprintf(line, sizeof line,
				              "[AP HIT] fallback: %s joins races at %d Key%s (no unlock "
				              "race in this seed)\n",
				              kHitGuestNames[gi], hit->triggers[gi].fallback_keys,
				              hit->triggers[gi].fallback_keys == 1 ? "" : "s");
				AP_LogLine(line);
			}
		}
		g_retry.onSlotConnected(); // #146: run of failures ended; later drops recover
		// Fresh connect: signal ap_hooks to zero its received-item tallies, and
		// drop any stale queue/scout state from a previous connection (server
		// switch carried the old seed's items into memory otherwise). The server
		// resends the full ReceivedItems list (from index 0) right after this.
		g_recv_reset = true;
		g_items.clear();
		g_items_player.clear();
		g_items_index.clear();
		g_items_location.clear();
		g_items_flags.clear();
		g_recv_batch_n = 0; // invalidate metadata from the previous connection
		g_scouts.clear();
		g_scouts_done = false;   // #85: fresh scout round pending -> verifier waits
		g_pending_checks.clear(); // #85: no checks in flight on a fresh connect
		// #188: flush checks retained across a disconnect, but ONLY into the same
		// seed+slot they were earned under. Runs AFTER the g_pending_checks.clear()
		// above -- resending here so the checks we just re-sent land back in
		// g_pending_checks and the #85 in-flight bookkeeping still tracks them,
		// instead of being wiped by that clear immediately after. get_seed() is
		// populated from RoomInfo (fires before ConnectSlot, so it is already
		// valid here) and is cleared to "" on every socket close, so it uniquely
		// names the room this slot just joined; g_slot is the name we asked to
		// join. Both apclientpp's own automatic reconnect (transient drop
		// mid-play, the field-reported case -- same g_ap, same
		// RoomInfo/ConnectSlot replay) and a manual same-room "Reconnect"
		// (AP_Net_Reconnect tears g_ap down and rebuilds it, but does not touch
		// g_held_checks) match here and flush. A reconnect to a DIFFERENT room or
		// a different slot in the same room mismatches and the held checks are
		// discarded rather than risk delivering them to the wrong world
		// (requirement 5).
		const std::string connectedSeed = g_ap->get_seed();
#ifdef CTR_EXPANDED_AP
		const std::string checkIdentity = "ap040:" + std::to_string(ctr_cfg.schema_version) + ":" +
		                                  std::to_string(g_attached_room) + ":" + connectedSeed;
#else
		const auto &checkIdentity = connectedSeed;
#endif
		if (!ap_net_in_solo_session() && g_solo_journal_path.empty())
			g_hosted_journal.bind(checkIdentity, g_slot, g_ap->get_team_number(), g_ap->get_player_number());
#ifdef CTR_EXPANDED_AP
		// RoomUpdate acknowledges this slot's checks even when the item
		// goes to another player. This includes local multiworld sessions.
		g_ap->set_receive_own_locations(true);
#else
		g_ap->set_receive_own_locations(g_hosted_journal.active());
#endif
		ap_net_feed_room_connect(g_ap->get_team_number(), g_ap->get_player_number());
		g_doors.connect(g_room_endpoint, connectedSeed, g_ap->get_team_number(), g_ap->get_player_number());
		g_doors_sent = 0;
		AP_LogLine("[AP DOOR] connected: session reset, inventory/storage barrier pending\n");
		g_ap->SetNotify({g_doors.key});
		g_ap->Get({g_doors.key});
		// #299: fetch the room's effect markers. Until the reply lands the game
		// holds one-shot effects rather than guess (ap_fxmarker_logic.h).
		ap_fx_store_clear();
		{
			const std::string suffix = std::to_string(g_ap->get_team_number()) + "_" +
			                           std::to_string(g_ap->get_player_number());
			std::list<std::string> fxKeys;
			for (auto &s : g_fx_store)
			{
				s.key = s.prefix + suffix;
				fxKeys.push_back(s.key);
			}
			g_ap->SetNotify(fxKeys);
			g_ap->Get(fxKeys);
		}
		// #377: the once-per-seed Oxide Final Challenge scene flag. Same
		// seed+team+slot scoping and the same Get barrier as the doors above.
		g_oxide_scene.connect(g_room_endpoint, connectedSeed, g_ap->get_team_number(), g_ap->get_player_number());
		g_ap->SetNotify({g_oxide_scene.key});
		g_ap->Get({g_oxide_scene.key});
		// #377: the once-per-hub boss-door scene flag, same scoping and barrier.
		g_boss_door_scene.connect(g_room_endpoint, connectedSeed, g_ap->get_team_number(), g_ap->get_player_number());
		g_ap->SetNotify({g_boss_door_scene.key});
		g_ap->Get({g_boss_door_scene.key});
		// #458: the personally won boss races, same scoping and barrier. The
		// one-time migration for a seed without the key runs on the Get reply.
		g_boss_won.connect(g_room_endpoint, connectedSeed, g_ap->get_team_number(), g_ap->get_player_number());
		g_final_won.connect(g_room_endpoint, connectedSeed, g_ap->get_team_number(), g_ap->get_player_number());
		g_slot_goal = -1;
		g_goal_cleanup = false;
		g_goal_key = "_read_client_status_" + std::to_string(g_ap->get_team_number()) + "_" +
		             std::to_string(g_ap->get_player_number());
		g_ap->SetNotify({g_boss_won.key, g_final_won.key, g_goal_key});
		g_ap->Get({g_boss_won.key, g_final_won.key, g_goal_key});
		// #249: the Wumpa Shop wallet, same scoping. Only when the seed banks.
		g_wumpa.connect(g_room_endpoint, connectedSeed, g_ap->get_team_number(), g_ap->get_player_number());
		{
			// The seed's prices: a stored entry counts at its slot's price, and
			// a code this seed does not sell counts nothing.
			std::map<long long, int> prices;
			if (AP_WumpaShopUsable(&ctr_wumpa_shop))
				for (int h = 0; h < AP_WUMPA_SHOP_HUBS; ++h)
					for (int k = 0; k < ctr_wumpa_shop.slots; ++k)
						prices[ctr_wumpa_shop.slot[h][k].code] = ctr_wumpa_shop.slot[h][k].price;
			g_wumpa.configure(prices);
		}
		if (AP_WumpaBankingActive(&ctr_wumpa_shop)) {
			g_ap->SetNotify({g_wumpa.bankKey, g_wumpa.shopKey});
			g_ap->Get({g_wumpa.bankKey, g_wumpa.shopKey});
		}
		g_ap->SetNotify({g_hint_key});
		g_ap->Get({g_hint_key});
		// #124: the codes this slot hinted by pad approach. No hint is sent
		// before this read arrives. Only when the seed has the option on.
		g_pad_hints.connect(connectedSeed, g_ap->get_team_number(), g_ap->get_player_number());
		g_discovery.connect(connectedSeed, g_ap->get_team_number(), g_ap->get_player_number());
		if (ap_content_plan_hidden()->present) {
			g_ap->SetNotify({g_discovery.key});
			g_ap->Get({g_discovery.key});
		}
		if (ctr_cfg.pad_approach_hints) {
			g_ap->SetNotify({g_pad_hints.key});
			g_ap->Get({g_pad_hints.key});
		}
		// Held IDs are unique. Each is tested once against the Connected
		// snapshot. Sending another ID cannot settle this one.
		ap_locs_refresh();
		APHeldCheckFlush heldFlush = g_held_checks.onConnected(
		    checkIdentity, g_slot,
		    [](int64_t code) {
			    return g_locs_chk.count(code) != 0;
		    },
		    [](int64_t code) { return ap_net_try_send_location(code); });
		ap_solo_journal_resend(connectedSeed);
		if (g_hosted_journal.active())
		{
			std::vector<int64_t> outstanding;
			if (!g_hosted_journal.outstanding(outstanding))
				AP_LogLine("[AP NET] could not read all pending hosted checks\n");
			// A held resend is optimistically checked in our snapshot, but
			// never evidence for deleting a marker. Only the server can ACK.
			for (int64_t code : outstanding)
			{
				if (g_sent_unconfirmed.count(code))
					continue;
				if (g_locs_chk.count(code))
				{
					if (!g_hosted_journal.acknowledge(code))
						AP_LogLine("[AP NET] could not clear an acknowledged check\n");
				}
				else if (g_locs_miss.count(code))
					ap_net_try_send_location(code);
			}
		}
		if (heldFlush.discarded != 0)
		{
			char line[96];
			std::snprintf(line, sizeof line,
			              "[AP NET] discarding %d held check(s) from a different seed/slot\n",
			              heldFlush.discarded);
			AP_LogLine(line);
		}
		else if (heldFlush.sent || heldFlush.rearmed || heldFlush.settled)
		{
			char line[128];
			std::snprintf(line, sizeof line,
			              "[AP NET] held checks: sent=%d rearmed=%d already_settled=%d\n",
			              heldFlush.sent, heldFlush.rearmed, heldFlush.settled);
			AP_LogLine(line);
		}
		// (slot_data was parsed and admitted at the top of this handler.)
		// Scout the server-declared location union, not a second hand-maintained
		// list of native location classes. checked + missing is the complete fixed
		// location set for this slot; checking a location only moves it between the
		// two sets. Every id is therefore valid for LocationScouts, including new
		// optional classes that a future apworld adds. This also makes verifier
		// coverage measurable against the same authoritative union.
		ap_locs_refresh();
		std::set<int64_t> scout_all = g_locs_chk;
		scout_all.insert(g_locs_miss.begin(), g_locs_miss.end());
		std::list<int64_t> locs(scout_all.begin(), scout_all.end());
		if (!locs.empty())
			g_ap->LocationScouts(locs, 0);
		std::fprintf(stderr,
		             "[AP NET] slot connected; scouting all %d server-declared locations\n",
		             (int)locs.size());
	});
	g_ap->set_location_info_handler([](const std::list<APClient::NetworkItem> &items) {
		AP_TIME_NET_PHASE(scoutTimer, AP_NET_SCOUT_REPLY);
		if (g_rejected)
			return; // a refused seed's packet tail must not populate the scout cache
		for (const auto &it : items)
			g_scouts[it.location] = it;
		g_scouts_done = true; // #85: single LocationInfo reply completes the scout cache
		std::fprintf(stderr, "[AP NET] scout info received for %d locations\n",
		             (int)items.size());
	});
	// RoomUpdate: the server reports newly checked locations (another player's
	// release or collect, or our own echo). The library has already moved them
	// from missing to checked, so drop the snapshot. Not gated on g_rejected: the
	// snapshot mirrors the library, and the readers apply the admission guard.
	g_ap->set_location_checked_handler([](const std::list<int64_t> &codes) {
		AP_TIME_NET_PHASE(checkTimer, AP_NET_CHECK_REPLY);
		for (int64_t code : codes)
		{
#if defined(CTR_EXPANDED_AP)
			// Slot connection also replays every previously checked location.
			if (g_connected && !g_rejected && g_sent_unconfirmed.count(code))
				ap_log_arena_check("ack", code);
#endif
			g_sent_unconfirmed.erase(code);
			if (g_connected && !g_rejected) ap_measure_response(code);
			if (g_connected && !g_rejected)
				g_held_checks.acknowledge(code);
			if (g_connected && !g_rejected && !g_hosted_journal.acknowledge(code))
				AP_LogLine("[AP NET] could not clear an acknowledged check\n");
		}
		ap_locs_invalidate();
	});
	g_ap->set_slot_refused_handler([](const std::list<std::string> &errors) {
		if (g_rejected)
			return; // a refused seed's incompatibility reason/status must survive
		g_connected = false;
		std::string e;
		for (const auto &s : errors)
		{
			e += s;
			e += ' ';
		}
		g_status = AP_NET_STATUS_ERROR;
		g_last_error = e;
		std::fprintf(stderr, "[AP NET] slot refused: %s\n", e.c_str());
	});
	// Data-storage replies for the AI-difficulty override. Get -> Retrieved (a
	// key->value map); SetNotify + Set(want_reply) -> SetReply (key, new value).
	// Both fire inline on the poll thread, same as every other handler.
	g_ap->set_retrieved_handler([](const std::map<std::string, nlohmann::json> &keys) {
		AP_TIME_NET_PHASE(storageTimer, AP_NET_STORAGE_REPLY);
		if (g_rejected)
			return; // no rejected-seed state may activate
		auto hints = keys.find(g_hint_key);
		if (g_connected && !g_hint_key.empty() && hints != keys.end())
			ap_replace_hints(hints->second);
		auto doors = keys.find(g_doors.key);
		if (g_connected && doors != keys.end()) {
			g_doors.retrieved(doors->second);
			char line[128];
			std::snprintf(line, sizeof line, "[AP DOOR] retrieved valid=%d history=%x pending=%x\n", g_doors.valid, g_doors.history, g_doors.pending);
			AP_LogLine(line);
			ap_doors_flush();
		}
		if (g_connected)
		{
			for (auto &s : g_fx_store)
			{
				auto fx = s.key.empty() ? keys.end() : keys.find(s.key);
				if (fx == keys.end())
					continue;
				if (fx->second.is_null())
					s.state = AP_FXM_STORE_ABSENT;
				else if (fx->second.is_number_integer())
				{
					s.state = AP_FXM_STORE_VALID;
					s.value = fx->second.get<long long>();
				}
				else
					s.state = AP_FXM_STORE_INVALID;
				s.rev++;
			}
		}
		auto scene = keys.find(g_oxide_scene.key);
		if (g_connected && scene != keys.end()) {
			g_oxide_scene.retrieved(scene->second);
			char line[128];
			std::snprintf(line, sizeof line, "[AP OXIDE SCENE] retrieved valid=%d bits=%u pending=%u\n",
			              g_oxide_scene.valid, g_oxide_scene.bits, g_oxide_scene.pending);
			AP_LogLine(line);
			ap_oxide_scene_flush();
		}
		auto bossDoor = keys.find(g_boss_door_scene.key);
		if (g_connected && bossDoor != keys.end()) {
			g_boss_door_scene.retrieved(bossDoor->second);
			char line[128];
			std::snprintf(line, sizeof line, "[AP BOSS DOOR SCENE] retrieved valid=%d bits=%u pending=%u\n",
			              g_boss_door_scene.valid, g_boss_door_scene.bits, g_boss_door_scene.pending);
			AP_LogLine(line);
			ap_boss_door_scene_flush();
		}
		auto goal = keys.find(g_goal_key);
		if (g_connected && goal != keys.end()) { ap_goal_status(goal->second); }
		auto finalWon = keys.find(g_final_won.key);
		if (g_connected && finalWon != keys.end()) { g_final_won.retrieved(finalWon->second); }
		auto bossWon = keys.find(g_boss_won.key);
		if (g_connected && bossWon != keys.end()) {
			if (g_boss_won.retrievedNeedsSeed(bossWon->second))
				g_boss_won.seed(ap_boss_won_migration_bits());
			char line[128];
			std::snprintf(line, sizeof line, "[AP BOSS WON] retrieved valid=%d bits=%u pending=%u\n",
			              g_boss_won.valid, g_boss_won.bits, g_boss_won.pending);
			AP_LogLine(line);
			ap_boss_won_flush();
		}
		auto wBank = keys.find(g_wumpa.bankKey);
		if (g_connected && !g_wumpa.bankKey.empty() && wBank != keys.end()) {
			g_wumpa.bankRetrieved(wBank->second);
			char line[160];
			std::snprintf(line, sizeof line, "[AP WUMPA BANK] retrieved valid=%d lifetime=%lld server=%lld\n",
			              (int)g_wumpa.bankValid, g_wumpa.lifetime, g_wumpa.server);
			AP_LogLine(line);
			ap_wumpa_flush();
		}
		auto padHints = keys.find(g_pad_hints.key);
		if (g_connected && !g_pad_hints.key.empty() && padHints != keys.end()) {
			g_pad_hints.retrieved(padHints->second);
			char line[128];
			std::snprintf(line, sizeof line, "[AP PAD HINTS] latch retrieved valid=%d hinted=%d\n",
			              (int)g_pad_hints.valid, (int)g_pad_hints.codes.size());
			AP_LogLine(line);
		}
		auto places = keys.find(g_discovery.key);
		if (g_connected && !g_discovery.key.empty() && places != keys.end()) {
			g_discovery.retrieved(places->second);
			char line[128];
			std::snprintf(line, sizeof line, "[AP HIDDEN] places retrieved valid=%d found=%d\n", (int)g_discovery.ready,
			              (int)g_discovery.found.size());
			AP_LogLine(line);
			ap_discovery_flush();
		}
		auto wShop = keys.find(g_wumpa.shopKey);
		if (g_connected && !g_wumpa.shopKey.empty() && wShop != keys.end()) {
			g_wumpa.shopRetrieved(wShop->second);
			char line[160];
			std::snprintf(line, sizeof line, "[AP WUMPA SHOP] wallet retrieved valid=%d bought=%d\n",
			              (int)g_wumpa.shopValid, (int)g_wumpa.bought.size());
			AP_LogLine(line);
			ap_wumpa_resend_paid();
		}
		auto it = keys.find(ap_diff_key());
		if (it != keys.end() && it->second.is_number_integer())
		{
			g_diff_value = it->second.get<int>();
			g_diff_known = true;
			std::fprintf(stderr, "[AP NET] difficulty override retrieved: %d\n", g_diff_value);
		}
		auto ch = keys.find(ap_char_key());
		int  cv = 0;
		// A stored racer outside the roster is a key some other tool wrote.
		// Ignore it rather than seating a character id the engine cannot name;
		// the slot_data starting racer stays in effect.
		if (ch != keys.end() && ap_char_accept(ch->second, &cv))
		{
			g_char_value = cv;
			g_char_known = true;
			g_char_rev++;
			std::fprintf(stderr, "[AP NET] current racer retrieved: %d\n", g_char_value);
		}
		auto es = keys.find(ap_edit_key());
		if (es != keys.end() && ap_edit_accept(es->second))
			std::fprintf(stderr, "[AP NET] editable stat package retrieved (%d values)\n",
			             (int)ap_stats_count());
		auto ss = keys.find(ap_statsel_key());
		if (ss != keys.end() && ap_statsel_accept(ss->second))
			std::fprintf(stderr, "[AP NET] rank selection retrieved (%d values)\n",
			             (int)ap_stats_count());
	});
	g_ap->set_set_reply_handler([](const std::string &key, const nlohmann::json &value,
	                               const nlohmann::json &original) {
		if (g_rejected)
			return; // no rejected-seed state may activate
		if (g_connected && !g_hint_key.empty() && key == g_hint_key)
			ap_replace_hints(value);
		if (g_connected && !g_feed_room_key.empty() && key == g_feed_room_key)
		{
			g_feed_room_instance = value.is_number_unsigned() ? value.get<uint64_t>() : 0;
			g_feed_room_known = true;
		}
		if (g_connected && key == g_doors.key) {
			g_doors.reply(value);
			char line[128];
			std::snprintf(line, sizeof line, "[AP DOOR] reply valid=%d history=%x pending=%x\n", g_doors.valid, g_doors.history, g_doors.pending);
			AP_LogLine(line);
			g_doors_sent &= g_doors.pending;
			ap_doors_flush();
		}
		for (auto &s : g_fx_store)
		{
			if (g_connected && !s.key.empty() && key == s.key && value.is_number_integer())
			{
				s.value = value.get<long long>();
				s.state = AP_FXM_STORE_VALID;
				s.rev++;
			}
		}
		if (g_connected && key == g_oxide_scene.key) {
			g_oxide_scene.reply(value);
			char line[128];
			std::snprintf(line, sizeof line, "[AP OXIDE SCENE] reply valid=%d bits=%u pending=%u\n",
			              g_oxide_scene.valid, g_oxide_scene.bits, g_oxide_scene.pending);
			AP_LogLine(line);
			ap_oxide_scene_flush();
		}
		if (g_connected && key == g_boss_door_scene.key) {
			g_boss_door_scene.reply(value);
			char line[128];
			std::snprintf(line, sizeof line, "[AP BOSS DOOR SCENE] reply valid=%d bits=%u pending=%u\n",
			              g_boss_door_scene.valid, g_boss_door_scene.bits, g_boss_door_scene.pending);
			AP_LogLine(line);
			ap_boss_door_scene_flush();
		}
		if (g_connected && key == g_goal_key) { ap_goal_status(value); }
		if (g_connected && key == g_final_won.key) { g_final_won.reply(value); }
		if (g_connected && key == g_boss_won.key) {
			g_boss_won.reply(value);
			char line[128];
			std::snprintf(line, sizeof line, "[AP BOSS WON] reply valid=%d bits=%u pending=%u\n",
			              g_boss_won.valid, g_boss_won.bits, g_boss_won.pending);
			AP_LogLine(line);
			ap_boss_won_flush();
		}
		if (g_connected && !g_wumpa.bankKey.empty() && key == g_wumpa.bankKey) {
			bool wasOverspent = g_wumpa.overspent();
			g_wumpa.bankReply(value);
			ap_wumpa_flush();
			// Banking that covers an overspent wallet releases the purchases
			// that were waiting for it.
			if (wasOverspent && !g_wumpa.overspent())
				ap_wumpa_resend_paid();
		}
		if (g_connected && !g_discovery.key.empty() && key == g_discovery.key)
			g_discovery.reply(value);
		if (g_connected && !g_pad_hints.key.empty() && key == g_pad_hints.key)
			g_pad_hints.reply(value);
		if (g_connected && !g_wumpa.shopKey.empty() && key == g_wumpa.shopKey) {
			long long code = g_wumpa.pendingCode;
			int outcome = g_wumpa.shopReply(value, original);
			char line[160];
			if (outcome == APWumpaLedger::REPLY_CONFIRMED) {
				std::snprintf(line, sizeof line, "[AP WUMPA SHOP] bought %lld; sending its check\n", code);
				AP_LogLine(line);
				ap_net_try_send_location((int64_t)code);
			} else if (outcome == APWumpaLedger::REPLY_ROLLBACK) {
				std::snprintf(line, sizeof line,
				              "[AP WUMPA SHOP] %lld refused: the fruit was spent elsewhere first; undoing\n", code);
				AP_LogLine(line);
				ap_wumpa_flush();
			}
		}
		if (key == ap_diff_key() && value.is_number_integer())
		{
			g_diff_value = value.get<int>();
			g_diff_known = true;
			std::fprintf(stderr, "[AP NET] difficulty override changed: %d\n", g_diff_value);
		}
		int cv = 0;
		if (key == ap_char_key() && ap_char_accept(value, &cv))
		{
			g_char_value = cv;
			g_char_known = true;
			g_char_rev++;
			std::fprintf(stderr, "[AP NET] current racer changed: %d\n", g_char_value);
		}
		if (key == ap_edit_key() && ap_edit_accept(value))
			std::fprintf(stderr, "[AP NET] editable stat package changed\n");
		if (key == ap_statsel_key() && ap_statsel_notify(value))
			std::fprintf(stderr, "[AP NET] rank selection changed\n");
	});
	g_ap->set_items_received_handler([](const std::list<APClient::NetworkItem> &items) {
		AP_TIME_NET_PHASE(itemsTimer, AP_NET_ITEMS_REPLY);
		if (g_rejected)
			return; // a refused seed's items must never enter the queue
		AP_ReceivedBatchAppend(items, g_items, g_items_player, g_items_index,
		                       g_items_location, g_items_flags, g_pending_checks);
		if (g_response_timer && g_connected && !g_hosted_journal.active())
			for (const auto &item : items)
				if (item.player == g_ap->get_player_number()) ap_measure_response(item.location);
		// #147: a reconnect catch-up can contain hundreds or thousands of items.
		// This handler runs inline inside apclientpp poll() on the game thread, so
		// the former fprintf per item amplified one packet into an unbounded run of
		// synchronous console writes. Keep one diagnostic per server batch instead.
		if (!items.empty())
			std::fprintf(stderr, "[AP NET] received %zu item(s), indices %d..%d\n",
			             items.size(), items.front().index, items.back().index);
	});
	// AP announces a server bulk grant before delivering the resulting items.
	// Scope this to the current player. Other slots can finish independently.
	g_ap->set_print_json_handler([](const nlohmann::json &packet) {
		if (!g_connected || g_rejected || !packet.contains("type") ||
		    (packet["type"] != "Release" && packet["type"] != "Collect")) { return; }
		if (packet.contains("team") && packet["team"] == g_ap->get_team_number() &&
		    packet.contains("slot") && packet["slot"] == g_ap->get_player_number()) { g_goal_cleanup = true; }
	});
	// DeathLink: incoming deaths arrive as a tagged Bounce. The handler fires
	// inline on the poll thread like every other handler. It filters to the
	// DeathLink tag, ignores our own death echoed back by the server (we carry the
	// tag too), and adds the death to the inbox the game thread drains each frame.
	g_ap->set_bounced_handler([](const nlohmann::json &packet) {
		if (g_rejected || ap_net_in_solo_session())
			return; // a refused seed's DeathLink bounce must not latch; a solo session has none
		if (!packet.contains("tags") || !packet["tags"].is_array())
			return;
		bool isDeath = false;
		for (const auto &t : packet["tags"])
			if (t.is_string() && t.get<std::string>() == "DeathLink")
			{
				isDeath = true;
				break;
			}
		if (!isDeath)
			return;
		if (!packet.contains("data") || !packet["data"].is_object())
			return;
		const auto &d = packet["data"];
		std::string source = (d.contains("source") && d["source"].is_string())
		                         ? d["source"].get<std::string>()
		                         : "";
		// Ignore the server's echo of our own death (no ping-pong with ourselves).
		if (!source.empty() && g_ap && source == g_ap->get_slot())
			return;
		std::string cause = (d.contains("cause") && d["cause"].is_string())
		                        ? d["cause"].get<std::string>()
		                        : "";
		if (AP_DeathLinkInboxPush(&g_dl_inbox, cause.c_str(), source.c_str()))
			std::fprintf(stderr, "[AP NET] deathlink inbox full: oldest undrained death discarded\n");
		std::fprintf(stderr, "[AP NET] deathlink received from '%s': %s\n",
		             source.c_str(), cause.c_str());
	});
	g_host = ap_net_host_of(uri ? uri : "localhost"); // #146: named by the status line
	g_room_endpoint = ap_net_endpoint_of(uri ? uri : "localhost");
	g_retry.start(false); // fresh bounded startup budget for this client run
	g_stop_pending = false;
	g_rejected = false;            // a fresh client run starts admissible
	g_reject_stop_pending = false;
	g_status = AP_NET_STATUS_CONNECTING; // dialing; handlers advance this
	g_last_error.clear();
	return 0;
}

extern "C" void ap_net_connect_slot(const char *slot, const char *password)
{
	g_slot = slot ? slot : "";
	g_password = password ? password : "";
	// Fresh parameters: re-arm the budget + unreachable threshold so a new
	// attempt starts from "Connecting..." rather than inheriting the previous
	// verdict (#146), and the stopped state is cleared for the new dial.
	g_retry.start(false);
	g_stop_pending = false;
	if (g_status == AP_NET_STATUS_UNREACHABLE || g_status == AP_NET_STATUS_RETRY_STOPPED)
		g_status = AP_NET_STATUS_CONNECTING;
}

// Returns 1 once after each fresh slot-connect (then clears the flag). ap_hooks
// uses this to reset its received-item tallies before draining the resent list.
extern "C" int ap_net_take_recv_reset(void)
{
	int r = g_recv_reset ? 1 : 0;
	g_recv_reset = false;
	return r;
}

// Issue #103: every seam that drives socket I/O must swallow exceptions. The
// websocket stack throws on abrupt server loss, these functions are called from
// C frames with no unwind tables, and an escaping exception is std::terminate ->
// abort -- which also bypasses the SEH crash reporter, so the death is silent.
// Catch, log (rate-limited: a dead socket would otherwise log every frame), and
// keep going; apclientpp's own retry machinery recovers the connection.
static void ap_net_note_net_exception(const char *where, const char *what)
{
	static unsigned count = 0;
	if ((count++ & 63u) == 0)
	{
		char line[256];
		std::snprintf(line, sizeof line,
		              "[AP NET] network exception in %s (server connection lost? "
		              "retrying in background): %s (occurrence %u)\n",
		              where, what, count);
		std::fprintf(stderr, "%s", line);
		AP_LogLine(line);
	}
}

#define AP_NET_GUARD(where, body)                                   \
	do                                                              \
	{                                                               \
		try                                                         \
		{                                                           \
			body;                                                   \
		}                                                           \
		catch (const std::exception &e)                             \
		{                                                           \
			ap_net_note_net_exception(where, e.what());             \
		}                                                           \
		catch (...)                                                 \
		{                                                           \
			ap_net_note_net_exception(where, "unknown exception");  \
		}                                                           \
	} while (0)

static void ap_net_apply_retry_stop(void);
static void ap_net_apply_seed_reject(void);

extern "C" void ap_net_poll(void)
{
	if (g_ap)
		AP_NET_GUARD("poll", g_ap->poll());
	// Deferred retry-stop teardown. The socket-error handler only sets the flag:
	// deleting g_ap from inside its own callback is unsafe (the callback runs
	// inside g_ap->poll()). Teardown happens here, on the game thread, after
	// poll() has returned, through the non-reentrant internal path below. The
	// host and the terminal RETRY_STOPPED status are preserved for the menu.
	if (g_stop_pending)
		ap_net_apply_retry_stop();
	// Deferred seed-rejection teardown, same rule: never delete g_ap from the
	// slot-connected callback that raised the refusal.
	if (g_reject_stop_pending)
		ap_net_apply_seed_reject();
	ap_boss_won_flush();
	ap_boss_door_scene_flush();
	ap_doors_flush();
	ap_oxide_scene_flush();
}

// Bounded-retry teardown (2026-08-30).
// Reached from ap_net_poll AFTER g_ap->poll() returns, never from inside a
// handler. It preserves the target endpoint, terminal status, and held checks
// so a later manual Connect can recover the same room safely.
static void ap_net_apply_retry_stop(void)
{
	if (!g_ap)
		return;
	const std::string reason = g_last_error;
	delete g_ap;
	g_ap = nullptr;
	ap_locs_invalidate();
	g_connected = false;
	g_items.clear();
	g_items_player.clear();
	g_items_index.clear();
	g_items_location.clear();
	g_items_flags.clear();
	g_recv_batch_n = 0;
	g_scouts.clear();
	g_scouts_done = false;
	g_pending_checks.clear();
	AP_DeathLinkInboxClear(&g_dl_inbox);
	g_diff_known = false;
	g_char_known = false;
	g_edit_known = false;
	g_statsel_known = false;
	g_statsel_inflight.clear();
	g_status = AP_NET_STATUS_RETRY_STOPPED; // set last: delete may fire handlers
	g_last_error = reason;
	g_retry.start(false); // fresh budget waits inertly until the next manual dial
	g_stop_pending = false;
	// Do not log here: the budget-exhausting socket-error handler already emitted
	// the single terminal summary required by the lifecycle contract.
}

// Seed-rejection teardown (ticket 05). Reached from ap_net_poll AFTER
// g_ap->poll() returns, never from inside the slot-connected callback. Unlike
// the retry-stop path above it PRESERVES the visible AP_NET_STATUS_ERROR and
// the parser's explanation, and it deliberately does NOT clear g_held_checks:
// a held check earned under the same seed/slot can still flush on a later
// reconnect (the held-check identity check discards it for a different seed).
// Deleting g_ap stops apclientpp's own retry machinery, so no automatic
// reconnect happens until the player dials again (ap_net_shutdown/init reset
// the latch).
static void ap_net_apply_seed_reject(void)
{
	g_reject_stop_pending = false;
	if (!g_ap)
		return;
	// Capture the refusal, then latch g_rejected BEFORE delete: the deletion may
	// fire socket/disconnect handlers, and every one of them is guarded on
	// g_rejected so they cannot overwrite the reason.
	const std::string reason = g_last_error;
	g_rejected = true; // latched until a manual reconnect clears it
	delete g_ap;
	g_ap = nullptr;
	ap_locs_invalidate();
	g_connected = false;
	g_items.clear();
	g_items_player.clear();
	g_items_index.clear();
	g_items_location.clear();
	g_items_flags.clear();
	g_recv_batch_n = 0;
	g_scouts.clear();
	g_scouts_done = false;
	g_pending_checks.clear();
	AP_DeathLinkInboxClear(&g_dl_inbox);
	g_diff_known = false;
	g_char_known = false;
	g_edit_known = false;
	g_statsel_known = false;
	g_statsel_inflight.clear();
	g_doors.disconnected();
	ap_fx_store_clear();
	g_doors_sent = 0;
	g_oxide_scene.disconnected();
	g_boss_door_scene.disconnected();
	g_boss_won.disconnected();
	g_final_won.disconnected();
	g_slot_goal = -1;
	g_wumpa.disconnected();
	g_pad_hints.disconnected();
	g_discovery.disconnected();
	// Restore the visible refusal defensively, LAST (a handler fired by delete
	// may have touched either field). The menu keeps showing why the seed was
	// refused.
	g_status = AP_NET_STATUS_ERROR;
	g_last_error = reason;
	g_retry.start(false);
	g_stop_pending = false;
}

extern "C" int ap_net_is_connected(void)
{
	// Admission requires BOTH the explicit accepted-seed latch (g_connected) AND
	// the raw transport state. Raw socket state alone is not admission, and a
	// refused seed is never connected even while its APClient still reports
	// SLOT_CONNECTED in the frames before the deferred teardown.
	if (g_rejected || !g_ap || !g_connected)
		return 0;
	return (g_ap->get_state() == APClient::State::SLOT_CONNECTED) ? 1 : 0;
}

// #89 solo mode: while a solo session runs, every check is appended to the
// room's checks.journal before it is sent, and every journalled check the
// server still lists as missing is sent again on each slot-connect. The solo
// server saves after each check batch; this covers a save lost to a crash.
// Location checks are idempotent, so a resend never duplicates anything.
extern "C" void ap_net_set_check_journal(const char *path, const char *seed)
{
	g_solo_journal_path = path ? path : "";
	g_solo_journal_seed = seed ? seed : "";
}

// UTF-8 path on every platform (the client folder may hold any characters).
static FILE *ap_solo_open_utf8(const std::string &path, const wchar_t *wmode, const char *mode)
{
#ifdef _WIN32
	int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, nullptr, 0);
	if (n <= 0)
		return nullptr;
	std::wstring wide((size_t)n, L'\0');
	MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path.c_str(), -1, &wide[0], n);
	return _wfopen(wide.c_str(), wmode);
#else
	(void)wmode;
	return std::fopen(path.c_str(), mode);
#endif
}

static void ap_solo_journal_append(int64_t code)
{
	if (g_solo_journal_path.empty())
		return;
	// Only checks of the solo room: before the first slot-connect the seed is
	// unknown, and such a check is held for this session anyway.
	if (g_ap && !g_ap->get_seed().empty() && g_ap->get_seed() != g_solo_journal_seed)
		return;
	// The check is still sent when the journal cannot be written: the solo
	// server saves after every check batch, and refusing the check would lose
	// it for certain. The failure is logged.
	const std::string record = AP_SoloJournalRecord(code);
	AP_TIME_NET_PHASE(soloTimer, AP_NET_SOLO_APPEND);
	bool ok = false;
	for (int attempt = 0; attempt < 2 && !ok; attempt++)
	{
		FILE *f = ap_solo_open_utf8(g_solo_journal_path, L"a+b", "a+b");
		if (!f)
			continue;
		// A torn last line from a crash gets its own line ending first, so
		// this record starts on a clean line (the torn one is skipped).
		bool clean = true;
		if (std::fseek(f, -1, SEEK_END) == 0)
			clean = std::fgetc(f) == '\n';
		std::fseek(f, 0, SEEK_END);
		ok = (clean || std::fputc('\n', f) != EOF);
		ok = ok && std::fwrite(record.data(), 1, record.size(), f) == record.size();
		ok = (std::fflush(f) == 0) && ok;
		ok = (std::fclose(f) == 0) && ok;
	}
	if (!ok)
	{
		char line[128];
		std::snprintf(line, sizeof line, "[AP NET] solo journal: could not record check %lld\n", (long long)code);
		AP_LogLine(line);
	}
}

static void ap_solo_journal_resend(const std::string &seed)
{
	if (g_solo_journal_path.empty() || seed != g_solo_journal_seed || !g_ap)
		return;
	FILE *f = ap_solo_open_utf8(g_solo_journal_path, L"rb", "rb");
	if (!f)
		return;
	std::string text;
	char chunk[4096];
	size_t n;
	while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0)
		text.append(chunk, n);
	std::fclose(f);
	std::set<int64_t> missing = g_ap->get_missing_locations();
	ap_locs_refresh();
	std::vector<int64_t> resend = AP_SoloResendSet(AP_SoloJournalParse(text), g_locs_chk, missing);
	if (resend.empty())
		return;
	AP_NET_GUARD("solo_journal_resend", {
		g_ap->LocationChecks(std::list<int64_t>(resend.begin(), resend.end()));
#if defined(CTR_EXPANDED_AP)
		for (auto code : resend) ap_log_arena_check("resent", code);
#endif
		ap_locs_invalidate();
		auto &pending = g_ap->get_receive_own_locations() ? g_sent_unconfirmed : g_pending_checks;
		pending.insert(resend.begin(), resend.end());
	});
	char line[96];
	std::snprintf(line, sizeof line, "[AP NET] solo journal: resent %d check(s)\n", (int)resend.size());
	AP_LogLine(line);
}

// Only missing locations receive a fresh RoomUpdate. Check before writing
// either journal and again on reconnect, when the slot may have changed.
static bool ap_net_skip_check(int64_t code)
{
	if (!g_ap || !g_connected || !g_ap->get_receive_own_locations())
	{
		return false;
	}
	ap_locs_refresh();
	return !g_locs_miss.count(code);
}

static bool ap_net_try_send_location(int64_t code)
{
	if (!(g_ap && g_connected))
		return false;

	bool sent = false;
	AP_NET_GUARD("send_location", {
		const bool waitForServer = g_ap->get_receive_own_locations();
		// The server sends no new RoomUpdate for an already checked code.
		if (ap_net_skip_check(code))
		{
			return true;
		}
		g_ap->LocationChecks({code});
#if defined(CTR_EXPANDED_AP)
		ap_log_arena_check("sent", code);
#endif
		ap_measure_send(code);
		if (waitForServer)
		{
			g_sent_unconfirmed.insert(code);
		}
		else
		{
			g_pending_checks.insert(code);
		}
		// Preserve immediate local feedback until the server confirms.
		if (waitForServer && !g_locs_stale)
		{
			g_locs_chk.insert(code);
			g_locs_miss.erase(code);
			++g_locs_revision;
		}
		else
			ap_locs_invalidate();
		sent = true;
	});
	// #707: a successful call only means the packet was handed to the socket.
	// After a network loss the socket stays "connected" until the ping times
	// out (wswrap: 25 s ping, 10 s pong), and a check written in that window
	// never reaches the server. Keep every sent check with the held checks
	// too, so the next same-seed/slot connect sends it again unless the
	// Connected packet already lists it as checked.
	if (sent)
		g_held_checks.hold(code);
	return sent;
}

extern "C" void ap_net_hold_checks(int hold)
{
	g_hold_checks = hold != 0;
}

extern "C" void ap_net_send_location(long long location_code)
{
	++g_send_attempts;
	if (g_hold_checks)
		return;
	const int64_t code = (int64_t)location_code;
	// While a seed is explicitly rejected, the session is not admitted: do not
	// mutate the held-check queue (which still belongs to the last ACCEPTED
	// seed/slot). Existing held checks are preserved untouched; normal offline
	// retention resumes as soon as the refusal latch is cleared by a manual
	// reconnect.
	if (g_rejected || ap_net_skip_check(code))
		return;
	if (g_journal_timer) g_journal_timer(1);
	ap_solo_journal_append(code);
	bool persisted;
	{
#ifdef CTR_EXPANDED_AP
		AP_TIME_NET_PHASE(hostedTimer, AP_NET_HOSTED_RECORD);
#endif
		persisted = g_hosted_journal.record(code);
	}
	if (!persisted)
		AP_LogLine("[AP NET] could not persist hosted check before sending\n");
	if (g_journal_timer) g_journal_timer(0);
	if (ap_net_try_send_location(code))
		return;
	if (g_ap && g_connected)
	{
		// #188: the guarded call above threw (dying socket) and was logged by
		// AP_NET_GUARD -- fall through to the same retention path as "not
		// connected" instead of dropping the check silently.
	}
	// #188: no live send path right now. Retain the check instead of losing it;
	// it flushes on the next successful slot-connect for this same seed/slot
	// (see set_slot_connected_handler), and is deduped here if the caller's
	// grant path re-fires while still offline.
	g_held_checks.hold(code);
}

extern "C" void ap_net_send_goal(void)
{
	if (!g_hold_checks && g_ap && g_connected)
		AP_NET_GUARD("send_goal", g_ap->StatusUpdate(APClient::ClientStatus::GOAL));
}

extern "C" int ap_net_scout_known(long long location_code, long long *out_item,
                                  int *out_player, unsigned *out_flags)
{
	auto it = g_scouts.find((int64_t)location_code);
	if (it == g_scouts.end())
		return 0;
	if (out_item)
		*out_item = (long long)it->second.item;
	if (out_player)
		*out_player = it->second.player;
	if (out_flags)
		*out_flags = it->second.flags;
	return 1;
}

extern "C" int ap_net_scout_text(long long location_code, char *item_buf,
                                 int item_n, char *player_buf, int player_n)
{
	if (item_buf && item_n > 0)
		item_buf[0] = '\0';
	if (player_buf && player_n > 0)
		player_buf[0] = '\0';
	if (!g_ap)
		return 0;
	auto it = g_scouts.find((int64_t)location_code);
	if (it == g_scouts.end())
		return 0;
	const APClient::NetworkItem &ni = it->second;
	try
	{
		// The item belongs to the game of the player who RECEIVES it. Names come
		// from the DataPackage apclientpp syncs+caches on connect; a name not yet
		// in the package resolves to "Unknown" (the caller maps that to a generic).
		if (item_buf && item_n > 0)
		{
			std::string name = g_ap->get_item_name(ni.item, g_ap->get_player_game(ni.player));
			std::snprintf(item_buf, (size_t)item_n, "%s", name.c_str());
		}
		if (player_buf && player_n > 0)
		{
			std::string alias = g_ap->get_player_alias(ni.player);
			std::snprintf(player_buf, (size_t)player_n, "%s", alias.c_str());
		}
	}
	catch (...)
	{
		return 0;
	}
	return 1;
}

extern "C" int ap_net_hint_count(void)
{
	return g_ap && g_connected && !g_rejected ? g_hint_state : AP_HINTS_UNAVAILABLE;
}

extern "C" int ap_net_hint(int index, APNetHint *out)
{
	if (!out || index < 0 || index >= ap_net_hint_count()) return 0;
	const auto &h = g_hints[index];
	try {
		*out = {};
		out->found = h.found;
		out->local_check = h.finder == g_ap->get_player_number();
		out->local_item = h.recipient == g_ap->get_player_number();
		out->location = h.location;
		const auto item = g_ap->get_item_name(h.item, g_ap->get_player_game(h.recipient));
		const char *local = out->local_check ? ap_content_plan_check_title(h.location) : nullptr;
		const std::string check = local ? local : g_ap->get_location_name(h.location, g_ap->get_player_game(h.finder));
		std::snprintf(out->item, sizeof out->item, "%s", item.c_str());
		std::snprintf(out->check, sizeof out->check, "%s", check.c_str());
		std::snprintf(out->finder, sizeof out->finder, "%s", g_ap->get_player_alias(h.finder).c_str());
		std::snprintf(out->recipient, sizeof out->recipient, "%s", g_ap->get_player_alias(h.recipient).c_str());
		return 1;
	} catch (...) {
		return 0;
	}
}

extern "C" int ap_net_location_checked(long long location_code)
{
	// Admission guard: a refused seed's raw server state must never read as
	// authoritative checked-location state to the game side.
	if (g_rejected || !g_ap)
		return 0;
	ap_locs_refresh();
	return g_locs_chk.count((int64_t)location_code) ? 1 : 0;
}

extern "C" int ap_net_location_exists(long long location_code)
{
	if (g_rejected || !g_ap)
		return 0;
	ap_locs_refresh();
	int64_t code = (int64_t)location_code;
	if (g_locs_chk.count(code))
		return 1;
	return g_locs_miss.count(code) ? 1 : 0;
}

extern "C" int ap_net_location_count(void)
{
	if (g_rejected || !g_ap)
		return 0;
	ap_locs_refresh();
	return (int)(g_locs_chk.size() + g_locs_miss.size());
}

extern "C" int ap_net_checked_count(void)
{
	if (g_rejected || !g_ap)
		return 0;
	ap_locs_refresh();
	return (int)g_locs_chk.size();
}

extern "C" int ap_net_self_slot(void)
{
	return g_ap ? g_ap->get_player_number() : -1;
}

extern "C" int ap_net_player_count(void)
{
	return g_ap ? (int)g_ap->get_players().size() : 0;
}

// #124: the slot-info half of the classified-display gate. The Connected packet
// carries both the player list and the per-slot game names, so once our own slot
// resolves to a game name the table is usable for every slot. Without this gate
// the first glow frames after a connect would resolve every peer's game as
// unknown and flicker between the other-game and CTR-peer presentations.
extern "C" int ap_net_slot_info_ready(void)
{
	if (!g_ap || !g_connected)
		return 0;
	try
	{
		if (g_ap->get_players().empty())
			return 0;
		return g_ap->get_player_game(g_ap->get_player_number()).empty() ? 0 : 1;
	}
	catch (...)
	{
		return 0;
	}
}

// 1 if `player` plays Crash Team Racing (a CTR peer), 0 for any other game and
// for a slot that does not resolve. Callers must gate on ap_net_slot_info_ready()
// first: before slot info lands, an unresolved slot is indistinguishable from a
// genuine other-game slot.
extern "C" int ap_net_player_is_ctr(int player)
{
	if (!g_ap)
		return 0;
	try
	{
		return g_ap->get_player_game(player) == "Crash Team Racing" ? 1 : 0;
	}
	catch (...)
	{
		return 0;
	}
}

extern "C" int ap_net_scouts_ready(void)
{
	// True only once the LocationInfo reply to the connect-time LocationScouts has
	// been fully processed (issue #85). The verifier banks own items from the scout
	// cache, so a partially-filled cache would drop banked items -- "cache
	// non-empty" is too weak a predicate now. One request -> one reply, so
	// g_scouts_done flips exactly when the cache is complete.
	return g_scouts_done ? 1 : 0;
}

// Number of own location checks sent whose ReceivedItems echo has not yet drained
// (issue #85). The verifier withholds the solo "not completable" banner while this
// is non-zero so a transient send->receive snapshot cannot flash a false warning.
extern "C" int ap_net_checks_in_flight(void)
{
	if (g_ap && g_ap->get_receive_own_locations())
	{
		return (int)g_sent_unconfirmed.size();
	}
	return (int)g_pending_checks.size();
}

extern "C" int ap_net_status(void)
{
	return g_status;
}

extern "C" const char *ap_net_last_error(void)
{
	return g_last_error.c_str();
}

extern "C" int ap_net_host(char *buf, int n)
{
	if (!buf || n <= 0)
		return 0;
	std::snprintf(buf, (size_t)n, "%s", g_host.c_str());
	return buf[0] != '\0';
}

extern "C" int ap_net_room_endpoint(char *buf, int n)
{
	if (buf == nullptr || n <= 0)
		return 0;
	std::snprintf(buf, (size_t)n, "%s", g_room_endpoint.c_str());
	return !g_room_endpoint.empty();
}

extern "C" int ap_net_feed_room_instance(uint64_t *instance)
{
	if (!g_connected || !g_feed_room_known)
		return 0;
	*instance = g_feed_room_instance;
	return 1;
}

extern "C" int ap_net_drain_items(long long *out, int max)
{
	int n = 0;
	g_recv_batch_n = 0;
	while (n < max && !g_items.empty())
	{
		out[n] = g_items.front();
		g_items.pop_front();
		int       pl = -1;
		long long ix = -1;
		long long lc = -1;
		unsigned  fl = 0;
		if (!g_items_player.empty())
		{
			pl = g_items_player.front();
			g_items_player.pop_front();
		}
		if (!g_items_index.empty())
		{
			ix = g_items_index.front();
			g_items_index.pop_front();
		}
		if (!g_items_location.empty())
		{
			lc = g_items_location.front();
			g_items_location.pop_front();
		}
		if (!g_items_flags.empty())
		{
			fl = g_items_flags.front();
			g_items_flags.pop_front();
		}
		if (n < (int)(sizeof g_recv_batch_player / sizeof g_recv_batch_player[0]))
		{
			g_recv_batch_player[n] = pl;
			g_recv_batch_index[n] = ix;
			g_recv_batch_location[n] = lc;
			g_recv_batch_flags[n] = fl;
			g_recv_batch_n = n + 1;
		}
		n++;
	}
	return n;
}

static void ap_doors_flush()
{
	if (!g_ap || !g_connected || !g_doors.barrier || !g_doors.valid) return;
	if (!ctr_cfg_active() || ctr_cfg.schema_newer) return;
	unsigned bits = g_doors.pending & ~g_doors_sent;
	if (!bits) return;
	AP_NET_GUARD("doors_set", {
		APClient::DataStorageOperation op;
		op.operation = "or"; op.value = bits;
		if (g_ap->Set(g_doors.key, 0, true, {op})) g_doors_sent |= bits;
	});
}

extern "C" int ap_net_fx_store(int which, long long *value, unsigned *rev)
{
	if (which < 0 || which >= AP_NET_FX_COUNT)
		return AP_FXM_STORE_PENDING;
	const APFxStore &s = g_fx_store[which];
	if (value)
		*value = s.value;
	if (rev)
		*rev = s.rev;
	return s.state;
}

extern "C" void ap_net_fx_store_write(int which, long long value, const char *op)
{
	if (!g_ap || !g_connected || which < 0 || which >= AP_NET_FX_COUNT ||
	    g_fx_store[which].key.empty() || op == nullptr)
		return;
	// The default is the marker's "nothing" value, so `max` on an absent key
	// lands on `value`. want_reply: the SetReply confirms a migrated value.
	const long long empty = which == AP_NET_FX_EFFECT ? -1 : 0;
	AP_NET_GUARD("fx_store_set", {
		APClient::DataStorageOperation o;
		o.operation = op;
		o.value = value;
		g_ap->Set(g_fx_store[which].key, empty, true, {o});
	});
}

extern "C" int ap_net_doors_ready(void)
{
	return g_connected && g_doors.barrier && g_doors.valid && g_items.empty() && !g_recv_reset;
}
extern "C" unsigned ap_net_doors_history(void) { return g_doors.history | g_doors.pending; }
extern "C" unsigned ap_net_doors_session(void) { return g_recv_reset ? 0 : g_doors.session; }
extern "C" void ap_net_doors_mark_session(unsigned bit) { if (ap_net_doors_ready()) g_doors.session |= bit & 15u; }
extern "C" void ap_net_doors_record(unsigned bit)
{
	if (g_doors.identity.empty() || g_recv_reset) return;
	unsigned before = g_doors.session;
	g_doors.record(bit); ap_doors_flush();
	if (before != g_doors.session) {
		char line[128];
		std::snprintf(line, sizeof line, "[AP DOOR] completed bit=%x session=%x pending=%x ready=%d\n", bit, g_doors.session, g_doors.pending, ap_net_doors_ready());
		AP_LogLine(line);
	}
}

// #377: send a locally recorded scene play once the Get barrier has passed.
// Kept pending across a disconnect and flushed after the next Get reply for the
// same room, seed, team and slot; a different room discards it in connect().
static void ap_oxide_scene_flush()
{
	if (!g_ap || !g_connected || g_rejected || !g_oxide_scene.wantsSend()) return;
	if (!ctr_cfg_active() || ctr_cfg.schema_newer) return;
	AP_NET_GUARD("oxide_scene_set", {
		APClient::DataStorageOperation op;
		op.operation = "or"; op.value = g_oxide_scene.pending;
		if (g_ap->Set(g_oxide_scene.key, 0, true, {op})) g_oxide_scene.sent = true;
	});
}

extern "C" int ap_net_oxide_scene_known(void)
{
	return g_connected && !g_rejected && g_oxide_scene.known();
}
extern "C" int ap_net_oxide_scene_seen(void) { return g_oxide_scene.seen(); }
extern "C" void ap_net_oxide_scene_record(void)
{
	if (g_rejected || !g_oxide_scene.record(AP_OXIDE_FLAG_SCENE)) return;
	char line[128];
	std::snprintf(line, sizeof line, "[AP OXIDE SCENE] played; recording seen (known=%d)\n",
	              (int)g_oxide_scene.known());
	AP_LogLine(line);
	ap_oxide_scene_flush();
}
extern "C" int ap_net_oxide_open_msg_shown(void)
{
	return g_oxide_scene.has(AP_OXIDE_FLAG_OPEN_MSG);
}
extern "C" void ap_net_oxide_open_msg_record(void)
{
	if (g_rejected || !g_oxide_scene.record(AP_OXIDE_FLAG_OPEN_MSG)) return;
	char line[128];
	std::snprintf(line, sizeof line, "[AP OXIDE SCENE] open message shown; recording (known=%d)\n",
	              (int)g_oxide_scene.known());
	AP_LogLine(line);
	ap_oxide_scene_flush();
}

// #377: the boss-door scene flag, sent exactly like the Oxide scene flag above.
static void ap_boss_door_scene_flush()
{
	if (!g_ap || !g_connected || g_rejected || !g_boss_door_scene.wantsSend()) return;
	if (!ctr_cfg_active() || ctr_cfg.schema_newer) return;
	AP_NET_GUARD("boss_door_scene_set", {
		APClient::DataStorageOperation op;
		op.operation = "or"; op.value = g_boss_door_scene.pending;
		if (g_ap->Set(g_boss_door_scene.key, 0, true, {op})) g_boss_door_scene.sent = true;
	});
}

extern "C" int ap_net_boss_door_scene_known(void)
{
	return g_connected && !g_rejected && g_boss_door_scene.known();
}
extern "C" int ap_net_boss_door_scene_seen(int hub) { return g_boss_door_scene.seenHub(hub); }
extern "C" void ap_net_boss_door_scene_record(int hub)
{
	if (g_rejected || !g_boss_door_scene.recordHub(hub)) return;
	char line[128];
	std::snprintf(line, sizeof line, "[AP BOSS DOOR SCENE] hub %d played; recording seen (known=%d)\n",
	              hub, (int)g_boss_door_scene.known());
	AP_LogLine(line);
	ap_boss_door_scene_flush();
}

// #458: personally won boss races and N. Oxide's Challenge, sent exactly like
// the boss-door scene flag above (ap/ap_boss_won_flags.h).
static void ap_boss_won_flush()
{
	if (!g_ap || !g_connected || g_rejected || (!g_boss_won.wantsSend() && !g_final_won.wantsSend())) return;
	if (!ctr_cfg_active() || ctr_cfg.schema_newer) return;
	APSceneSeenFlags *records[] = {&g_boss_won, &g_final_won};
	for (auto *record : records) {
		if (!record->wantsSend()) { continue; }
		AP_NET_GUARD("boss_won_set", {
			APClient::DataStorageOperation op;
			op.operation = "or"; op.value = record->pending;
			if (g_ap->Set(record->key, 0, true, {op})) record->sent = true;
		});
	}
}

extern "C" int ap_net_slot_goal(void)
{
	return g_connected && !g_rejected ? g_slot_goal : -1;
}

extern "C" int ap_net_goal_cleanup(void)
{
	return g_goal_cleanup;
}

extern "C" int ap_net_final_won(void)
{
	return !g_rejected && g_final_won.has(1);
}

extern "C" void ap_net_record_final_win(void)
{
	if (!g_rejected && g_final_won.record(1)) { ap_boss_won_flush(); }
}

// The one-time migration for a seed played before this key existed: the boss
// locations (and, outside any_percent, N. Oxide's Challenge) already checked
// on the server. Called from the Get reply, after Connected filled the checked
// set and slot_data was parsed.
static unsigned ap_boss_won_migration_bits()
{
	unsigned checked = 0;
	ap_locs_refresh();
	for (int b = 0; b < AP_BOSS_WON_BOSS_COUNT; b++)
		if (g_locs_chk.count((int64_t)AP_BOSS_WON_LOCATION_CODE(b)))
			checked |= AP_BOSS_WON_BIT(b);
	if (g_locs_chk.count((int64_t)AP_BOSS_WON_OXIDE_FIRST_CODE))
		checked |= AP_BOSS_WON_OXIDE_FIRST;
	unsigned bits = AP_BossWonMigrationBits(checked, ctr_cfg_active() ? ctr_cfg.goal_oxide : 0);
	char line[128];
	std::snprintf(line, sizeof line,
	              "[AP BOSS WON] key absent: one-time copy of checked bosses, checked=%u bits=%u\n",
	              checked, bits);
	AP_LogLine(line);
	return bits;
}

extern "C" int ap_net_boss_won_known(void)
{
	return g_connected && !g_rejected && g_boss_won.known();
}
extern "C" unsigned ap_net_boss_won_bits(void)
{
	return g_rejected ? 0u : g_boss_won.bits;
}
extern "C" void ap_net_boss_won_record(unsigned bit)
{
	if (g_rejected || !g_boss_won.record(bit)) return;
	char line[128];
	std::snprintf(line, sizeof line, "[AP BOSS WON] bit %u won; recording (known=%d)\n",
	              bit, (int)g_boss_won.known());
	AP_LogLine(line);
	ap_boss_won_flush();
}

// #249: the Wumpa Shop wallet (ap/ap_wumpa_ledger.h). Banking is flushed with
// "max"; a refused purchase is undone with "pop".
static void ap_wumpa_flush()
{
	if (!g_ap || !g_connected || g_rejected) return;
	if (!ctr_cfg_active() || ctr_cfg.schema_newer) return;
	if (g_wumpa.bankWantsSend()) {
		AP_NET_GUARD("wumpa_bank_set", {
			APClient::DataStorageOperation op;
			op.operation = "max"; op.value = g_wumpa.lifetime;
			if (g_ap->Set(g_wumpa.bankKey, 0, true, {op})) g_wumpa.bankSent = true;
		});
	}
	std::vector<long long> undo = g_wumpa.rollbacks;
	for (long long code : undo) {
		AP_NET_GUARD("wumpa_shop_pop", {
			APClient::DataStorageOperation op;
			op.operation = "pop"; op.value = std::to_string(code);
			if (g_ap->Set(g_wumpa.shopKey, nlohmann::json::object(), true, {op}))
				g_wumpa.rollbackSent(code);
		});
	}
}

// Every bought slot whose check the server does not have yet: sent again on
// each connect, so a crash between paying and checking costs nothing.
static void ap_wumpa_resend_paid()
{
	if (!g_ap || !g_connected || g_rejected || !g_wumpa.shopKnown()) return;
	ap_locs_refresh();
	auto done = [](long long code) {
		return g_locs_chk.count((int64_t)code) != 0 || g_locs_miss.count((int64_t)code) == 0;
	};
	// A purchase another client outspent may still be in the wallet if that
	// client stopped before undoing it. Send nothing while the wallet is
	// overspent: the purchases wait until banking pays for them.
	if (g_wumpa.overspent()) {
		char line[128];
		std::snprintf(line, sizeof line, "[AP WUMPA SHOP] wallet overspent by %lld: unchecked purchases wait\n",
		              -g_wumpa.balance());
		AP_LogLine(line);
		return;
	}
	std::vector<long long> unsent = g_wumpa.unsentPaid(done);
	for (long long code : unsent) {
		char line[128];
		std::snprintf(line, sizeof line, "[AP WUMPA SHOP] resending the check of bought slot %lld\n", code);
		AP_LogLine(line);
		ap_net_try_send_location((int64_t)code);
	}
}

extern "C" void ap_net_wumpa_credit(int n)
{
	if (g_rejected || n <= 0) return;
	g_wumpa.credit(n);
	ap_wumpa_flush();
}
extern "C" long long ap_net_wumpa_lifetime(void)
{
	return g_rejected ? 0 : g_wumpa.shownLifetime();
}
extern "C" long long ap_net_wumpa_balance(void)
{
	return g_rejected ? 0 : g_wumpa.balance();
}
extern "C" int ap_net_wumpa_ready(void)
{
	return g_ap && g_connected && !g_rejected && g_wumpa.bankKnown() && g_wumpa.shopKnown();
}
extern "C" int ap_net_wumpa_bought(long long code)
{
	return !g_rejected && g_wumpa.isBought(code);
}
extern "C" int ap_net_wumpa_pending(void)
{
	return !g_rejected && (g_wumpa.pendingCode >= 0 || !g_wumpa.rollbacks.empty());
}
extern "C" int ap_net_wumpa_buy(long long code, int price, int unlock)
{
	if (!g_ap || !g_connected || g_rejected) return APWumpaLedger::BUY_NOT_READY;
	if (!ctr_cfg_active() || ctr_cfg.schema_newer) return APWumpaLedger::BUY_NOT_READY;
	ap_locs_refresh();
	if (g_locs_miss.count((int64_t)code) == 0 && g_locs_chk.count((int64_t)code) == 0)
		return APWumpaLedger::BUY_NOT_READY; // not a location of this slot
	int r = g_wumpa.tryBuy(code, price, unlock, g_locs_chk.count((int64_t)code) != 0);
	if (r != APWumpaLedger::BUY_OK) return r;
	bool sent = false;
	AP_NET_GUARD("wumpa_shop_buy", {
		APClient::DataStorageOperation op;
		op.operation = "update";
		op.value = nlohmann::json::object({{std::to_string(code), price}});
		sent = g_ap->Set(g_wumpa.shopKey, nlohmann::json::object(), true, {op});
	});
	if (!sent) {
		g_wumpa.pendingCode = -1; g_wumpa.pendingPrice = 0;
		return APWumpaLedger::BUY_NOT_READY;
	}
	char line[128];
	std::snprintf(line, sizeof line, "[AP WUMPA SHOP] buying %lld for %d\n", code, price);
	AP_LogLine(line);
	return r;
}
// Hint the given shop codes to their owners (LocationScouts, create_as_hint 2:
// only new hints are announced). Returns whether the client submitted them.
extern "C" int ap_net_wumpa_hint(const long long *codes, int n)
{
	if (!g_ap || !g_connected || g_rejected || codes == nullptr || n <= 0) return 0;
	std::list<int64_t> locs;
	for (int i = 0; i < n; ++i) locs.push_back((int64_t)codes[i]);
	int submitted = 0;
	AP_NET_GUARD("wumpa_shop_hint", {
		g_ap->LocationScouts(locs, 2);
		submitted = 1;
	});
	return submitted;
}

// Hidden Mode. Sent again on the next connection when this one ends first.
static void ap_discovery_flush()
{
	if (!g_ap || !g_connected || !g_discovery.ready || g_discovery.pending.empty()) return;
	AP_NET_GUARD("discovery_set", {
		APClient::DataStorageOperation op;
		op.operation = "update";
		op.value = g_discovery.update();
		g_ap->Set(g_discovery.key, nlohmann::json::object(), true, {op});
	});
}
extern "C" int ap_net_discovered(int id) { return g_discovery.has(id) ? 1 : 0; }
extern "C" int ap_net_discoveries_ready(void) { return !ap_content_plan_hidden()->present || g_discovery.ready; }
extern "C" void ap_net_discover(int id)
{
	if (g_discovery.key.empty() || !g_discovery.record(id)) return;
	ap_discovery_flush();
}

// #124 Pad Approach Hints: hint the codes of open, unchecked locations of a
// pad the player is standing at, minus those the room latch already holds
// (ap_pad_hints_logic.h). LocationScouts with create_as_hint 2 creates the
// hints and announces only new ones; the latch is updated in the same pass so
// no code is sent twice. Returns how many codes were sent.
static int ap_pad_hint_latched(int64_t code, void *) { return g_pad_hints.has(code) ? 1 : 0; }

extern "C" int ap_net_pad_hints_ready(void)
{
	return g_ap && g_connected && !g_rejected && g_pad_hints.ready() ? 1 : 0;
}

extern "C" int ap_net_pad_approach_hint(int physLevelID, const int64_t *open, int n)
{
	if (!ap_net_pad_hints_ready() || open == nullptr || n <= 0) return 0;
	std::vector<int64_t> pick((size_t)n);
	int count = AP_PadHint_Select(open, n, ap_pad_hint_latched, nullptr, pick.data(), n);
	if (count <= 0) return 0;
	std::list<int64_t> locs(pick.begin(), pick.begin() + count);
	bool sent = false;
	AP_NET_GUARD("pad_approach_hint", {
		// Create the permanent server hints before recording that they were
		// sent. A send exception must never persist an unsent hint as done.
		g_ap->LocationScouts(locs, 2);
		APClient::DataStorageOperation op;
		op.operation = "update";
		op.value = g_pad_hints.mark(pick.data(), count);
		g_ap->Set(g_pad_hints.key, nlohmann::json::object(), false, {op});
		sent = true;
	});
	char line[128];
	std::snprintf(line, sizeof line, "[AP PAD HINTS] pad %d: hinting %d location(s)%s\n", physLevelID, count,
	              sent ? "" : " (send failed)");
	AP_LogLine(line);
	return sent ? count : 0;
}

extern "C" void ap_net_difficulty_subscribe(int slot_default)
{
	if (!g_ap || !g_connected)
		return;
	// Seed the slot_data default so it is effective before the Get returns; a
	// stored per-slot override (if any) overwrites it via the retrieved handler.
	if (slot_default >= 0)
	{
		g_diff_value = slot_default;
		g_diff_known = true;
	}
	AP_NET_GUARD("difficulty_subscribe", {
		const std::string key = ap_diff_key();
		g_ap->SetNotify({key});
		g_ap->Get({key});
	});
}

extern "C" void ap_net_difficulty_set(int value)
{
	if (!g_ap || !g_connected)
		return;
	// replace: write value unconditionally; default seeds the key if it is unset.
	AP_NET_GUARD("difficulty_set", {
		APClient::DataStorageOperation op;
		op.operation = "replace";
		op.value = value;
		g_ap->Set(ap_diff_key(), value, false, {op});
	});
	g_diff_value = value;
	g_diff_known = true;
}

extern "C" void ap_net_character_subscribe(int slot_default)
{
	if (!g_ap || !g_connected)
		return;
	// Seed the seed's own starting racer so it is effective before the Get
	// round-trips; a stored per-slot value (i.e. you already swapped in an
	// earlier session) overwrites it through the retrieved handler.
	//
	// ONLY when nothing is known yet. This runs again on every fresh
	// slot-connect, and apclientpp's automatic reconnect after a transient drop
	// reaches here WITHOUT the shutdown that clears g_char_known -- so an
	// unconditional seed overwrote the known stored racer with the seed's
	// starter and bumped the revision, and the re-armed seat machine seated the
	// starter over the racer the player was actually driving (observed live
	// 2026-08-21, mid-race after a full disconnect/reconnect). A known value is
	// already the best answer until the Get reply refreshes it; same-slot
	// reconnects keep it, and a slot/server switch goes through
	// ap_net_shutdown, which clears g_char_known and re-enables the seed.
	if (slot_default >= 0 && slot_default < AP_CUSTOM_RACER_FIRST + ctr_cfg.custom_racer_count && !g_char_known)
	{
		g_char_value = slot_default;
		g_char_known = true;
		g_char_rev++;
	}
	AP_NET_GUARD("character_subscribe", {
		const std::string key = ap_char_key();
		g_ap->SetNotify({key});
		g_ap->Get({key});
	});
}

extern "C" void ap_net_character_set(int characterID)
{
	if (!g_ap || !g_connected)
		return;
	if (characterID < 0 || characterID >= AP_CUSTOM_RACER_FIRST + ctr_cfg.custom_racer_count)
		return;
	AP_NET_GUARD("character_set", {
		APClient::DataStorageOperation op;
		op.operation = "replace";
		op.value = characterID;
		g_ap->Set(ap_char_key(), characterID, false, {op});
	});
	g_char_value = characterID;
	g_char_known = true;
}

extern "C" int ap_net_character_known(int *out)
{
	if (!g_char_known)
		return 0;
	if (out)
		*out = g_char_value;
	return 1;
}

extern "C" unsigned ap_net_character_revision(void)
{
	return g_char_rev;
}

extern "C" void ap_net_editstats_subscribe(void)
{
	if (!g_ap || !g_connected)
		return;
	AP_NET_GUARD("editstats_subscribe", {
		const std::string key = ap_edit_key();
		g_ap->SetNotify({key});
		g_ap->Get({key});
	});
}

extern "C" void ap_net_editstats_set(const int *values, int n)
{
	if (!g_ap || !g_connected)
		return;
	if (values == 0 || n != (int)ap_stats_count())
		return;
	// Never STORE what we would refuse to LOAD. The game side's deltas are
	// shorts bounded by the stat table's own caps, so this cannot fire in
	// practice; if it ever does, the bug is upstream and writing an unloadable
	// package would hide it behind a package that silently stops restoring.
	for (int i = 0; i < n; i++)
	{
		if (!ap_editstat_value_ok((long long)values[i]))
		{
			std::fprintf(stderr,
			             "[AP NET] refusing to store an out-of-range editable stat delta "
			             "(index %d = %d, bound %d..%d)\n",
			             i, values[i], AP_NET_EDITSTAT_MIN, AP_NET_EDITSTAT_MAX);
			return;
		}
	}
	nlohmann::json arr = nlohmann::json::array();
	for (int i = 0; i < n; i++)
		arr.push_back(values[i]);
	AP_NET_GUARD("editstats_set", {
		APClient::DataStorageOperation op;
		op.operation = "replace";
		op.value = arr;
		g_ap->Set(ap_edit_key(), arr, false, {op});
	});
	for (int i = 0; i < n; i++)
		g_edit_value[i] = values[i];
	g_edit_known = true;
	// Same reasoning as the racer: our own write needs no re-apply, so the
	// revision is not bumped here.
}

extern "C" int ap_net_editstats_known(int *out, int n)
{
	if (!g_edit_known || out == 0 || n != (int)ap_stats_count())
		return 0;
	for (int i = 0; i < n; i++)
		out[i] = g_edit_value[i];
	return 1;
}

extern "C" unsigned ap_net_editstats_revision(void)
{
	return g_edit_rev;
}

extern "C" void ap_net_statselect_subscribe(void)
{
	if (!g_ap || !g_connected)
		return;
	AP_NET_GUARD("statselect_subscribe", {
		const std::string key = ap_statsel_key();
		g_ap->SetNotify({key});
		g_ap->Get({key});
	});
}

extern "C" void ap_net_statselect_set(const int *values, int n)
{
	if (!g_ap || !g_connected)
	{
		// Not stored: the next connect restores the server's copy. Said in the
		// log so a lost change is visible rather than silent.
		std::fprintf(stderr, "[AP NET] rank selection changed while not connected; "
		                     "it is not saved to the server\n");
		return;
	}
	if (values == 0 || n != (int)ap_stats_count())
		return;
	// Never store what we would refuse to load.
	for (int i = 0; i < n; i++)
	{
		if (!AP_StatSel_ValueOk((long long)values[i]))
		{
			std::fprintf(stderr,
			             "[AP NET] refusing to store an out-of-range rank selection "
			             "(index %d = %d)\n", i, values[i]);
			return;
		}
	}
	nlohmann::json arr = nlohmann::json::array();
	for (int i = 0; i < n; i++)
		arr.push_back(values[i]);
	AP_NET_GUARD("statselect_set", {
		APClient::DataStorageOperation op;
		op.operation = "replace";
		op.value = arr;
		g_ap->Set(ap_statsel_key(), arr, false, {op});
	});
	g_statsel_inflight.emplace_back(values, values + n);
	if (g_statsel_inflight.size() > 64)
		g_statsel_inflight.pop_front(); // a server that never echoes must not grow this forever
	for (int i = 0; i < n; i++)
		g_statsel_value[i] = values[i];
	g_statsel_known = true;
	// Our own write needs no re-apply, so the revision is not bumped here.
}

extern "C" int ap_net_statselect_known(int *out, int n)
{
	if (!g_statsel_known || out == 0 || n != (int)ap_stats_count())
		return 0;
	for (int i = 0; i < n; i++)
		out[i] = g_statsel_value[i];
	return 1;
}

extern "C" unsigned ap_net_statselect_revision(void)
{
	return g_statsel_rev;
}

extern "C" int ap_net_difficulty_known(int *out)
{
	if (!g_diff_known)
		return 0;
	if (out)
		*out = g_diff_value;
	return 1;
}

// Sender slot / server index for position `pos` of the most recent drain batch
// (valid until the next ap_net_drain_items call). -1 if pos is out of range.
extern "C" int ap_net_recv_batch_player(int pos)
{
	return (pos >= 0 && pos < g_recv_batch_n) ? g_recv_batch_player[pos] : -1;
}

extern "C" long long ap_net_recv_batch_index(int pos)
{
	return (pos >= 0 && pos < g_recv_batch_n) ? g_recv_batch_index[pos] : -1;
}

// Source location for position `pos` of the most recent drain batch (valid until
// the next ap_net_drain_items call). <= 0 = starting inventory / server grant. The
// seed verifier's foreign classifier (issue #85) uses this. -1 if pos out of range.
extern "C" long long ap_net_recv_batch_location(int pos)
{
	return (pos >= 0 && pos < g_recv_batch_n) ? g_recv_batch_location[pos] : -1;
}

// AP classification flags for position `pos` of the most recent drain batch
// (valid until the next ap_net_drain_items call). 0 = filler, matching a
// missing/unknown flags fallback. Used by the hub item feed (issue #195).
extern "C" unsigned ap_net_recv_batch_flags(int pos)
{
	return (pos >= 0 && pos < g_recv_batch_n) ? g_recv_batch_flags[pos] : 0;
}

// Resolve a RECEIVED item into display strings: the item name (in this slot's own
// game, since we are the receiver) and the sending player's alias. Returns 1 on
// success, 0 if not connected (both buffers set to ""). A name missing from the
// synced DataPackage resolves to "Unknown"; the caller substitutes a generic.
extern "C" int ap_net_item_text(long long item_id, int sender_slot, char *item_buf,
                                int item_n, char *player_buf, int player_n)
{
	if (item_buf && item_n > 0)
		item_buf[0] = '\0';
	if (player_buf && player_n > 0)
		player_buf[0] = '\0';
	if (!g_ap)
		return 0;
	try
	{
		if (item_buf && item_n > 0)
		{
			std::string name =
			    g_ap->get_item_name(item_id, g_ap->get_player_game(g_ap->get_player_number()));
			std::snprintf(item_buf, (size_t)item_n, "%s", name.c_str());
		}
		if (player_buf && player_n > 0)
		{
			std::string alias = g_ap->get_player_alias(sender_slot);
			std::snprintf(player_buf, (size_t)player_n, "%s", alias.c_str());
		}
	}
	catch (...)
	{
		return 0;
	}
	return 1;
}

// ── DeathLink (issue #6) ──

// A Play Solo session has no other players, whatever the room says: no tag, no
// death sent, none taken in. A call rather than a copied flag, so a session that
// ends in the same frame as the next connection leaves nothing stale behind.
extern "C" void ap_net_set_solo_session_query(int (*active)(void))
{
	g_solo_session = active;
}

// Box Author Mode (ap/ap_author.c) registers a reason while it is on; every
// dial asks it first. A call, like the solo query, so the answer is never a
// stale copy of the switch.
static const char *(*g_dial_block)(void) = nullptr;

extern "C" void ap_net_set_dial_block_query(const char *(*reason)(void))
{
	g_dial_block = reason;
}

extern "C" int ap_net_dial_blocked(void)
{
	const char *why = g_dial_block ? g_dial_block() : nullptr;
	char line[160];

	if (why == nullptr)
		return 0;
	g_status = AP_NET_STATUS_ERROR;
	g_last_error = why;
	std::snprintf(line, sizeof line, "[AP NET] not connecting: %s\n", why);
	AP_LogLine(line);
	return 1;
}

// Add the "DeathLink" connection tag on top of the base "AP" tag so the server
// relays deaths to us. ConnectUpdate replaces the whole tag set, so both tags are
// re-declared; items_handling is left unchanged (send_items_handling = false).
// Called by the game side after slot_data is parsed, only when death_link != off.
// Seed + slot name of the connected room. Used as the one-shot-effect dedup
// key (traps/wumpa replay suppression, ap_hooks.c). Empty/0 until connected.
extern "C" int ap_net_seed_name(char *buf, int n)
{
	if (!buf || n <= 0)
		return 0;
	buf[0] = '\0';
	if (!g_ap)
		return 0;
	try
	{
		std::snprintf(buf, (size_t)n, "%s", g_ap->get_seed().c_str());
	}
	catch (...)
	{
		return 0;
	}
	return buf[0] != '\0';
}

extern "C" int ap_net_slot_name(char *buf, int n)
{
	if (!buf || n <= 0)
		return 0;
	buf[0] = '\0';
	if (!g_ap)
		return 0;
	try
	{
		std::snprintf(buf, (size_t)n, "%s", g_ap->get_slot().c_str());
	}
	catch (...)
	{
		return 0;
	}
	return buf[0] != '\0';
}

// Hash of the full seed and slot names (no truncation), for the race stakes
// latch. 0 and *out untouched when either name is unknown.
extern "C" int ap_net_identity_hash(unsigned long long *out)
{
	if (!out || !g_ap)
		return 0;
	try
	{
		return AP_WinStakesIdentHash(g_ap->get_seed().c_str(), g_ap->get_slot().c_str(), out);
	}
	catch (...)
	{
		return 0;
	}
}

extern "C" void ap_net_deathlink_enable(void)
{
	if (ap_net_in_solo_session())
		return;
	if (!g_ap)
		return;
	AP_NET_GUARD("deathlink_enable", {
		g_ap->ConnectUpdate(false, 0, true, {"AP", "DeathLink"});
		std::fprintf(stderr, "[AP NET] DeathLink tag enabled\n");
	});
}

// Remove the "DeathLink" tag again (runtime toggle). ConnectUpdate replaces the
// whole tag set, so the base "AP" tag is re-declared alone.
extern "C" void ap_net_deathlink_disable(void)
{
	if (!g_ap)
		return;
	AP_NET_GUARD("deathlink_disable", {
		g_ap->ConnectUpdate(false, 0, true, {"AP"});
		std::fprintf(stderr, "[AP NET] DeathLink tag disabled\n");
	});
}

// Send a death as a tagged Bounce. cause is a short verb phrase (e.g. "was blown
// up by a bomb"); the slot name is prepended so other clients render the standard
// "<player> <cause>" line. No-op unless slot-connected.
extern "C" void ap_net_deathlink_send(const char *cause)
{
	if (!g_ap || !g_connected || ap_net_in_solo_session())
		return;
	AP_NET_GUARD("deathlink_send", {
		std::string slot = g_ap->get_slot();
		nlohmann::json data;
		data["time"] = (double)std::time(nullptr);
		data["source"] = slot;
		if (cause && cause[0])
			data["cause"] = slot + " " + cause;
		else
			data["cause"] = slot + " wiped out";
		g_ap->Bounce(data, {}, {}, {"DeathLink"});
		std::fprintf(stderr, "[AP NET] deathlink sent: %s\n",
		             data["cause"].get<std::string>().c_str());
	});
}

// Take the oldest undrained inbound death. Returns 1 (and copies the cause and
// source strings, truncated to fit) if one was waiting, 0 when none is left.
extern "C" int ap_net_deathlink_take(char *cause_buf, int cause_n, char *source_buf, int source_n)
{
	return AP_DeathLinkInboxTake(&g_dl_inbox, cause_buf, cause_n, source_buf, source_n);
}

// Deaths the full inbox discarded since the last call (0 when none), so the
// game thread can show one ignored popup for them.
extern "C" int ap_net_deathlink_take_dropped(void)
{
	return AP_DeathLinkInboxTakeDropped(&g_dl_inbox);
}

extern "C" void ap_net_shutdown(void)
{
#ifdef CTR_EXPANDED_AP
	std::fill(g_password.begin(), g_password.end(), '\0');
	g_password.clear();
#endif
	g_hosted_journal.clearBinding();
	g_sent_unconfirmed.clear();
	if (g_ap)
	{
		// This closes a live socket and polls it down (wswrap_websocketpp.hpp:
		// 428-451), so it looks like it could re-enter a half-destroyed
		// APClient: ~APClient is defaulted (apclient.hpp:223) and therefore
		// destroys every handler std::function (:1807-1823) and _seed (:1833)
		// BEFORE _ws (:1803), while the connection still holds the handler
		// lambdas websocketpp snapshotted at creation (endpoint_impl.hpp:59-68),
		// which cleanup()'s handler clearing does not reach. It does not happen:
		// wswrap nulls impl->second before it polls (wswrap_websocketpp.hpp:431)
		// and every one of those lambdas is gated on impl->second, so none of
		// them ever calls back into APClient. Verified with AddressSanitizer on
		// the 32-bit Linux build over 40 reconnect cycles whose teardowns land
		// across every socket state (pre-connect, TCP connecting, TLS
		// handshaking, established, failed): no error, no callback. Left as a
		// plain delete on purpose -- do not re-derive this.
		delete g_ap;
		g_ap = nullptr;
		ap_locs_invalidate();
	}
	g_connected = false;
	g_items.clear();
	g_doors.disconnected();
	ap_fx_store_clear();
	g_doors_sent = 0;
	g_oxide_scene.disconnected();
	g_boss_door_scene.disconnected();
	g_boss_won.disconnected();
	g_final_won.disconnected();
	g_slot_goal = -1;
	g_wumpa.disconnected();
	g_pad_hints.disconnected();
	g_discovery.disconnected();
	g_items_player.clear();
	g_items_index.clear();
	g_items_location.clear();
	g_items_flags.clear();
	g_recv_batch_n = 0; // accessors must not expose the final pre-shutdown batch
	g_scouts.clear();
	g_scouts_done = false;    // #85: no valid scout cache after shutdown
	g_pending_checks.clear(); // #85: drop any in-flight checks on a server switch
	AP_DeathLinkInboxClear(&g_dl_inbox); // a pending death must not survive a server switch
	g_diff_known = false; // a difficulty override must not survive a server switch
	g_char_known = false; // nor may a racer selection leak into another slot
	g_edit_known = false; // nor an edited stat package
	g_statsel_known = false; // nor a rank selection
	g_statsel_inflight.clear();
	g_status = AP_NET_STATUS_IDLE; // set last: delete g_ap may fire the disconnect handler
	g_last_error.clear();
	g_host.clear();     // #146: no host to name once the client is gone
	g_retry.start(false); // fresh bounded budget for the next client run
	g_stop_pending = false;
	g_rejected = false;            // a manual reconnect clears the refusal latch
	g_reject_stop_pending = false;
	g_uri_secure = false;
	g_room_endpoint.clear();
	g_feed_room_key.clear();
	g_hint_key.clear();
	g_hints.clear();
	g_hint_state = AP_HINTS_UNAVAILABLE;
	g_feed_room_known = false;
	// Closing marker for field logs. The Steam Deck report of 2026-08-05 turned on
	// "a reconnect line, then a fresh client run start with no shutdown lines",
	// and the log had no way to say whether the teardown had completed. Now it
	// does: no such line after a reconnect means the process died inside it.
	AP_LogLine("[AP NET] client teardown complete\n");
}

extern "C" void ap_net_leave_save(void)
{
#ifdef CTR_EXPANDED_AP
	g_attached_room = 0;
	g_other_room = 0;
	g_verify_venue = nullptr;
#endif
	// Explicitly leaving an Adventure is distinct from a transport failure:
	// the next offline Adventure must see the normal unconfigured track rules.
	ap_seedcfg_parse_json(nlohmann::json::object());
}
