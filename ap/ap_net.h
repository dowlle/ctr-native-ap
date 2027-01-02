#ifndef AP_NET_H
#define AP_NET_H

// C interface to the Archipelago network client (apclientpp). Implemented in
// ap_net.cpp (C++), compiled as an isolated static lib and called from the C
// unity build (ap_hooks.c). Handles ws:// and wss:// (TLS) with compression;
// the transport is selected from the uri scheme passed to ap_net_init().

#include "ap_custom_racers.h"
#include "ap_editstat_bounds.h" // AP_NET_EDITSTAT_COUNT / _MIN / _MAX
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Construct the client. uri is "ws://host:port". Returns 0 on success.
int  ap_net_init(const char *uuid, const char *game, const char *uri);
void ap_net_set_save_card_directory(const char *directory);

// Set the slot (player) name + password; the actual Connect is sent on RoomInfo.
void ap_net_connect_slot(const char *slot, const char *password);

// Pump the socket; call once per (throttled) frame. Fires handlers inline.
void ap_net_poll(void);

// 1 once the slot handshake has completed.
int  ap_net_is_connected(void);

// Server-saved hints for this slot. A negative count distinguishes a missing
// snapshot from a valid empty list. Resolve names only for visible rows.
typedef struct {
    int found, local_check, local_item;
    int64_t location;
    char item[160], check[224], recipient[80], finder[80];
} APNetHint;
enum { AP_HINTS_UNAVAILABLE = -1, AP_HINTS_WAITING = -2 };
int ap_net_hint_count(void);
int ap_net_hint(int index, APNetHint *out);

// Game -> server.
void ap_net_send_location(long long location_code); // LocationChecks([code])
// Includes attempts suppressed by a temporary hold or transport failure.
unsigned ap_net_send_attempts(void);
void ap_net_set_journal_timer(void (*timer)(int begin));
#ifdef CTR_EXPANDED_AP
// Nested main-thread timings. Connection includes parse. Poll includes callbacks.
enum APNetPhase {
    AP_NET_CONNECT_SLOT, AP_NET_PARSE_SLOT, AP_NET_SCOUT_REPLY, AP_NET_ITEMS_REPLY,
    AP_NET_CHECK_REPLY, AP_NET_STORAGE_REPLY, AP_NET_SOLO_APPEND, AP_NET_HOSTED_RECORD,
    AP_NET_PHASE_COUNT
};
void ap_net_set_phase_timer(void (*timer)(enum APNetPhase, int begin));
#endif
// Optional measurement only. A response never settles a check via this hook.
void ap_net_set_response_timer(void (*timer)(double elapsed_ms));
void ap_net_send_goal(void);                         // StatusUpdate(GOAL)
// Slot completion reported by AP, independent of checked locations or personal wins.
// -1 while waiting for the server, 0 playing, 1 complete.
int ap_net_slot_goal(void);
int ap_net_goal_cleanup(void);
int ap_net_final_won(void);
void ap_net_record_final_win(void);
// While held, ap_net_send_location and ap_net_send_goal do nothing: a custom
// Arcade race has no room identity, so nothing it does may reach the room. The
// resend of checks earned earlier does not pass through these two.
void ap_net_hold_checks(int hold);

// Drain newly-received item ids into out (capacity max). Returns count copied.
int  ap_net_drain_items(long long *out, int max);

// 1 once after each fresh slot-connect (new seed / reconnect / server switch),
// then self-clears. Caller zeroes per-session received-item tallies on a 1 so
// counts rebuild from the server's authoritative ReceivedItems list.
int  ap_net_take_recv_reset(void);

// Seed / slot name of the connected room, empty/0 until slot-connected.
int  ap_net_seed_name(char *buf, int n);
int  ap_net_slot_name(char *buf, int n);
int  ap_net_identity_hash(unsigned long long *out); // FNV-1a of the full seed and slot names, 0 if unknown

// #89 solo mode: what says a Play Solo session runs. DeathLink stays off the wire then.
void ap_net_set_solo_session_query(int (*active)(void));

// Box Author Mode (ap/ap_author_gate.h): `reason` returns why no room may be
// dialled right now, or NULL. ap_net_dial_blocked asks it; when it refuses,
// the status turns ERROR with that reason (shown on the Connection page) and
// it returns 1. ap_net_init asks it on every dial.
void ap_net_set_dial_block_query(const char *(*reason)(void));
int  ap_net_dial_blocked(void);

// #89 solo mode: journal every check of the solo room to `path` and resend the
// journalled checks the server still misses on each slot-connect to `seed`.
// NULL path stops journalling.
void ap_net_set_check_journal(const char *path, const char *seed);
void ap_net_leave_save(void);
#ifdef CTR_EXPANDED_AP
// Set after initialization and before the first poll. Zero starts an unused profile.
void ap_net_expect_room(unsigned long long room);
unsigned long long ap_net_other_room(void);
// Called on the polling thread after binding, before admitting a package room.
// Return NULL on success or a stable refusal message. No verifier means refusal.
typedef const char *(*ap_net_venue_verifier)(void);
void ap_net_set_venue_verifier(ap_net_venue_verifier verify);
#endif

// ── Reward-glow / pad-state support (scouted on slot-connect) ──
// 1 (and fills any non-null out params) if a scout result is known for
// location_code: the item placed there, the player who receives it, and AP
// item flags (bit0 = progression). A scouted item with player == ap_net_self_slot
// is an own CTR reward (render its model); otherwise a foreign AP item (marker).
int  ap_net_scout_known(long long location_code, long long *out_item,
                        int *out_player, unsigned *out_flags);

// Resolve the scouted item at location_code into display strings: the item name
// (item_buf) and the receiving player's alias (player_buf), each truncated to fit
// its buffer and null-terminated. Returns 1 if the location is scouted, 0
// otherwise (both buffers are set to "" on a 0). A name not yet present in the
// synced DataPackage comes back as "Unknown"; the caller substitutes a generic.
int  ap_net_scout_text(long long location_code, char *item_buf, int item_n,
                       char *player_buf, int player_n);

// Sender slot / server ReceivedItems index for position `pos` of the most recent
// ap_net_drain_items() batch (valid until the next drain). -1 if out of range.
// The hub item feed uses these to attribute + dedup each drained item.
int       ap_net_recv_batch_player(int pos);
long long ap_net_recv_batch_index(int pos);
// Source location for the batch item at `pos` (<= 0 = starting inventory / server
// grant). The seed verifier's foreign/own split (issue #85) reads this.
long long ap_net_recv_batch_location(int pos);
// AP classification flags (bit0 = progression, bit1 = useful, bit2 = trap) for
// the batch item at `pos` (<= 0/0 = filler fallback). Preserved from the
// NetworkItem.flags metadata so the hub feed can colour received items by class
// (issue #195) without re-deriving it from names. Valid until the next drain.
unsigned ap_net_recv_batch_flags(int pos);

// Resolve a RECEIVED item (item_id, sending sender_slot) into display strings:
// item name in this slot's own game + the sender's alias. Returns 1 on success,
// 0 if not connected. A name missing from the synced DataPackage comes back
// "Unknown"; the caller substitutes a generic.
int  ap_net_item_text(long long item_id, int sender_slot, char *item_buf,
                      int item_n, char *player_buf, int player_n);

// 1 if location_code has already been checked on the server (own slot). Drives
// the "done / chill" warp-pad colouring vs the "new / available" glow.
int  ap_net_location_checked(long long location_code);
// Moves whenever the checked sets change, a server update included.
unsigned ap_net_locations_revision(void);

// 1 if location_code is a REAL location for our own slot this seed -- present in
// either the server's checked_locations or missing_locations set (their union is
// the full, fixed per-slot location list; checking one only moves it between the
// two sets, so the union never shrinks). Distinguishes an unchecked-but-real
// location from one this seed never created at all (issue #171/#28 R1: a
// below-count relic Time Trial is not created, not merely pinned/excluded), with
// no bespoke wire field -- the slot_data Contract's own steer (§3, the
// `relic_tier_locations` callout) is that AP's connection protocol already
// carries this answer. Returns 0 if not connected.
int  ap_net_location_exists(long long location_code);

// Number of real locations in this slot. This is the size of the server's
// checked + missing union, not a client-maintained class list. The verifier
// uses it as a coverage invariant: a model that accounts for fewer locations
// is incomplete and must not claim that the seed is blocked.
int  ap_net_location_count(void);

// Size of the server's checked-location set for this slot (0 if not connected
// or refused). Diagnostics only: the [AP HIT] roster line reports it so a log
// shows which checked state a race's opponent draw saw.
int  ap_net_checked_count(void);

// Outgoing location checks awaiting server confirmation. Expanded waits for
// its own RoomUpdate. The legacy solo verifier waits for item receipts (#85).
int  ap_net_checks_in_flight(void);

// Connected slot number, or -1 before connect.
int  ap_net_self_slot(void);

// Number of slots in the connected room (0 before connect). 1 = solo seed --
// the seed-verify sweep's verdict is definitive; >1 = multiworld (advisory).
int  ap_net_player_count(void);

// 1 once the connect-time LocationScouts reply has been processed (the scout
// cache is populated). The seed-verify sweep waits on this.
int  ap_net_scouts_ready(void);

// 1 once per-slot game names are usable. Together with ap_net_scouts_ready this
// is the #124 classified-display gate: the warp-pad glow must not classify a
// foreign item before both land, or the first frames after a connect flicker
// between the other-game and CTR-peer presentations.
int  ap_net_slot_info_ready(void);

// 1 if `player` plays Crash Team Racing. Only meaningful once
// ap_net_slot_info_ready() is 1; before that every slot reads as not-CTR.
int  ap_net_player_is_ctr(int player);

// Coarse connection status for the in-game connection manager. Tracked by the
// socket / slot handlers in ap_net.cpp; ap_hooks.c's AP_Net_StatusLine maps these
// to a one-line string for the menu.
enum
{
	AP_NET_STATUS_IDLE = 0,       // no client / not dialed
	AP_NET_STATUS_CONNECTING,     // socket up or slot handshake pending
	AP_NET_STATUS_CONNECTED,      // slot connected
	AP_NET_STATUS_ERROR,          // slot refused (see ap_net_last_error)
	AP_NET_STATUS_UNREACHABLE,    // post-connect drop: socket keeps failing, still retrying (see ap_net_host)
	AP_NET_STATUS_RETRY_STOPPED   // pre-connect budget exhausted: automatic attempts stopped (see ap_net_host)
};
int  ap_net_status(void);
const char *ap_net_last_error(void); // last slot-refused reason, "" if none

// Host of the room being dialled, with scheme, port and path stripped (e.g.
// "archipelago.gg"), truncated to fit buf. Returns 1 if non-empty, 0 before the
// first ap_net_init or after shutdown. AP_NET_STATUS_UNREACHABLE names it so the
// player can tell a dead address apart from a handshake still in progress.
int  ap_net_host(char *buf, int n);

// Stable identity of the room being dialled, including its port. Unlike the
// short status host above, this distinguishes two separately hosted instances
// of the same generated seed. Scheme and a trailing slash are normalized away.
int  ap_net_room_endpoint(char *buf, int n);
int ap_net_feed_room_instance(uint64_t *instance);

// ── AI-difficulty option sync (data storage) ──
// Per-slot difficulty override lives in the server's data storage under the key
// "ctr_difficulty_<slot>" (writable, unlike read-only slot_data). apclientpp's
// Get/Set/SetNotify back these calls; replies/notifications update a locally
// cached value read back through ap_net_difficulty_known.

// On a fresh slot-connect: subscribe to the override key and request its current
// value. slot_default is the slot_data ai_difficulty (raw difficulty value), or < 0
// if the seed set none; when >= 0 it seeds the cached value immediately so the
// slot_data default is effective before the Get round-trip returns. No-op if not
// connected.
void ap_net_difficulty_subscribe(int slot_default);

// Write value (raw difficulty value) to the override key (replace op, no reply)
// and update the cached value. No-op if not connected.
void ap_net_difficulty_set(int value);

// 1 (and writes *out) if a difficulty value is currently known from the server
// (slot_data default seed, Get reply, or a SetNotify update); 0 if none yet.
int  ap_net_difficulty_known(int *out);

// ── Current racer sync (issues #54/#209, data storage) ──
// The selected racer is MUTABLE non-item state, so it can ride neither slot_data
// (frozen, sent once) nor the local save (the 2026-07-23 ruling keeps the build
// machine-agnostic). It lives in per-slot data storage under
// "ctr_character_<slot>", exactly like the difficulty override above. Values are
// ENGINE character ids 0..15; anything else is ignored rather than seated.

// On a fresh slot-connect: subscribe to the racer key and request its current
// value. slot_default is the seed's own ctr_options.starting_character, which
// seeds the cache so it is effective before the Get returns. No-op if not
// connected.
void ap_net_character_subscribe(int slot_default);

// Persist the racer the player just swapped to (replace op, no reply) and update
// the cached value. No-op if not connected or if characterID is out of range.
void ap_net_character_set(int characterID);

// 1 (and writes *out) if a racer is currently known from the server (slot_data
// default seed, Get reply, or a SetNotify update); 0 if none yet.
int  ap_net_character_known(int *out);

// Bumped whenever the racer arrives from the SERVER (a Get reply or a SetNotify
// update) or when subscribe seeds the seed's default. The game side applies the
// racer once and `Get` is asynchronous, so without this the one-shot consumes
// the seeded default on the first frame and a stored racer arriving a few
// frames later is silently never applied. Re-arm on a change.
unsigned ap_net_character_revision(void);

// ── Editable stat package sync (issues #54/#209, data storage) ──
// AP_NET_EDITSTAT_COUNT signed ints (4 global + 16 racers x 4), under
// "ctr_editstats_<slot>". Same per-slot server-side home as the racer, and for
// the same ruled reason. The LAYOUT of the array is owned by ap_charswap.c, the
// only writer and reader.
//
// Data storage is untrusted input: anything holding the slot can write this key,
// and the game side narrows each element to `short` before it reaches a driver.
// A package is therefore accepted only when it is exactly the right length,
// entirely integral, AND every element lies inside the documented delta range
// [AP_NET_EDITSTAT_MIN, AP_NET_EDITSTAT_MAX] (see ap_editstat_bounds.h for how
// that range is derived from the stat table's own caps). Any failure rejects the
// package WHOLESALE, leaving the previous state untouched -- a half-applied or
// silently truncated tune is worse than an ignored one.
void ap_net_editstats_subscribe(void);
void ap_net_editstats_set(const int *values, int n);
int  ap_net_editstats_known(int *out, int n);
unsigned ap_net_editstats_revision(void);

// ── Progressive rank selection sync (ruling 2026-09-11, Boost 2026-10-26) ──
// AP_NET_STATSELECT_COUNT ints under "ctr_statselect_<slot>": the player's
// chosen rank per capability chain, shared row then 16 roster rows (layout and
// meaning owned by ap_capability.c / ap_stat_select_logic.h). Each value is -1
// (follow the received ceiling) or an explicit rank 0..4. Same per-slot home and
// the same untrusted-input rule as the editable package: exact length, integral,
// every value in range, or the whole package is ignored.
#define AP_NET_STATSELECT_COUNT 68
// Both stat packages grow by four values for each custom racer of the room.
#define AP_NET_STATS_MAX (AP_NET_STATSELECT_COUNT + 4 * AP_CUSTOM_RACER_MAX)
void ap_net_statselect_subscribe(void);
void ap_net_statselect_set(const int *values, int n);
int  ap_net_statselect_known(int *out, int n);
unsigned ap_net_statselect_revision(void);

// ── DeathLink (issue #6) ──
// Enable the "DeathLink" connection tag (ConnectUpdate) so the server relays
// deaths to this client. Called by the game side after slot_data is parsed, only
// when the seed's death_link option is on. No-op if the client is not up.
void ap_net_deathlink_enable(void);

// Remove the DeathLink tag again (runtime toggle counterpart of _enable).
void ap_net_deathlink_disable(void);

// Bounce a death to the multiworld. cause is a short verb phrase; the client
// prepends the slot name for the standard "<player> <cause>" line. No-op unless
// slot-connected.
void ap_net_deathlink_send(const char *cause);

// Take the oldest inbound death not yet handed to the game thread: returns 1 and
// copies the cause and source-slot strings (truncated to their sizes, either buffer
// may be NULL), 0 when none is left. Call it until it returns 0: AP_DeathLinkTick
// drains every death each frame (ap_deathlink_inbox.h). Own-slot echoes are
// already filtered out by the network handler.
int  ap_net_deathlink_take(char *cause_buf, int cause_n, char *source_buf, int source_n);
int  ap_net_deathlink_take_dropped(void); // deaths a full inbox discarded since the last call

void ap_net_shutdown(void);
// Hidden Mode (ap_discovery.h): whether a hidden place was found, and finding one.
int ap_net_discovered(int id);
int ap_net_discoveries_ready(void); // the stored places arrived on this connection, or the room hides none
void ap_net_discover(int id);
int ap_net_doors_ready(void);
unsigned ap_net_doors_history(void);
unsigned ap_net_doors_session(void);
void ap_net_doors_mark_session(unsigned bit);
void ap_net_doors_record(unsigned bit);

// Room-scoped one-shot effect markers (#299), kept in the room's DataStorage
// under team+slot keys so a fresh room starts empty. Rules: ap_fxmarker_logic.h.
#define AP_NET_FX_EFFECT      0 // highest server item index whose effect was handled
#define AP_NET_FX_TURBO_FIRED 1 // Turbo Grants fired by this slot
#define AP_NET_FX_RESERVE_SPENT 2 // Reserve Top-Up copies applied by this slot (#451)
#define AP_NET_FX_COUNT       3
// State of the connect-time Get reply for `which` (AP_FXM_STORE_*). Fills the
// latest known integer value and a revision that moves on every reply.
int  ap_net_fx_store(int which, long long *value, unsigned *rev);
// Write `value` with the DataStorage operation `op` ("max", or "replace" for a
// key that holds a non-integer). No-op while not connected.
void ap_net_fx_store_write(int which, long long value, const char *op);
// #377: once-per-seed Oxide Final Challenge scene flag, stored in server data
// storage per seed, team and slot (ap/ap_oxide_scene_seen.h). `known` is 0
// until this connection's Get reply has arrived; callers must not auto-play
// the scene while it is 0. `record` marks the scene played and sends it.
int ap_net_oxide_scene_known(void);
int ap_net_oxide_scene_seen(void);
void ap_net_oxide_scene_record(void);
// #377: "Oxide Final Challenge is open" message, shown once per seed. Bit 1 of
// the same key; gate on ap_net_oxide_scene_known() before showing.
int ap_net_oxide_open_msg_shown(void);
void ap_net_oxide_open_msg_record(void);
// #377: once-per-hub boss-door scene flag, a separate key in server data
// storage with the same scoping and barrier (ap/ap_boss_door_scene_seen.h).
// `known` is 0 until this connection's Get reply has arrived; callers must not
// auto-play the scene while it is 0. `hub` is 0..3.
int ap_net_boss_door_scene_known(void);
int ap_net_boss_door_scene_seen(int hub);
void ap_net_boss_door_scene_record(int hub);
// #458: the boss races and N. Oxide's Challenge this slot personally won,
// stored in server data storage per seed, team and slot
// (ap/ap_boss_won_flags.h). `bits` uses that header's layout and includes wins
// recorded locally that the server has not confirmed yet; it is 0 for a
// refused seed. `known` is 0 until this connection's Get reply has arrived.
// `record` adds one AP_BOSS_WON_* bit and sends it (held while offline).
int ap_net_boss_won_known(void);
unsigned ap_net_boss_won_bits(void);
void ap_net_boss_won_record(unsigned bit);
// #249: the Wumpa Shop wallet (ap/ap_wumpa_ledger.h). `credit` banks n fruit
// (kept while offline, flushed with "max"); `lifetime` is the banked total the
// goal counts, `balance` lifetime minus the prices paid. `ready` is 1 once both
// keys were read on this connection. `buy` returns an APWumpaLedger BuyResult
// (0 = sent; the check follows the room's reply). `pending` is 1 while a
// purchase or its undo is in flight.
void ap_net_wumpa_credit(int n);
long long ap_net_wumpa_lifetime(void);
long long ap_net_wumpa_balance(void);
int ap_net_wumpa_ready(void);
int ap_net_wumpa_bought(long long code);
int ap_net_wumpa_pending(void);
int ap_net_wumpa_buy(long long code, int price, int unlock);
int ap_net_wumpa_hint(const long long *codes, int n);
// #124 Pad Approach Hints (ap_pad_hints_logic.h). Ready once connected and
// the room's latch of hinted codes is read. ap_net_pad_approach_hint hints the
// given open codes that are not latched yet and latches them; returns how many.
int ap_net_pad_hints_ready(void);
int ap_net_pad_approach_hint(int physLevelID, const int64_t *open, int n);

#ifdef __cplusplus
}
#endif

#endif // AP_NET_H
