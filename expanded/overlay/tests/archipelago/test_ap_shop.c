// The hosted Wumpa Shop's rows, purchases and fruit, with the AP transport as a
// double. tools/test-wumpa-*.c in the AP checkout cover the real ledger.
#include <shared/ctr_test.h>
#include <common.h>
#include <string.h>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;

#include <game/adventure-rules/ArchipelagoShop.c>

ctr_seed_config ctr_cfg;
AP_WumpaShopConfig ctr_wumpa_shop;
AP_TrapIdentityTable ctr_trap_identities;

enum { TEST_PRICE = 20, TEST_LEVEL = 3, TEST_FRUIT = 15, TEST_ME = 1, TEST_FRIEND = 2 };

static bool s_replayed = true;
int ap_net_doors_ready(void) { return s_replayed; }
static struct GameTracker game;
static struct Driver kart;
static bool connected, walletReady, pending, bought, checked, racing;
static long long lifetime, spent, marker;
static int markerState, markerWrites, buys, buyAnswer, hints, hintedCodes, owner;
static unsigned scoutFlags;
static int trapsFired, lastTrap;

static int announced;
static long long announcedCode;
void ArchipelagoSession_CheckSent(long long code) { announced++; announcedCode = code; }

void AP_TrapReceive(int effect) { trapsFired++; lastTrap = effect; }

bool AdventureSession_HasPadHost(void) { return true; }
b32 LOAD_IsOpen_RacingOrBattle(void) { return racing; }
int ctr_cfg_active(void) { return 1; }
int ap_content_plan_room_current(void) { return connected; }
uint64_t ap_content_plan_room_identity(void) { return 77; }
int ap_net_is_connected(void) { return connected; }
int ap_net_wumpa_ready(void) { return connected && walletReady; }
int ap_net_wumpa_pending(void) { return pending; }
int ap_net_wumpa_bought(long long code) { (void)code; return bought; }
long long ap_net_wumpa_lifetime(void) { return lifetime; }
long long ap_net_wumpa_balance(void) { return lifetime - spent; }
void ap_net_wumpa_credit(int n) { lifetime += n; }
int ap_net_wumpa_buy(long long code, int price, int unlock)
{
	(void)code; (void)price; (void)unlock;
	buys++;
	pending = buyAnswer == 0;
	return buyAnswer;
}
int ap_net_wumpa_hint(const long long *codes, int n) { (void)codes; hints++; hintedCodes = n; return 1; }
int ap_net_location_checked(long long code) { (void)code; return checked; }
int ap_net_self_slot(void) { return TEST_ME; }
int ap_net_scouts_ready(void) { return connected; }
static long long scoutItem = 1;
static const char *scoutName = "Real Trap";
static int friendGame; // whether the other player has CTR
int ap_net_player_is_ctr(int player) { return player == TEST_ME || friendGame; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags)
{
	(void)code;
	if (item) { *item = scoutItem; }
	if (player) { *player = owner; }
	if (flags) { *flags = scoutFlags; }
	return 1;
}
int ap_net_scout_text(long long code, char *item, int itemSize, char *player, int playerSize)
{
	(void)code;
	snprintf(item, itemSize, "%s", scoutName);
	snprintf(player, playerSize, "Friend");
	return 1;
}
int ap_net_fx_store(int which, long long *value, unsigned *rev) { (void)which; *value = marker; *rev = 0; return markerState; }
void ap_net_fx_store_write(int which, long long value, const char *op) { (void)which; (void)op; marker = value; markerWrites++; }

void RB_Player_ModifyWumpa(struct Driver *driver, int delta)
{
	ArchipelagoShop_FruitChanging(driver, delta);
	const int next = driver->numWumpas + delta;
	driver->numWumpas = (s8)(next < 0 ? 0 : next > DRIVER_WUMPA_MAX_COUNT ? DRIVER_WUMPA_MAX_COUNT : next);
}

static void Begin(void)
{
	ArchipelagoShop_Reset();
	memset(&game, 0, sizeof(game));
	memset(&kart, 0, sizeof(kart));
	memset(&ctr_cfg, 0, sizeof(ctr_cfg));
	memset(&ctr_wumpa_shop, 0, sizeof(ctr_wumpa_shop));
	sdata->gGT = &game;
	sdata->Loading.stage = LOAD_IDLE;
	game.drivers[0] = &kart;
	game.numPlyrCurrGame = 1;
	ctr_wumpa_shop.state = AP_WUMPA_SHOP_VALID;
	ctr_wumpa_shop.slots = 2;
	ctr_wumpa_shop.hints = 1;
	for (int hub = 0; hub < ARCHIPELAGO_SHOP_HUBS; hub++)
	{
		for (int i = 0; i < 2; i++) { ctr_wumpa_shop.slot[hub][i] = (AP_WumpaShopSlot){AP_WumpaShopCode(hub, i + 1), TEST_PRICE, 0}; }
	}
	connected = walletReady = true;
	pending = bought = checked = racing = false;
	lifetime = 100;
	spent = 0;
	marker = NO_RECEIPT;
	markerState = AP_FXM_STORE_ABSENT;
	markerWrites = buys = buyAnswer = hints = hintedCodes = 0;
	owner = TEST_ME;
	scoutFlags = 0;
	trapsFired = 0;
	announced = 0;
	lastTrap = NO_TRAP;
}

static void EnterHub(void)
{
	racing = false;
	game.levelID = N_SANITY_BEACH;
	game.gameMode1 = ADVENTURE_MODE | ADVENTURE_ARENA;
}

static void StartRace(int fruit)
{
	racing = true;
	game.levelID = TEST_LEVEL;
	game.gameMode1 = ADVENTURE_MODE;
	kart.actionsFlagSet = 0;
	kart.numWumpas = (s8)fruit;
	game.trafficLightsTimer = 1000;
	ArchipelagoShop_Frame();
	game.trafficLightsTimer = -960;
	ArchipelagoShop_Frame();
}

static void TestPurchase(void)
{
	struct ArchipelagoShopRow row;
	long long code;
	CTR_TEST_SECTION("a confirmed row is bought once and settles from the wallet");
	Begin();
	EnterHub();
	CTR_TEST_CHECK_EQ(ArchipelagoShop_Count(0), 2, "the room decides how many rows a hub has");
	CTR_TEST_CHECK(ArchipelagoShop_Row(0, 1, &row), "the second row exists");
	CTR_TEST_CHECK_EQ(row.price, TEST_PRICE, "the room sets the price");
	CTR_TEST_CHECK(!ArchipelagoShop_Row(0, 2, &(struct ArchipelagoShopRow){0}), "there is no third row");
	CTR_TEST_CHECK_EQ(ArchipelagoShop_Buy(&row), ARCHIPELAGO_SHOP_BUY_SENT, "a covered price is sent");
	CTR_TEST_CHECK_EQ(ArchipelagoShop_Buy(&row), ARCHIPELAGO_SHOP_BUY_BUSY, "a second press waits for the first");
	CTR_TEST_CHECK_EQ(buys, 1, "the second press never reaches the room");
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(ArchipelagoShop_TakeOutcome(&code), ARCHIPELAGO_SHOP_OUTCOME_NONE, "nothing is sold before the room answers");
	CTR_TEST_CHECK_EQ(announced, 0, "and nothing is announced");
	pending = false;
	bought = true;
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(ArchipelagoShop_TakeOutcome(&code), ARCHIPELAGO_SHOP_OUTCOME_BOUGHT, "the wallet confirms the sale");
	CTR_TEST_CHECK(code == row.code, "the outcome names its row");
	CTR_TEST_CHECK_EQ(ArchipelagoShop_TakeOutcome(&code), ARCHIPELAGO_SHOP_OUTCOME_NONE, "a sale is reported once");
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK(announced == 1 && announcedCode == row.code, "the hub feed hears of the sale once");

	CTR_TEST_SECTION("a lost connection leaves the purchase open");
	// Settling on !pending alone fails here.
	Begin();
	EnterHub();
	ArchipelagoShop_Row(0, 0, &row);
	ArchipelagoShop_Buy(&row);
	connected = pending = false;
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK(ArchipelagoShop_Buying(), "an outage does not report a refusal");
	CTR_TEST_CHECK_EQ(announced, 0, "nor a sale");
	connected = bought = true;
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(ArchipelagoShop_TakeOutcome(&code), ARCHIPELAGO_SHOP_OUTCOME_BOUGHT, "the reloaded wallet settles it");
	CTR_TEST_CHECK_EQ(announced, 1, "a sale settled after a reconnect is announced once");

	CTR_TEST_SECTION("only the confirmed row in its own hub can be bought");
	Begin();
	EnterHub();
	ArchipelagoShop_Row(0, 0, &row);
	ctr_wumpa_shop.slot[0][0].price++;
	CTR_TEST_CHECK_EQ(ArchipelagoShop_Buy(&row), ARCHIPELAGO_SHOP_BUY_CHANGED, "a new price needs a new confirmation");
	ArchipelagoShop_Row(1, 0, &row);
	CTR_TEST_CHECK_EQ(ArchipelagoShop_Buy(&row), ARCHIPELAGO_SHOP_BUY_WRONG_PLACE, "another hub's shelf is out of reach");
	connected = false;
	CTR_TEST_CHECK_EQ(ArchipelagoShop_Buy(&row), ARCHIPELAGO_SHOP_BUY_NOT_READY, "nothing is sold offline");
	CTR_TEST_CHECK_EQ(buys, 0, "no refused press reaches the room");
}

static void TestSpoilers(void)
{
	struct ArchipelagoShopRow row;
	CTR_TEST_SECTION("a disguised trap stays disguised until it is sold");
	Begin();
	EnterHub();
	owner = TEST_FRIEND;
	scoutFlags = AP_ITEM_FLAG_TRAP;
	ctr_cfg.shop_trap_items = AP_SHOP_TRAPS_GENERIC;
	ArchipelagoShop_Row(0, 0, &row);
	CTR_TEST_CHECK((row.flags & AP_ITEM_FLAG_TRAP) == 0, "the flags hide the trap");
	CTR_TEST_CHECK(strstr(row.text, "REAL TRAP") == NULL, "the text hides the trap");
	ArchipelagoShop_Opened();
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(hints, 0, "opening the shop does not hint a trap");
	checked = true;
	ArchipelagoShop_Row(0, 0, &row);
	CTR_TEST_CHECK(strcmp(row.text, "REAL TRAP (FRIEND)") == 0, "a sold row shows the real item");

	Begin();
	EnterHub();
	ArchipelagoShop_Opened();
	ArchipelagoShop_Frame();
	ArchipelagoShop_Opened();
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(hints, 1, "a second visit does not hint again");
	CTR_TEST_CHECK_EQ(hintedCodes, 2, "every unsold row is hinted together");
}

static void TestNames(void)
{
	struct ArchipelagoShopRow row;
	CTR_TEST_SECTION("upgrades have the same short names as in the feed");
	Begin();
	EnterHub();
	owner = TEST_ME;
	scoutFlags = 0;
	scoutItem = AP_FIRE_ITEM_FIRST + 6;
	scoutName = "Progressive Blue Fire (Ripper Roo)";
	ArchipelagoShop_Row(0, 0, &row);
	CTR_TEST_CHECK(!strcmp(row.text, "ROO BLUE FIRE+"), "your own upgrade");
	owner = TEST_FRIEND;
	friendGame = 1;
	ArchipelagoShop_Row(0, 0, &row);
	CTR_TEST_CHECK(!strcmp(row.text, "ROO BLUE FIRE+ (FRIEND)"), "that of another CTR player");
	scoutItem = AP_CUSTOM_RACER_ITEM_BASE + 16 * 70 + AP_CUSTOM_RACER_ITEM_SLIDES;
	scoutName = "Progressive Powerslide (Emperor Velo XVII)";
	ArchipelagoShop_Row(0, 0, &row);
	CTR_TEST_CHECK(!strcmp(row.text, "EMPEROR VELO XVII SLIDE+ (FRIEND)"), "a custom racer");
	scoutName = "Progressive Powerslide (ABCDEFGHIJKLMNOPABCDEFGHIJKLMNOPABCDEFGHIJKLMNOPABCDEFGHIJKLMNOP)";
	ArchipelagoShop_Row(0, 0, &row);
	CTR_TEST_CHECK(strstr(row.text, " SLIDE+ (FRIEND)") != NULL, "a 64-byte racer name keeps the shop upgrade");
	friendGame = 0;
	scoutItem = AP_FIRE_ITEM_FIRST + 6;
	scoutName = "Hookshot";
	ArchipelagoShop_Row(0, 0, &row);
	CTR_TEST_CHECK(!strcmp(row.text, "HOOKSHOT (FRIEND)"), "the same number in another game is another item");
	scoutItem = 1;
	scoutName = "Real Trap";
}

static void TestRaceFruit(void)
{
	CTR_TEST_SECTION("overflow banks at once and the finish banks the kart");
	Begin();
	StartRace(0);
	RB_Player_ModifyWumpa(&kart, 8);
	CTR_TEST_CHECK_EQ(lifetime, 100, "fruit in the kart is not banked yet");
	RB_Player_ModifyWumpa(&kart, 5);
	CTR_TEST_CHECK_EQ(lifetime, 103, "fruit past ten banks immediately");
	RB_Player_ModifyWumpa(&kart, -3);
	kart.actionsFlagSet = ACTION_RACE_FINISHED | ACTION_BOT;
	game.gameMode1 |= END_OF_RACE;
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(lifetime, 110, "the finish banks what the hit left, even once the AI drives");
	sdata->Loading.stage = LOAD_RESTART;
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(lifetime, 110, "leaving after the finish pays nothing more");

	CTR_TEST_SECTION("a restart cannot farm starting fruit");
	Begin();
	StartRace(4);
	RB_Player_ModifyWumpa(&kart, 2);
	StartRace(4);
	CTR_TEST_CHECK_EQ(lifetime, 102, "only the two picked up are banked, without seeing a load stage");
	sdata->Loading.stage = LOAD_RESTART;
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(lifetime, 102, "an untouched retry banks nothing");

	CTR_TEST_SECTION("races outside Adventure never bank");
	Begin();
	StartRace(0);
	game.gameMode1 = ARCADE_MODE;
	RB_Player_ModifyWumpa(&kart, 10);
	RB_Player_ModifyWumpa(&kart, 10);
	CTR_TEST_CHECK_EQ(lifetime, 100, "an Arcade race leaves the bank alone");
}

static void Receive(long long index)
{
	ArchipelagoShop_Receipt(AP_ITEM_BASE + AP_WUMPA_BIG_BUNDLE_ITEM_INDEX, index);
	ArchipelagoShop_ReceiptsEnd();
}

static void TestReceipts(void)
{
	CTR_TEST_SECTION("received fruit pays once per room");
	Begin();
	markerState = AP_FXM_STORE_PENDING;
	Receive(4);
	CTR_TEST_CHECK_EQ(lifetime, 100, "nothing is paid before the room's marker arrives");
	markerState = AP_FXM_STORE_ABSENT;
	ArchipelagoShop_ReceiptsEnd();
	CTR_TEST_CHECK_EQ(lifetime, 110, "a held bundle pays when it does");
	CTR_TEST_CHECK(marker == 4 && markerWrites == 1, "the marker covers the bundle");
	marker = NO_RECEIPT; // the write was lost with the connection
	ArchipelagoShop_ReceiptsReset();
	Receive(4);
	CTR_TEST_CHECK_EQ(lifetime, 110, "a reconnect replay pays nothing");
	CTR_TEST_CHECK(marker == 4, "and the lost marker is written again");

	CTR_TEST_SECTION("fruit received in a race goes to the kart first");
	Begin();
	StartRace(0);
	Receive(0);
	ArchipelagoShop_Receipt(AP_ITEM_BASE + TEST_FRUIT, 1);
	ArchipelagoShop_ReceiptsEnd();
	game.gameMode1 |= 1; // paused
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(kart.numWumpas, 0, "a paused race waits");
	game.gameMode1 &= ~PAUSE_ALL;
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(kart.numWumpas, DRIVER_WUMPA_MAX_COUNT, "the kart fills to ten");
	CTR_TEST_CHECK_EQ(lifetime, 101, "the rest is banked");
}

static void TestStartingFruit(void)
{
	const long long item = AP_ITEM_BASE + AP_WUMPA_PROGRESSIVE_ITEM_INDEX;
	CTR_TEST_SECTION("every attempt starts with the received fruit, never banked");
	Begin();
	for (int i = 0; i < 3; i++) { ArchipelagoShop_Receipt(item, i); }
	ArchipelagoShop_ReceiptsEnd();
	racing = true;
	StartRace(2);
	CTR_TEST_CHECK_EQ(kart.numWumpas, 5, "three on top of the kart's own two");
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(kart.numWumpas, 5, "once per attempt");
	ArchipelagoShop_Receipt(item, 3);
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(kart.numWumpas, 5, "a new one counts from the next attempt");
	RB_Player_ModifyWumpa(&kart, 1);
	StartRace(2);
	CTR_TEST_CHECK_EQ(lifetime, 101, "a restart banks only the one picked up");
	CTR_TEST_CHECK_EQ(kart.numWumpas, 6, "and starts with all four");

	ArchipelagoShop_ReceiptsReset();
	for (int i = 0; i < 4; i++) { ArchipelagoShop_Receipt(item, i); }
	ArchipelagoShop_Frame();
	CTR_TEST_CHECK_EQ(kart.numWumpas, 6, "a reconnect in the race adds nothing");
	for (int i = 4; i < 14; i++) { ArchipelagoShop_Receipt(item, i); }
	StartRace(2);
	CTR_TEST_CHECK_EQ(kart.numWumpas, DRIVER_WUMPA_MAX_COUNT, "never more than a full kart");
	CTR_TEST_CHECK_EQ(lifetime, 101, "and nothing over it is banked");
}

static void TestTraps(void)
{
	const long long icy = AP_ITEM_BASE + 16;
	CTR_TEST_SECTION("a received trap fires once per room");
	Begin();
	markerState = AP_FXM_STORE_PENDING;
	ArchipelagoShop_Receipt(icy, 2);
	ArchipelagoShop_ReceiptsEnd();
	CTR_TEST_CHECK_EQ(trapsFired, 0, "it waits for the room's marker");
	markerState = AP_FXM_STORE_ABSENT;
	ArchipelagoShop_ReceiptsEnd();
	CTR_TEST_CHECK(trapsFired == 1 && lastTrap == AP_TRAP_ICY, "then fires the effect the item stands for");
	CTR_TEST_CHECK_EQ(marker, 2, "the room remembers it");
	ArchipelagoShop_ReceiptsReset();
	markerState = AP_FXM_STORE_VALID;
	ArchipelagoShop_Receipt(icy, 2);
	ArchipelagoShop_ReceiptsEnd();
	CTR_TEST_CHECK_EQ(trapsFired, 1, "a reconnect does not repeat it");
	ArchipelagoShop_Reset(); // the game was closed
	ArchipelagoShop_Receipt(icy, 2);
	ArchipelagoShop_Receipt(icy, 3);
	ArchipelagoShop_Receipt(AP_ITEM_BASE + AP_WUMPA_BIG_BUNDLE_ITEM_INDEX, 4);
	ArchipelagoShop_ReceiptsEnd();
	CTR_TEST_CHECK(trapsFired == 2 && marker == 4 && lifetime == 110, "after a restart only the new trap and fruit count");
}

int main(void)
{
	TestPurchase();
	TestSpoilers();
	TestNames();
	TestRaceFruit();
	TestReceipts();
	TestStartingFruit();
	TestTraps();
	return CtrTest_Summary();
}
