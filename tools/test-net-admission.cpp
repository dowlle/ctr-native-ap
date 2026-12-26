// Production network admission ordering / lifecycle test (ticket 05).
//
// This harness #includes the REAL ap/ap_net.cpp and links the REAL
// ap/ap_seedcfg.cpp, replacing only the apclientpp TRANSPORT with the
// deterministic mock in tools/harness-support/apclient_mock/apclient.hpp. Every
// decision under test -- parse-before-side-effects, the refusal latch, deferred
// teardown, the packet-tail guards, ap_net_is_connected/location_checked
// admission, held-check preservation -- lives in the production translation
// unit; nothing here reimplements it.
//
// Build + run (from the repo root):
//   g++ -m32 -std=c++17 -DCTR_AP -DCTR_CUSTOM_TRACKS \
//       -Itools/harness-support/apclient_mock -Iap/vendor/json/include \
//       tools/test-net-admission.cpp ap/ap_seedcfg.cpp \
//       -lssl -lcrypto -pthread -o /tmp/test-net-admission && /tmp/test-net-admission
//
// What it pins:
//   1. a REFUSED seed (enabled but block absent/malformed/unknown) sends zero
//      door storage, zero held checks and zero scouts, flips no item queue, and
//      is not reported connected -- even while its APClient is still
//      SLOT_CONNECTED (the Connected+ReceivedItems same-batch case),
//   2. the teardown is deferred past the callback (g_ap alive inside the
//      handler, gone after ap_net_poll) and the visible ERROR + reason survive
//      it (unlike the retry-stop path),
//   3. an ACCEPTED seed performs the normal side effects and activates items,
//   4. a legitimate held check still flushes on a later SAME-seed reconnect,
//      and is discarded on a DIFFERENT seed,
//   5. a successful reconnect after a refusal is not poisoned by the latch,
//   6. the block schema 3 Key-fallback consistency check: a fallback next to an
//      unlock win that EXISTS in the connected room is refused, a consistent
//      fallback is admitted, and the current plan fixture still loads,
//   7. the #376 checked/missing snapshot behind ap_net_location_checked/exists
//      follows own sends, RoomUpdate, a second Connected, shutdown and refusal,
//      and steady-state probes copy neither set.

// Admission uses a real content-plan fixture. The separate
// test-net-planless-refusal.cpp covers refusal of old rooms without a plan.
#include "../ap/ap_net.cpp"

#include <cstdio>
#include <cstring>
#include <string>
#include <fstream>
#include <filesystem>
#include <random>
#include <set>

static std::string g_captured_log;

extern "C" void AP_LogLine(const char *line)
{
	g_captured_log += line;
	std::fputs(line, stdout);
}

static nlohmann::json g_fixture;

// One generator: the client admits content plan rooms only, and a plan binds
// only when the room has every plan check. The mock room therefore always
// holds the fixture's checks next to whatever a test sets.
static std::set<int64_t> plan_ids(void)
{
	std::set<int64_t> ids;
	if (g_fixture.contains("content_plan"))
		for (const auto &check : g_fixture["content_plan"]["checks"])
			ids.insert(check["location"].get<int64_t>());
	return ids;
}

static void room_missing(APClient *m, std::set<int64_t> extra)
{
	const std::set<int64_t> ids = plan_ids();
	extra.insert(ids.begin(), ids.end());
	m->test_set_missing(extra);
}
static int g_checks = 0;
static int g_failures = 0;

static void expect(bool ok, const char *what)
{
	g_checks++;
	if (!ok)
	{
		std::printf("FAIL: %s\n", what);
		g_failures++;
	}
}

static APClient *start(const std::string &seed, const char *uri = "ws://127.0.0.1:1")
{
	ap_net_shutdown();
	ap_mock_seed() = seed;
	ap_mock_slot() = "Harness";
	if (ap_net_init("ctr-native", "Crash Team Racing", uri) != 0)
		return nullptr;
	ap_net_connect_slot("Harness", "");
	if (g_ap)
		room_missing(g_ap, {});
	return g_ap;
}

// A seed the parser must refuse: enabled scalar, block absent.
static nlohmann::json rejected_seed(void)
{
	nlohmann::json d = g_fixture;
	d.erase("hit_character_encounters");
	return d;
}

static APClient::NetworkItem make_item(long long item, long long location, long long index)
{
	APClient::NetworkItem it;
	it.item = item;
	it.location = location;
	it.player = 1;
	it.flags = 0;
	it.index = index;
	return it;
}

// ---------------------------------------------------------------------------

static void test_rejected_zero_side_effects(void)
{
	APClient *m = start("2101");
	expect(m != nullptr, "reject: client up");
	if (!m)
		return;
	// Raw server state says a Hit location is checked; admission must suppress it.
	m->test_set_checked({35025000});
	room_missing(m, {35025001});
	m->calls.reset();

	m->emit_slot_connected(rejected_seed());

	// The callback returned: no success side effect, but g_ap is STILL alive
	// (deferred teardown) and the refusal is visible.
	expect(g_ap == m, "reject: g_ap not deleted inside callback");
	expect(ap_net_is_connected() == 0, "reject: is_connected includes admission");
	expect(ap_net_status() == AP_NET_STATUS_ERROR, "reject: status is ERROR");
	expect(std::strlen(ap_net_last_error()) > 0, "reject: explanation present");
	expect(ap_net_location_checked(35025000) == 0, "reject: location_checked guarded");
	expect(ap_net_location_exists(35025000) == 0, "reject: location_exists guarded");
	expect(ap_net_location_count() == 0, "reject: location_count guarded");
	expect(ap_net_checked_count() == 0, "reject: checked_count guarded");

	// Same-batch ReceivedItems must not enter the queue.
	std::list<APClient::NetworkItem> items;
	items.push_back(make_item(35000001, 35010000, 0));
	m->emit_items_received(items);
	long long out[8];
	expect(ap_net_drain_items(out, 8) == 0, "reject: ReceivedItems not activated");

	// Zero outbound traffic.
	expect(m->calls.data_set == 0, "reject: no door storage Set");
	expect(m->calls.data_get == 0, "reject: no door Get");
	expect(m->calls.set_notify == 0, "reject: no SetNotify");
	expect(m->calls.location_checks == 0, "reject: no held-check send");
	expect(m->calls.location_scouts == 0, "reject: no scout");

	// Deferred teardown happens on the next poll and preserves ERROR + reason.
	ap_net_poll();
	expect(g_ap == nullptr, "reject: teardown after poll");
	expect(ap_net_is_connected() == 0, "reject: still not connected after teardown");
	expect(ap_net_status() == AP_NET_STATUS_ERROR, "reject: ERROR survives teardown");
	expect(std::strlen(ap_net_last_error()) > 0, "reject: reason survives teardown");
}

static void test_accepted_side_effects(void)
{
	APClient *m = start("2101");
	expect(m != nullptr, "accept: client up");
	if (!m)
		return;
	m->test_set_checked({35025000});
	room_missing(m, {35025001});
	m->calls.reset();

	m->emit_slot_connected(g_fixture);

	expect(g_ap == m, "accept: client retained");
	expect(ap_net_is_connected() == 1, "accept: connected");
	expect(ap_net_status() == AP_NET_STATUS_CONNECTED, "accept: status CONNECTED");
	expect(m->calls.data_get >= 1, "accept: door Get sent");
	expect(m->calls.set_notify >= 1, "accept: door SetNotify sent");
	expect(m->calls.location_scouts >= 1, "accept: scout sent");
	const char *hintKey = "_read_hints_0_1";
	expect(std::count(m->calls.get_keys.begin(), m->calls.get_keys.end(), hintKey) == 2,
	       "hints: subscribe and fetch independently of pad approach");
	expect(ap_net_hint_count() == AP_HINTS_WAITING, "hints: wait for server snapshot");
	APNetHint row{};
	const auto &check = g_fixture["content_plan"]["checks"][0];
	nlohmann::json local = {{"finding_player",1},{"receiving_player",2},
	                        {"item",123},{"location",check.at("location")},{"found",false}};
	auto remote = local;
	remote["finding_player"] = 2;
	remote["receiving_player"] = 1;
	m->emit_retrieved({{hintKey, nlohmann::json::array({remote, local})}});
	expect(ap_net_hint_count() == 2 && ap_net_hint(0, &row) && row.local_check && !row.local_item &&
	       check.at("display_name") == row.check, "hints: use the accepted local room title");
	expect(ap_net_hint(1, &row) && !row.local_check && row.local_item &&
	       std::strcmp(row.check, "Remote location") == 0, "hints: remote location never resolves a local pad");
	local["found"] = true;
	m->emit_set_reply(hintKey, {local, remote});
	m->emit_set_reply(hintKey, {local, remote});
	m->emit_set_reply("_read_hints_0_2", nullptr);
	expect(ap_net_hint_count() == 2 && ap_net_hint(0, &row) && !row.found &&
	       ap_net_hint(1, &row) && row.found && !ap_net_hint(2, &row), "hints: replace and show open first");
	m->emit_set_reply(hintKey, nullptr);
	expect(ap_net_hint_count() == AP_HINTS_UNAVAILABLE, "hints: unavailable server key");
	m->emit_set_reply(hintKey, nlohmann::json::array());
	expect(ap_net_hint_count() == 0, "hints: explicit empty snapshot");
	m->emit_set_reply(hintKey, {local, remote});
	expect(ap_net_location_checked(35025000) == 1, "accept: location_checked live");
	uint64_t feedInstance = 0;
	const char *feedKey = "ctr_feed_room_v1:0_1";
	expect(std::find(m->calls.set_keys.begin(), m->calls.set_keys.end(), feedKey) != m->calls.set_keys.end(),
	       "accept: feed asks the room for its own saved token");
	expect(!ap_net_feed_room_instance(&feedInstance), "accept: feed waits for the room token reply");
	m->emit_set_reply(feedKey, uint64_t(31337));
	expect(ap_net_feed_room_instance(&feedInstance) && feedInstance == 31337,
	       "accept: feed uses the server's token instead of the connection address");

	std::list<APClient::NetworkItem> items;
	items.push_back(make_item(35000042, 35010000, 0));
	m->emit_items_received(items);
	long long out[8];
	int n = ap_net_drain_items(out, 8);
	expect(n == 1 && out[0] == 35000042, "accept: ReceivedItems activated");

	ap_net_shutdown();
	m = start("2101", "ws://127.0.0.1:00001");
	expect(m != nullptr, "feed: client up with equivalent URI spelling");
	if (!m)
		return;
	m->emit_slot_connected(g_fixture);
	expect(!ap_net_feed_room_instance(&feedInstance), "feed: reconnect requires a fresh reply");
	expect(ap_net_hint_count() == AP_HINTS_WAITING && !ap_net_hint(0, &row), "hints: no stale rows on reconnect");
	m->emit_retrieved({{hintKey, nlohmann::json::array({local})}});
	expect(ap_net_hint_count() == 1 && ap_net_hint(0, &row) && row.found, "hints: found state after reconnect");
	m->emit_set_reply(feedKey, uint64_t(31337));
	expect(ap_net_feed_room_instance(&feedInstance) && feedInstance == 31337,
	       "feed: the same saved room identifies a transport alias");
	m->emit_slot_connected(g_fixture);
	m->emit_set_reply(feedKey, uint64_t(31338));
	expect(ap_net_feed_room_instance(&feedInstance) && feedInstance == 31338,
	       "feed: a fresh room using the same seed gets a distinct token");
	ap_net_shutdown();
}

static void test_same_seed_held_flush(void)
{
	// Establish the held-check identity for seed 2101 / slot Harness.
	APClient *m = start("2101");
	expect(m != nullptr, "flush: first client up");
	if (!m)
		return;
	m->emit_slot_connected(g_fixture);
	expect(ap_net_is_connected() == 1, "flush: first connect accepted");
	ap_net_shutdown();

	// Earn a check while offline: it is retained, not lost.
	ap_net_send_location(35025007);

	// Reconnect to the SAME seed/slot: the retained check must flush.
	m = start("2101");
	expect(m != nullptr, "flush: reconnect client up");
	if (!m)
		return;
	m->calls.reset();
	m->emit_slot_connected(g_fixture);
	expect(m->calls.location_checks == 1, "flush: held check sent once");
	expect(!m->calls.checked_codes.empty() && m->calls.checked_codes[0] == 35025007,
	       "flush: correct held code sent");
	ap_net_shutdown();
}

static void test_different_seed_discard(void)
{
	APClient *m = start("2101");
	expect(m != nullptr, "discard: first client up");
	if (!m)
		return;
	m->emit_slot_connected(g_fixture);
	ap_net_shutdown();

	ap_net_send_location(35025008);

	m = start("9999");
	expect(m != nullptr, "discard: second client up");
	if (!m)
		return;
	m->calls.reset();
	m->emit_slot_connected(g_fixture); // valid block, but a different seed
	expect(m->calls.location_checks == 0, "discard: held check not cross-delivered");
	ap_net_shutdown();
}

static void test_reconnect_after_refusal(void)
{
	APClient *m = start("2101");
	expect(m != nullptr, "recover: client up");
	if (!m)
		return;
	m->emit_slot_connected(rejected_seed());
	ap_net_poll();
	expect(g_ap == nullptr, "recover: refused client torn down");
	expect(ap_net_status() == AP_NET_STATUS_ERROR, "recover: refusal visible");

	// A manual new connect to a valid seed must be admitted normally.
	m = start("2101");
	expect(m != nullptr, "recover: new client up");
	if (!m)
		return;
	m->test_set_checked({35025000});
	m->calls.reset();
	m->emit_slot_connected(g_fixture);
	expect(ap_net_is_connected() == 1, "recover: accepted after refusal");
	expect(m->calls.location_scouts >= 1, "recover: side effects resumed");
	ap_net_shutdown();
}

static void test_malformed_block_refused(void)
{
	APClient *m = start("2101");
	expect(m != nullptr, "malformed: client up");
	if (!m)
		return;
	nlohmann::json d = g_fixture;
	d["hit_character_encounters"]["schema"] = 1; // superseded block schema 1
	m->calls.reset();
	g_captured_log.clear();
	m->emit_slot_connected(d);
	expect(ap_net_is_connected() == 0, "malformed: not admitted");
	expect(ap_net_status() == AP_NET_STATUS_ERROR, "malformed: ERROR");
	expect(std::string(ap_net_last_error()).find("GENERATED WITH 0.3.0-CONTENT-DEV. THIS BUILD IS ") == 0,
	       "malformed: the visible error shows the room and client versions");
	const std::string technical_reason = ap_seedcfg_reject_reason();
	expect(technical_reason.find("block schema") != std::string::npos,
	       "malformed: technical reason names the block schema");
	expect(g_captured_log.find("seed REFUSED (" + technical_reason + ")") != std::string::npos,
	       "malformed: exact block schema reason stays in the log");
	expect(m->calls.location_scouts == 0, "malformed: no scout");
	ap_net_poll();
	expect(g_ap == nullptr, "malformed: torn down");
}

// Admission needs BOTH the accepted latch and the raw transport state. Raw
// socket state alone is not enough.
static void test_raw_socket_not_admission(void)
{
	APClient *m = start("2101");
	expect(m != nullptr, "raw: client up");
	if (!m)
		return;
	m->emit_slot_connected(g_fixture);
	expect(ap_net_is_connected() == 1, "raw: accepted seed is connected");
	g_connected = false; // latch drops without any socket change
	expect(ap_net_is_connected() == 0, "raw: socket alone is not admission");
	g_connected = true;
	ap_net_shutdown();
}

// Trailing packet-tail events after a refusal must not overwrite the visible
// incompatibility reason/status, before or after the deferred teardown.
static void test_rejected_trailing_events(void)
{
	APClient *m = start("2101");
	expect(m != nullptr, "trailing: client up");
	if (!m)
		return;
	m->emit_slot_connected(rejected_seed());
	expect(ap_net_status() == AP_NET_STATUS_ERROR, "trailing: ERROR set");
	const std::string reason = ap_net_last_error();
	expect(!reason.empty(), "trailing: reason set");

	m->emit_socket_error("Connection refused");
	m->emit_slot_refused({"Invalid slot"});
	m->emit_socket_disconnected();
	expect(ap_net_status() == AP_NET_STATUS_ERROR, "trailing: status preserved");
	expect(ap_net_last_error() == reason, "trailing: reason preserved");

	ap_net_poll(); // deletion may fire handlers; the refusal must survive it
	expect(g_ap == nullptr, "trailing: torn down");
	expect(ap_net_status() == AP_NET_STATUS_ERROR, "trailing: ERROR survives teardown");
	expect(ap_net_last_error() == reason, "trailing: reason survives teardown");
}

// Block schema 3 Key fallback, admission consistency (2026-09-18). The parser
// only sees slot_data; whether a guest's unlock wins EXIST is a property of the
// connected room, so the claim `fallback_keys` makes ("this guest has no unlock
// win in this seed") is checked here, against the same checked+missing union the
// scout walks. Consistent seeds are admitted; a fallback standing next to an
// existing unlock win is refused like any other malformed block.
static nlohmann::json fallback_seed(void)
{
	nlohmann::json d = g_fixture;
	d["hit_character_encounters"]["schema"] = 3;
	// Guest 13 (Penta Penguin) has no unlock win in this plan and needs 2 Keys.
	d["hit_character_encounters"]["unlock_triggers"]["13"]["fallback_keys"] = 2;
	return d;
}

static void test_fallback_consistency(void)
{
	// Consistent: neither of Penta Penguin's unlock wins exists in the room.
	{
		APClient *m = start("2101");
		expect(m != nullptr, "fallback: client up");
		if (!m)
			return;
		m->test_set_checked({35025000});
		room_missing(m, {35025001});
		m->calls.reset();
		m->emit_slot_connected(fallback_seed());
		expect(ap_net_is_connected() == 1, "fallback: consistent seed admitted");
		expect(ap_net_status() == AP_NET_STATUS_CONNECTED, "fallback: status CONNECTED");
		const ctr_hit_encounters *h = ap_seedcfg_hit_encounters();
		expect(h != nullptr && h->triggers[13 - 8].fallback_keys == 2,
		       "fallback: count reached the gather");
		ap_net_shutdown();
	}
	// Inconsistent: one of the same guest's unlock wins is in the room.
	{
		APClient *m = start("2101");
		expect(m != nullptr, "conflict: client up");
		if (!m)
			return;
		m->test_set_checked({35025000});
		room_missing(m, {35011008}); // Penta Penguin unlock win, absent from the plan
		m->calls.reset();
		g_captured_log.clear();
		m->emit_slot_connected(fallback_seed());
		expect(ap_net_is_connected() == 0, "conflict: not admitted");
		expect(ap_net_status() == AP_NET_STATUS_ERROR, "conflict: ERROR");
		expect(std::string(ap_net_last_error()).find("GENERATED WITH 0.3.0-CONTENT-DEV. THIS BUILD IS ") == 0,
		       "conflict: exact plan binding refusal shows the room and client versions");
		const std::string technical_reason = ap_seedcfg_reject_reason();
		expect(technical_reason.find("content plan") != std::string::npos,
		       "conflict: extra unlock win retains the exact plan binding reason");
		expect(g_captured_log.find("seed REFUSED (" + technical_reason + ")") != std::string::npos,
		       "conflict: exact plan binding reason stays in the log");
		expect(ap_seedcfg_hit_encounters() == nullptr,
		       "conflict: no encounter data reachable");
		expect(m->calls.location_scouts == 0, "conflict: no scout");
		expect(m->calls.data_set == 0, "conflict: no door storage Set");
		ap_net_poll();
		expect(g_ap == nullptr, "conflict: torn down");
	}
	// A CHECKED unlock win is an existing win too.
	{
		APClient *m = start("2101");
		expect(m != nullptr, "conflict2: client up");
		if (!m)
			return;
		m->test_set_checked({35011010}); // the other Penta Penguin unlock win, already won
		room_missing(m, {35025001});
		m->calls.reset();
		m->emit_slot_connected(fallback_seed());
		expect(ap_net_is_connected() == 0, "conflict2: not admitted");
		expect(ap_net_status() == AP_NET_STATUS_ERROR, "conflict2: ERROR");
		ap_net_poll();
	}
	// The current plan fixture retains its supported encounter block schema.
	{
		APClient *m = start("2101");
		expect(m != nullptr, "block2: client up");
		if (!m)
			return;
		m->test_set_checked({35016200, 35025000});
		room_missing(m, {35025001});
		m->calls.reset();
		m->emit_slot_connected(g_fixture);
		expect(ap_net_is_connected() == 1, "current block: plan seed admitted");
		const ctr_hit_encounters *h = ap_seedcfg_hit_encounters();
		expect(h != nullptr && h->schema == g_fixture["hit_character_encounters"]["schema"].get<int>(),
		       "current block: declared encounter schema parsed");
		ap_net_shutdown();
	}
}

// A refused room must not accept NEW held-check mutations (the queue still
// belongs to the last accepted seed/slot); existing held checks are preserved,
// and normal offline retention resumes once the latch clears.
static void test_rejected_held_guard(void)
{
	APClient *m = start("2101");
	expect(m != nullptr, "held: client up");
	if (!m)
		return;
	m->emit_slot_connected(rejected_seed());
	const int before = g_held_checks.size();
	ap_net_send_location(35025011);
	expect(g_held_checks.size() == before, "held: rejected room cannot add held checks");
	ap_net_poll();
	ap_net_shutdown();

	ap_net_send_location(35025012); // latch cleared -> normal offline retention
	expect(g_held_checks.size() == before + 1, "held: offline retention resumes");
	ap_net_shutdown();
}

// #376: ap_net_location_checked/exists read a snapshot of the library's sets.
// The library returns them by value (the mock does too), so a per-probe read
// copies both sets. This pins that the snapshot follows every state change and
// that steady-state probes do not copy.
static void test_location_snapshot(void)
{
	// The plan owns a fixed location union. Reconnect replaces checked status,
	// while every unchecked plan location remains in the missing set.
	const long long A = 35025000, B = 35025001, C = 35025002, D = 35025003;
	APClient *m = start("2101");
	expect(m != nullptr, "snap: client up");
	if (!m)
		return;
	m->test_set_checked({A});
	room_missing(m, {B, C});
	m->emit_slot_connected(g_fixture);
	expect(ap_net_is_connected() == 1, "snap: admitted");
	expect(ap_net_location_checked(A) == 1, "snap: A checked");
	expect(ap_net_location_checked(B) == 0, "snap: B not checked");
	expect(ap_net_location_exists(B) == 1, "snap: B exists (missing)");
	expect(ap_net_location_exists(A) == 1, "snap: A exists (checked)");
	expect(ap_net_location_exists(D) == 1, "snap: untouched plan D exists as missing");
	// Held checks left over from earlier cases flush on this same-seed connect
	// and land in the checked set, so counts are taken relative to a baseline.
	const int baseTotal = ap_net_location_count();
	const int baseChecked = ap_net_checked_count();
	expect(baseTotal >= 3 && baseChecked >= 1, "snap: counts cover the seeded sets");

	// Steady state: thousands of probes make no further copy of either set.
	const int copies = m->set_copy_count();
	for (int i = 0; i < 5000; i++)
	{
		(void)ap_net_location_checked(A);
		(void)ap_net_location_exists(B);
	}
	expect(m->set_copy_count() == copies, "snap: probes do not copy the sets");

	// Our own send: the library marks it checked locally at once.
	ap_net_send_location(B);
	expect(ap_net_location_checked(B) == 1, "snap: own send reads checked");
	expect(ap_net_location_exists(B) == 1, "snap: own send still exists");
	expect(ap_net_checked_count() == baseChecked + 1, "snap: checked_count after own send");
	expect(ap_net_location_count() == baseTotal, "snap: location_count unchanged by a send");
	expect(m->set_copy_count() == copies, "snap: a hosted check updates a warm snapshot without a full set copy");

	// Server RoomUpdate (release or collect from another player).
	m->emit_room_update_checked({C});
	expect(ap_net_location_checked(C) == 1, "snap: RoomUpdate reads checked");
	expect(ap_net_checked_count() == baseChecked + 2, "snap: checked_count after RoomUpdate");
	m->emit_room_update_checked({C}); // a repeat carries nothing new
	expect(ap_net_checked_count() == baseChecked + 2, "snap: repeated RoomUpdate is idempotent");

	// A second Connected on the same client (slot switch or reconnect with a
	// different world state) replaces both sets.
	m->test_set_checked({D});
	room_missing(m, {A});
	m->emit_slot_connected(g_fixture);
	expect(ap_net_location_checked(A) == 0, "snap: reconnect drops old checked");
	expect(ap_net_location_checked(D) == 1, "snap: reconnect reads new checked");
	expect(ap_net_location_exists(A) == 1, "snap: reconnect reads new missing");
	expect(ap_net_location_checked(C) == 0, "snap: reconnect drops old checked C");
	expect(ap_net_location_count() >= 2, "snap: reconnect location_count");

	// Shutdown: nothing readable, and a fresh client starts clean.
	ap_net_shutdown();
	expect(ap_net_location_checked(D) == 0, "snap: no client reads nothing");
	expect(ap_net_location_exists(A) == 0, "snap: no client, exists reads nothing");
	m = start("2101");
	expect(m != nullptr, "snap: new client up");
	if (!m)
		return;
	m->test_set_checked({C});
	room_missing(m, {});
	m->emit_slot_connected(g_fixture);
	expect(ap_net_location_checked(D) == 0, "snap: new client has no stale D");
	expect(ap_net_location_checked(C) == 1, "snap: new client reads its own C");
	expect(ap_net_checked_count() >= 1, "snap: new client checked_count");
	ap_net_shutdown();

	// A refused seed reads as nothing even though the server state is real, and
	// a later accepted seed on a new client reads correctly again.
	m = start("2101");
	expect(m != nullptr, "snap: refuse client up");
	if (!m)
		return;
	m->test_set_checked({A});
	room_missing(m, {B});
	m->emit_slot_connected(g_fixture);
	expect(ap_net_location_checked(A) == 1, "snap: accepted before refusal");
	m->emit_slot_connected(rejected_seed());
	expect(ap_net_location_checked(A) == 0, "snap: refused reads checked as nothing");
	expect(ap_net_location_exists(B) == 0, "snap: refused reads exists as nothing");
	expect(ap_net_location_count() == 0, "snap: refused location_count is 0");
	ap_net_poll();
	expect(ap_net_location_exists(B) == 0, "snap: still nothing after refusal teardown");
	m = start("2101");
	if (m)
	{
		m->test_set_checked({D});
		room_missing(m, {C});
		m->emit_slot_connected(g_fixture);
		expect(ap_net_location_checked(D) == 1, "snap: accepted after refusal reads D");
		expect(ap_net_location_checked(A) == 0, "snap: accepted after refusal has no A");
	}
	ap_net_shutdown();
}

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "tools/fixtures/content-plan/global-checks.json";
	std::ifstream in(path);
	if (!in)
	{
		std::fprintf(stderr, "cannot open fixture: %s\n", path);
		return 2;
	}
	try
	{
		in >> g_fixture;
		g_fixture["schema_version"] = g_fixture["ctr_options"]["schema_version"] = 20;
	}
	catch (const std::exception &e)
	{
		std::fprintf(stderr, "fixture is not valid JSON: %s\n", e.what());
		return 2;
	}

	// Use a fresh saved-check journal on every invocation, even after a crash.
	const auto scratch = std::filesystem::temp_directory_path() /
	    ("ctr-admission-" + std::to_string(std::random_device{}()));
	if (!std::filesystem::create_directory(scratch))
		return 2;
	ap_net_set_save_card_directory(scratch.u8string().c_str());
	test_rejected_zero_side_effects();
	test_accepted_side_effects();
	test_same_seed_held_flush();
	test_different_seed_discard();
	test_reconnect_after_refusal();
	test_malformed_block_refused();
	test_raw_socket_not_admission();
	test_rejected_trailing_events();
	test_fallback_consistency();
	test_rejected_held_guard();
	test_location_snapshot();
	ap_net_shutdown();
	std::filesystem::remove_all(scratch);

	std::printf("%s: %d checks, %d failures\n",
	            g_failures ? "FAIL" : "PASS", g_checks, g_failures);
	return g_failures ? 1 : 0;
}
