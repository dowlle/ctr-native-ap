#pragma once

#include <stdbool.h>

// The Wumpa Shop and its fruit for one connected AP player. The AP transport
// owns the wallet, the prices and the purchase transaction. Menus only read
// rows and hand back the row the player confirmed.

enum
{
	ARCHIPELAGO_SHOP_HUBS = 5,
	ARCHIPELAGO_SHOP_TEXT_CAPACITY = 72,
};

enum ArchipelagoShopStatus
{
	ARCHIPELAGO_SHOP_ABSENT,  // no AP room, or a room without a shop
	ARCHIPELAGO_SHOP_REFUSED, // the room's shop data is unreadable
	ARCHIPELAGO_SHOP_OFFLINE, // rows can be read, nothing can be bought
	ARCHIPELAGO_SHOP_LOADING, // the wallet has not arrived yet
	ARCHIPELAGO_SHOP_READY,
};

enum ArchipelagoShopRowState
{
	ARCHIPELAGO_SHOP_ROW_FOR_SALE,
	ARCHIPELAGO_SHOP_ROW_TOO_POOR,
	ARCHIPELAGO_SHOP_ROW_LOCKED,
	ARCHIPELAGO_SHOP_ROW_SOLD,
	ARCHIPELAGO_SHOP_ROW_PENDING,
};

enum ArchipelagoShopBuyResult
{
	ARCHIPELAGO_SHOP_BUY_SENT, // wait for TakeOutcome, this is not a sale yet
	ARCHIPELAGO_SHOP_BUY_NOT_READY,
	ARCHIPELAGO_SHOP_BUY_BUSY,
	ARCHIPELAGO_SHOP_BUY_LOCKED,
	ARCHIPELAGO_SHOP_BUY_TOO_POOR,
	ARCHIPELAGO_SHOP_BUY_SOLD,
	ARCHIPELAGO_SHOP_BUY_WRONG_PLACE, // not in this row's hub
	ARCHIPELAGO_SHOP_BUY_CHANGED,     // not the row the player confirmed
};

enum ArchipelagoShopOutcome
{
	ARCHIPELAGO_SHOP_OUTCOME_NONE,
	ARCHIPELAGO_SHOP_OUTCOME_BOUGHT,
	ARCHIPELAGO_SHOP_OUTCOME_NOT_BOUGHT, // the wallet does not hold it, nothing was charged
};

struct ArchipelagoShopRow
{
	unsigned long long room;
	long long code;
	int hub;
	int index;
	int price;
	int unlock; // lifetime banked fruit that puts the row on sale
	enum ArchipelagoShopRowState state;
	bool known;     // false until the room has named the item
	unsigned flags; // AP item flags as they may be shown, traps already disguised
	char text[ARCHIPELAGO_SHOP_TEXT_CAPACITY];
};

enum ArchipelagoShopStatus ArchipelagoShop_Status(void);
// The shop of the loaded hub, or -1 outside a single-player Adventure hub.
int ArchipelagoShop_CurrentHub(void);
int ArchipelagoShop_Count(int hub);
bool ArchipelagoShop_Row(int hub, int index, struct ArchipelagoShopRow *out);
// False until the wallet is known.
bool ArchipelagoShop_Wallet(long long *balance, long long *lifetime);
// Call once when the shop page opens. Sends the hints the room asks for.
void ArchipelagoShop_Opened(void);

// Pass the row that was on screen when the player confirmed.
enum ArchipelagoShopBuyResult ArchipelagoShop_Buy(const struct ArchipelagoShopRow *confirmed);
bool ArchipelagoShop_Buying(void);
// Returns a settled purchase once.
enum ArchipelagoShopOutcome ArchipelagoShop_TakeOutcome(long long *code);

// Session hooks. Frame runs once per game frame, during outages and loads too.
void ArchipelagoShop_Frame(void);
void ArchipelagoShop_Reset(void);
void ArchipelagoShop_ReceiptsReset(void);
void ArchipelagoShop_Receipt(long long item, long long index);
void ArchipelagoShop_ReceiptsEnd(void);

struct Driver;
// Call before a fruit change is applied and clamped to the kart's ten.
void ArchipelagoShop_FruitChanging(const struct Driver *driver, int delta);
