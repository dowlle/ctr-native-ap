#include <common.h>
#if defined(CTR_AP_LAP_UPLOAD)
#include <ap_navrec.h>
#endif
#include "AdventureSession.h"
#include "ArchipelagoSession.h"
#include "ArchipelagoShop.h"
#include <ap_net.h>
#include <ap_seedcfg.h>
#include <ap_content_plan.h>
#include <ap_item_aliases.h>
#include <ap_items.h>
#include <ap_fxmarker_logic.h>
#include <ap_hint_filters_logic.h>
#include <ap_trap_display_logic.h>
#include <ap_trap_items.h>
#include <ap_traps.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Banking, disguise and hint rules follow ap/ap_wumpa.c and
// ap/ap_wumpa_shop_ui.c in ctr-native-ap.

enum
{
	NO_PURCHASE = -1,
	NO_RECEIPT = -1,
	NO_TRAP = -1,
	SMALL_BUNDLE_FRUIT = 3,
	BIG_BUNDLE_FRUIT = 10,
	RECEIPT_GROWTH = 64,
	ITEM_TEXT_CAPACITY = 40,
	PLAYER_TEXT_CAPACITY = 24,
	RAW_TEXT_CAPACITY = 128,
};

struct HeldReceipt
{
	long long index;
	int fruit;
	int trap; // effect, or NO_TRAP
};

static struct
{
	AP_WumpaFinishLatch attempt;
	bool started; // this attempt's countdown is over
	int startFruit;
	int heldFruit;
	int raceReceipts; // AP fruit waiting for a running, unpaused race
	int ladder;       // Progressive Starting Wumpa received
	bool ladderDone;  // this attempt's kart has it

	long long buying;
	long long settled;
	enum ArchipelagoShopOutcome outcome;

	bool hintsWanted;
	int hintHub;
	bool hinted[ARCHIPELAGO_SHOP_HUBS];

	AP_FxMarker marker;
	unsigned markerRevision;
	long long handled; // survives a reconnect, unlike the marker
	struct HeldReceipt *receipts;
	int receiptCount;
	int receiptCapacity;
	bool receiptsStopped;
} s_shop = {
	.buying = NO_PURCHASE,
	.handled = NO_RECEIPT,
	.marker = {.empty = NO_RECEIPT, .value = NO_RECEIPT, .held = NO_RECEIPT, .server = NO_RECEIPT},
};

CTR_STATIC_ASSERT(ARCHIPELAGO_SHOP_HUBS == AP_WUMPA_SHOP_HUBS);
CTR_STATIC_ASSERT(AP_WUMPA_KART_MAX == DRIVER_WUMPA_MAX_COUNT);
CTR_STATIC_ASSERT(AP_WUMPA_MODE_ADVENTURE == ADVENTURE_MODE);
CTR_STATIC_ASSERT(AP_WUMPA_MODE_RELIC == RELIC_RACE);
CTR_STATIC_ASSERT(AP_WUMPA_MODE_BATTLE == BATTLE_MODE);
CTR_STATIC_ASSERT(AP_WUMPA_MODE_ARCADE == ARCADE_MODE);
CTR_STATIC_ASSERT(AP_WUMPA_MODE_TIME_TRIAL == TIME_TRIAL);

static bool RoomActive(void)
{
	return AdventureSession_HasPadHost() && ctr_cfg_active() && !ctr_cfg.schema_newer;
}

static void Credit(int fruit)
{
	if (fruit > 0 && RoomActive() && AP_WumpaBankingActive(&ctr_wumpa_shop))
	{
		ap_net_wumpa_credit(fruit);
	}
}

static int AddFruit(int total, int fruit)
{
	return total > INT_MAX - fruit ? INT_MAX : total + fruit;
}

// ---- Shop rows ----

enum ArchipelagoShopStatus ArchipelagoShop_Status(void)
{
	if (!RoomActive() || ctr_wumpa_shop.state == AP_WUMPA_SHOP_ABSENT) { return ARCHIPELAGO_SHOP_ABSENT; }
	if (!AP_WumpaShopUsable(&ctr_wumpa_shop)) { return ARCHIPELAGO_SHOP_REFUSED; }
	if (!ap_net_is_connected() || !ap_content_plan_room_current()) { return ARCHIPELAGO_SHOP_OFFLINE; }
	return ap_net_wumpa_ready() ? ARCHIPELAGO_SHOP_READY : ARCHIPELAGO_SHOP_LOADING;
}

int ArchipelagoShop_CurrentHub(void)
{
	const struct GameTracker *gGT = GAME_TRACKER;
	if (gGT == NULL || gGT->numPlyrCurrGame != 1 || (gGT->gameMode1 & ADVENTURE_ARENA) == 0 ||
	    !AP_WumpaBankRaceMode(gGT->gameMode1))
	{
		return -1;
	}
	return AP_WumpaShopHubOfLevel(gGT->levelID);
}

int ArchipelagoShop_Count(int hub)
{
	if (hub < 0 || hub >= ARCHIPELAGO_SHOP_HUBS || !RoomActive() || !AP_WumpaShopUsable(&ctr_wumpa_shop)) { return 0; }
	return ctr_wumpa_shop.slots;
}

bool ArchipelagoShop_Wallet(long long *balance, long long *lifetime)
{
	const bool ready = RoomActive() && ap_net_wumpa_ready();
	*balance = ready ? ap_net_wumpa_balance() : 0;
	*lifetime = ready ? ap_net_wumpa_lifetime() : 0;
	return ready;
}

// Keep the characters the retail small font can draw.
static void FontText(const char *in, char *out, size_t size)
{
	size_t used = 0;
	for (; *in != '\0' && used + 1 < size; in++)
	{
		char c = *in;
		if (c >= 'a' && c <= 'z') { c = (char)(c - 'a' + 'A'); }
		const bool drawable = (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr(" !%',-./:<=>?_+", c) != NULL;
		out[used++] = drawable ? c : ' ';
	}
	out[used] = '\0';
}

static enum ArchipelagoShopRowState RowState(const AP_WumpaShopSlot *slot)
{
	switch (AP_WumpaSlotState(slot, ap_net_wumpa_lifetime(), ap_net_wumpa_balance(), ap_net_wumpa_bought(slot->code),
	                          ap_net_location_checked(slot->code), s_shop.buying == slot->code))
	{
	case AP_WUMPA_SLOT_SOLD: return ARCHIPELAGO_SHOP_ROW_SOLD;
	case AP_WUMPA_SLOT_PENDING: return ARCHIPELAGO_SHOP_ROW_PENDING;
	case AP_WUMPA_SLOT_LOCKED: return ARCHIPELAGO_SHOP_ROW_LOCKED;
	case AP_WUMPA_SLOT_TOO_POOR: return ARCHIPELAGO_SHOP_ROW_TOO_POOR;
	default: return ARCHIPELAGO_SHOP_ROW_FOR_SALE;
	}
}

static void DescribeItem(struct ArchipelagoShopRow *row)
{
	char rawItem[RAW_TEXT_CAPACITY] = "", rawPlayer[RAW_TEXT_CAPACITY];
	char item[ITEM_TEXT_CAPACITY] = "", player[PLAYER_TEXT_CAPACITY] = "";
	long long itemID = 0;
	int owner = -1;
	unsigned flags = 0;

	row->known = ap_net_scout_known(row->code, &itemID, &owner, &flags) != 0;
	if (!row->known)
	{
		snprintf(row->text, sizeof(row->text), "UNKNOWN ITEM");
		return;
	}
	if (ap_net_scout_text(row->code, rawItem, sizeof(rawItem), rawPlayer, sizeof(rawPlayer)))
	{
		FontText(rawItem, item, sizeof(item));
		FontText(rawPlayer, player, sizeof(player));
	}

	const bool foreign = owner != ap_net_self_slot();
	const bool foreignTrap = foreign && (flags & AP_ITEM_FLAG_TRAP) != 0 && ctr_cfg.shop_trap_items != AP_SHOP_TRAPS_OFF;
	char alias[RAW_TEXT_CAPACITY];
	// Another game may use the same numbers for something else.
	if (!foreignTrap && (!foreign || ap_net_player_is_ctr(owner)) && AP_ItemDisplayAliasNamed(itemID, rawItem, alias, sizeof(alias)))
	{
		// Fit the alias before shortening the item field, keeping its upgrade suffix.
		AP_ItemAliasFit(alias, ITEM_TEXT_CAPACITY - 1);
		FontText(alias, item, sizeof(item));
	}

	char disguise[AP_SHOP_TRAP_NAME_CAP];
	row->flags = AP_ShopTrapDisplay(ctr_cfg.shop_trap_items, ctr_cfg.shop_trap_items_salt, ctr_cfg.trap_display,
	                                ctr_cfg.trap_display_salt, row->code, flags, row->state == ARCHIPELAGO_SHOP_ROW_SOLD, disguise);
	if (disguise[0] != '\0') { snprintf(item, sizeof(item), "%s", disguise); }
	if (item[0] == '\0' || strcmp(item, "UNKNOWN") == 0) { snprintf(item, sizeof(item), "UNKNOWN ITEM"); }

	if (foreign && player[0] != '\0') { snprintf(row->text, sizeof(row->text), "%s (%s)", item, player); }
	else { snprintf(row->text, sizeof(row->text), "%s", item); }
}

bool ArchipelagoShop_Row(int hub, int index, struct ArchipelagoShopRow *out)
{
	*out = (struct ArchipelagoShopRow){0};
	if (index < 0 || index >= ArchipelagoShop_Count(hub)) { return false; }

	const AP_WumpaShopSlot *slot = &ctr_wumpa_shop.slot[hub][index];
	out->room = ap_content_plan_room_identity();
	out->code = slot->code;
	out->hub = hub;
	out->index = index;
	out->price = slot->price;
	out->unlock = slot->unlock;
	out->state = RowState(slot);
	DescribeItem(out);
	return true;
}

// ---- Purchase ----

enum ArchipelagoShopBuyResult ArchipelagoShop_Buy(const struct ArchipelagoShopRow *confirmed)
{
	if (ArchipelagoShop_Status() != ARCHIPELAGO_SHOP_READY) { return ARCHIPELAGO_SHOP_BUY_NOT_READY; }
	if (confirmed->index < 0 || confirmed->index >= ArchipelagoShop_Count(confirmed->hub)) { return ARCHIPELAGO_SHOP_BUY_CHANGED; }

	const AP_WumpaShopSlot *slot = &ctr_wumpa_shop.slot[confirmed->hub][confirmed->index];
	if (confirmed->room != ap_content_plan_room_identity() || confirmed->code != slot->code || confirmed->price != slot->price)
	{
		return ARCHIPELAGO_SHOP_BUY_CHANGED;
	}
	if (ArchipelagoShop_CurrentHub() != confirmed->hub) { return ARCHIPELAGO_SHOP_BUY_WRONG_PLACE; }
	if (ArchipelagoShop_Buying()) { return ARCHIPELAGO_SHOP_BUY_BUSY; }

	// The values are APWumpaLedger::BuyResult, which only C++ can name.
	switch (ap_net_wumpa_buy(slot->code, slot->price, slot->unlock))
	{
	case 0:
		s_shop.buying = slot->code;
		s_shop.outcome = ARCHIPELAGO_SHOP_OUTCOME_NONE;
		return ARCHIPELAGO_SHOP_BUY_SENT;
	case 1: return ARCHIPELAGO_SHOP_BUY_NOT_READY;
	case 2: return ARCHIPELAGO_SHOP_BUY_BUSY;
	case 3: return ARCHIPELAGO_SHOP_BUY_LOCKED;
	case 4: return ARCHIPELAGO_SHOP_BUY_TOO_POOR;
	default: return ARCHIPELAGO_SHOP_BUY_SOLD;
	}
}

bool ArchipelagoShop_Buying(void)
{
	return s_shop.buying != NO_PURCHASE;
}

enum ArchipelagoShopOutcome ArchipelagoShop_TakeOutcome(long long *code)
{
	const enum ArchipelagoShopOutcome outcome = s_shop.outcome;
	*code = outcome == ARCHIPELAGO_SHOP_OUTCOME_NONE ? NO_PURCHASE : s_shop.settled;
	s_shop.outcome = ARCHIPELAGO_SHOP_OUTCOME_NONE;
	return outcome;
}

// A lost connection leaves the answer open. The wallet fetched on reconnect
// says whether the room took the purchase, and the transport resends its check.
static void SettlePurchase(void)
{
	if (!ArchipelagoShop_Buying() || !ap_net_wumpa_ready() || ap_net_wumpa_pending()) { return; }
	s_shop.outcome = ap_net_wumpa_bought(s_shop.buying) ? ARCHIPELAGO_SHOP_OUTCOME_BOUGHT : ARCHIPELAGO_SHOP_OUTCOME_NOT_BOUGHT;
	s_shop.settled = s_shop.buying;
	s_shop.buying = NO_PURCHASE;
	if (s_shop.outcome == ARCHIPELAGO_SHOP_OUTCOME_BOUGHT) { ArchipelagoSession_CheckSent(s_shop.settled); }
}

// ---- Hints ----

void ArchipelagoShop_Opened(void)
{
	s_shop.hintHub = ArchipelagoShop_CurrentHub();
	s_shop.hintsWanted = s_shop.hintHub >= 0;
}

// Wait for every scout, so a disguised trap is never hinted by its real name.
static void SendHints(void)
{
	if (!ap_net_is_connected()) { memset(s_shop.hinted, 0, sizeof(s_shop.hinted)); }
	if (!s_shop.hintsWanted) { return; }
	const int hub = s_shop.hintHub;
	if (ArchipelagoShop_CurrentHub() != hub || !ctr_wumpa_shop.hints || s_shop.hinted[hub])
	{
		s_shop.hintsWanted = false;
		return;
	}
	if (ArchipelagoShop_Status() != ARCHIPELAGO_SHOP_READY || !ap_net_scouts_ready()) { return; }

	long long codes[AP_WUMPA_SHOP_MAX_SLOTS];
	int count = 0;
	for (int i = 0; i < ctr_wumpa_shop.slots; i++)
	{
		const long long code = ctr_wumpa_shop.slot[hub][i].code;
		unsigned flags = 0;
		if (ap_net_location_checked(code) || ap_net_wumpa_bought(code)) { continue; }
		const int known = ap_net_scout_known(code, NULL, NULL, &flags);
		if (ctr_cfg.shop_trap_items != AP_SHOP_TRAPS_OFF && (!known || (flags & AP_ITEM_FLAG_TRAP) != 0)) { continue; }
		if (AP_HintFilter_Progression(ctr_cfg.shop_hints_progression_only, known, flags) == AP_HINT_KEEP) { codes[count++] = code; }
	}
	if (count > 0 && !ap_net_wumpa_hint(codes, count)) { return; }
	s_shop.hinted[hub] = true;
	s_shop.hintsWanted = false;
}

// ---- Race fruit ----

static void BankReceivedInRace(void)
{
	const int fruit = s_shop.raceReceipts;
	s_shop.raceReceipts = 0;
	Credit(fruit);
}

// An exit or restart banks what was picked up, never the starting fruit.
static void LeaveAttempt(void)
{
	Credit(AP_WumpaLeaveTake(&s_shop.attempt, s_shop.heldFruit, s_shop.startFruit));
	BankReceivedInRace();
	s_shop.started = false;
}

static void FinishAttempt(void)
{
	Credit(AP_WumpaFinishTake(&s_shop.attempt, s_shop.heldFruit, 0));
	BankReceivedInRace();
	s_shop.started = false;
}

static bool RaceCanBank(const struct GameTracker *gGT)
{
	return RoomActive() && gGT->numPlyrCurrGame == 1 && AP_WumpaBankRaceMode(gGT->gameMode1) &&
	       (gGT->gameMode2 & CHEAT_WUMPA) == 0 && (gGT->gameMode1 & END_OF_RACE) == 0;
}

void ArchipelagoShop_FruitChanging(const struct Driver *driver, int delta)
{
	const struct GameTracker *gGT = GAME_TRACKER;
	if (!s_shop.attempt.armed || driver != gGT->drivers[0] || !RaceCanBank(gGT) ||
	    (driver->actionsFlagSet & (ACTION_BOT | ACTION_RACE_FINISHED)) != 0)
	{
		return;
	}
	Credit(AP_WumpaBankOverflow(driver->numWumpas, delta));
	const int next = driver->numWumpas + delta;
	s_shop.heldFruit = next < 0 ? 0 : next > AP_WUMPA_KART_MAX ? AP_WUMPA_KART_MAX : next;
}

// Every attempt starts with the received fruit, up to a full kart. It counts as
// starting fruit, so leaving the race never banks it.
static void GrantStart(struct Driver *driver)
{
	if (s_shop.ladderDone || !ap_net_doors_ready()) { return; } // wait for the whole receipt stream
	s_shop.ladderDone = true;
	const int before = driver->numWumpas;
	const int room = AP_WUMPA_KART_MAX - before;
	const int grant = s_shop.ladder < room ? s_shop.ladder : room;
	if (grant <= 0) { return; }
	RB_Player_ModifyWumpa(driver, grant);
#if defined(CTR_AP_LAP_UPLOAD)
	AP_NavRec_NoteWumpaGrant(driver->numWumpas - before);
#endif
	s_shop.startFruit += driver->numWumpas - before;
	s_shop.heldFruit = driver->numWumpas;
}

static void GrantReceived(struct Driver *driver)
{
	const int fruit = s_shop.raceReceipts;
	if (fruit <= 0) { return; }
	s_shop.raceReceipts = 0;
	// Bank the rest here: the kart's counter is too narrow for a large batch.
	const int room = AP_WUMPA_KART_MAX - driver->numWumpas;
	const int grant = room <= 0 ? 0 : fruit < room ? fruit : room;
	if (grant > 0)
	{
		RB_Player_ModifyWumpa(driver, grant);
#if defined(CTR_AP_LAP_UPLOAD)
		AP_NavRec_NoteWumpaGrant(grant);
#endif
	}
	s_shop.heldFruit = driver->numWumpas;
	Credit(fruit - grant);
}

static void TrackAttempt(struct GameTracker *gGT)
{
	struct Driver *driver = gGT->drivers[0];
	if (driver == NULL || !LOAD_IsOpen_RacingOrBattle() || sdata->Loading.stage != LOAD_IDLE)
	{
		LeaveAttempt();
		return;
	}
	// Check the finish first: the same frame can end the race and hand the
	// kart to the AI. heldFruit still has the player's own count.
	if (s_shop.attempt.armed && (driver->actionsFlagSet & ACTION_RACE_FINISHED) != 0)
	{
		FinishAttempt();
		return;
	}
	if (!RaceCanBank(gGT))
	{
		LeaveAttempt();
		return;
	}
	if ((driver->actionsFlagSet & (ACTION_BOT | ACTION_RACE_FINISHED)) != 0) { return; }

	if (gGT->trafficLightsTimer >= 1)
	{
		// A countdown after a started race is a restart no load stage showed.
		if (s_shop.started) { LeaveAttempt(); }
		AP_WumpaFinishArm(&s_shop.attempt);
		s_shop.startFruit = driver->numWumpas;
		s_shop.heldFruit = driver->numWumpas;
		s_shop.ladderDone = false;
		return;
	}
	if (!s_shop.attempt.armed) { return; }
	s_shop.started = true;
	s_shop.heldFruit = driver->numWumpas;
	if ((gGT->gameMode1 & (START_OF_RACE | PAUSE_ALL | GAME_CUTSCENE)) == 0)
	{
		GrantStart(driver);
		GrantReceived(driver);
	}
}

// ---- Received fruit and traps ----

static int ReceiptFruit(long long item)
{
	switch (item - AP_ITEM_BASE)
	{
	case AP_WUMPA_SMALL_BUNDLE_ITEM_INDEX: return SMALL_BUNDLE_FRUIT;
	case AP_WUMPA_BIG_BUNDLE_ITEM_INDEX: return BIG_BUNDLE_FRUIT;
	default: return AP_ItemCategory(item) == AP_CAT_WUMPA ? 1 : 0;
	}
}

// The room says which effect each trap item has. One it did not agree does nothing.
static int ReceiptTrap(long long item)
{
	const long long index = item - AP_ITEM_BASE;
	return AP_TrapItemIndexIsTrap(index) ? AP_TrapResolveEffect(&ctr_trap_identities, index) : NO_TRAP;
}

void ArchipelagoShop_ReceiptsReset(void)
{
	AP_FxMarkerReset(&s_shop.marker, NO_RECEIPT);
	s_shop.markerRevision = 0;
	s_shop.receiptCount = 0;
	s_shop.receiptsStopped = false;
	s_shop.ladder = 0;
}

void ArchipelagoShop_Receipt(long long item, long long index)
{
	if (item == AP_ITEM_BASE + AP_WUMPA_PROGRESSIVE_ITEM_INDEX && s_shop.ladder < AP_WUMPA_KART_MAX) { s_shop.ladder++; }
	const int fruit = ReceiptFruit(item);
	const int trap = ReceiptTrap(item);
	if ((fruit == 0 && trap < 0) || index < 0 || s_shop.receiptsStopped) { return; }
	if (s_shop.receiptCount == s_shop.receiptCapacity)
	{
		const int capacity = s_shop.receiptCapacity + RECEIPT_GROWTH;
		struct HeldReceipt *grown = realloc(s_shop.receipts, (size_t)capacity * sizeof(*grown));
		if (grown == NULL)
		{
			// Handle none of the later ones either, so the next connect offers
			// this receipt again.
			s_shop.receiptsStopped = true;
			return;
		}
		s_shop.receipts = grown;
		s_shop.receiptCapacity = capacity;
	}
	s_shop.receipts[s_shop.receiptCount++] = (struct HeldReceipt){.index = index, .fruit = fruit, .trap = trap};
}

// The server resends every receipt on each connect. The room's own marker says
// which ones already paid or fired, so nothing is applied until it has arrived.
void ArchipelagoShop_ReceiptsEnd(void)
{
	AP_FxMarker *marker = &s_shop.marker;
	long long stored = 0;
	unsigned revision = 0;
	const int store = ap_net_fx_store(AP_NET_FX_EFFECT, &stored, &revision);
	bool write = false;
	if (!marker->known)
	{
		if (!AP_FxMarkerResolve(marker, store, stored, 0, 0)) { return; }
		// A marker write can be lost with the connection that sent it.
		marker->held = s_shop.handled;
		write = AP_FxMarkerFinishResolve(marker) != 0;
	}
	else if (revision != s_shop.markerRevision && store == AP_FXM_STORE_VALID) { AP_FxMarkerServerValue(marker, stored); }
	s_shop.markerRevision = revision;

	int fruit = 0;
	long long highest = marker->value;
	for (int i = 0; i < s_shop.receiptCount; i++)
	{
		const struct HeldReceipt *receipt = &s_shop.receipts[i];
		if (AP_FxMarkerDecide(marker, receipt->index) != AP_FXM_DECIDE_APPLY) { continue; }
		fruit = AddFruit(fruit, receipt->fruit);
		if (receipt->trap >= 0) { AP_TrapReceive(receipt->trap); }
		highest = AP_FxMarkerMax(highest, receipt->index);
	}
	s_shop.receiptCount = 0;
	if (AP_FxMarkerNoteDrained(marker, highest)) { write = true; }
	s_shop.handled = AP_FxMarkerMax(s_shop.handled, marker->value);

	// Queue the marker before the credit. A crash between them can lose this
	// fruit, but a replay can never bank it twice.
	if (write) { ap_net_fx_store_write(AP_NET_FX_EFFECT, marker->value, AP_FxMarkerWriteOp(marker, store)); }
	if (s_shop.attempt.armed) { s_shop.raceReceipts = AddFruit(s_shop.raceReceipts, fruit); }
	else { Credit(fruit); }
}

// ---- Lifetime ----

void ArchipelagoShop_Frame(void)
{
	SettlePurchase();
	SendHints();
	if (GAME_TRACKER != NULL) { TrackAttempt(GAME_TRACKER); }
}

void ArchipelagoShop_Reset(void)
{
	free(s_shop.receipts);
	memset(&s_shop, 0, sizeof(s_shop));
	s_shop.buying = NO_PURCHASE;
	s_shop.handled = NO_RECEIPT;
	ArchipelagoShop_ReceiptsReset();
}
