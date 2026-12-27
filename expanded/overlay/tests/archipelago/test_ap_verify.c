// Exercise the real session adapter, native verifier and diagnostic log.
// The transport and the content plan below stand in for one small room.
#include <shared/ctr_test.h>
#include <common.h>
#include <game/adventure-rules/ArchipelagoSession.c>

ctr_seed_config ctr_cfg;
static ctr_content_bosses bosses = {.present = 1};
static int slots = 1, source = 1, ready, scouts, bossKnown, checked, pending, sweeps;
static int total = 2, failModel, messages, grants;
static long long location = 1;
static unsigned wins;
static char message[256];
enum { ITEM = 35010014, SPARSE = ITEM + 4096 };

int ctr_cfg_active(void) { return 1; }
int ap_content_plan_present(void) { return 1; }
int ap_content_plan_active(void) { return 1; }
const ctr_content_bosses *ap_content_plan_bosses(void) { return &bosses; }
int ap_net_is_connected(void) { return 1; }
int ap_net_self_slot(void) { return 1; }
int ap_net_player_count(void) { return slots; }
int ap_net_doors_ready(void) { return ready; }
int ap_net_checks_in_flight(void) { return pending; }
int ap_net_checked_count(void) { return checked; }
int ap_net_location_count(void) { return total; }
int ap_net_location_checked(long long id) { return id == 1 && checked; }
int ap_net_recv_batch_player(int pos) { return source; }
long long ap_net_recv_batch_location(int pos) { return location; }
int ap_net_scouts_ready(void) { return scouts; }
int ap_net_boss_won_known(void) { return bossKnown; }
unsigned ap_net_boss_won_bits(void) { return wins; }
int ap_net_scout_known(long long code, long long *item, int *player, unsigned *flags)
{
	*item = ITEM;
	*player = (int)code;
	*flags = 1;
	return 1;
}

void AP_LogLine(const char *text)
{
	++messages;
	snprintf(message, sizeof(message), "%s", text);
}

int ap_content_plan_verify(const ap_content_verify_io *io, ap_content_verify_result *result)
{
	++sweeps;
	*result = (ap_content_verify_result){.total = 2};
	if (failModel) { return 0; }
	int64_t item = 0;
	CTR_TEST_CHECK(io->scout(io->ctx, 1, &item) && item == ITEM, "own scout banks the reward");
	CTR_TEST_CHECK(io->scout(io->ctx, 2, &item) && !item, "other slot's scout cannot credit this slot");
	CTR_TEST_CHECK_EQ(io->checked(io->ctx, 1), checked, "read the server's checks");
	CTR_TEST_CHECK_EQ(io->won(io->ctx, AP_BOSS_WON_LOCATION_CODE(0)), !!(wins & AP_BOSS_WON_BIT(0)), "personal boss win");
	CTR_TEST_CHECK_EQ(io->won(io->ctx, AP_BOSS_WON_OXIDE_FIRST_CODE), !!(wins & AP_BOSS_WON_OXIDE_FIRST), "first Oxide win");
	grants = io->foreign(io->ctx, ITEM) + io->foreign(io->ctx, SPARSE);
	result->reachable = 1 + !!grants;
	result->goal = !!grants;
	return 1;
}

int main(void)
{
	HostVerifyReset();
	HostVerifyReceive(ITEM, 0);
	HostVerifyFrame();
	ready = 1;
	HostVerifyFrame();
	scouts = 1;
	HostVerifyFrame();
	bossKnown = 1;
	ctr_cfg.schema_newer = 1;
	HostVerifyFrame();
	ctr_cfg.schema_newer = 0;
	pending = 1;
	HostVerifyFrame();
	CTR_TEST_CHECK_EQ(sweeps, 0, "wait for replay, scouts, storage, compatible schema and settled checks");
	pending = 0;
	HostVerifyFrame();
	CTR_TEST_CHECK(!grants && strstr(message, "GOAL BLOCKED"), "own receipt not counted twice");
	HostVerifyFrame();
	CTR_TEST_CHECK_EQ(sweeps, 1, "idle frames are cheap");
	location = -1;
	HostVerifyReceive(ITEM, 0);
	HostVerifyFrame();
	CTR_TEST_CHECK(grants == 1 && strstr(message, "seed OK"), "starting inventory changes the verdict");
	const int successful = messages;
	source = 2;
	location = 1;
	HostVerifyReceive(SPARSE, 0);
	HostVerifyFrame();
	CTR_TEST_CHECK_EQ(grants, 2, "foreign receipt with colliding item and location numbers");
	checked = 1;
	HostVerifyFrame();
	wins = AP_BOSS_WON_BIT(0) | AP_BOSS_WON_OXIDE_FIRST;
	HostVerifyFrame();
	CTR_TEST_CHECK_EQ(sweeps, 5, "a check and then a personal win each invalidate the verdict");
	CTR_TEST_CHECK_EQ(messages, successful, "unchanged successful sweeps stay quiet");
	HostVerifyReset();
	HostVerifyReceive(SPARSE, 0);
	HostVerifyFrame();
	CTR_TEST_CHECK_EQ(messages, successful + 1, "same success in a new room is visible");
	HostVerifyReset();
	slots = 2;
	HostVerifyFrame();
	CTR_TEST_CHECK(!grants && strstr(message, "waiting on other worlds"), "replay clears old items and multiworld stays advisory");
	const int last = messages;
	wins = 0;
	HostVerifyFrame();
	CTR_TEST_CHECK_EQ(messages, last, "no repeated multiworld waiting log");
	HostVerifyReset();
	HostVerifyFrame();
	CTR_TEST_CHECK_EQ(messages, last + 1, "a new room gets its own log");
	slots = 1;
	HostVerifyReset();
	total = 3;
	HostVerifyFrame();
	CTR_TEST_CHECK(strstr(message, "INDETERMINATE"), "partial coverage");
	HostVerifyReset();
	total = 2;
	failModel = 1;
	HostVerifyFrame();
	CTR_TEST_CHECK(strstr(message, "INDETERMINATE"), "unsupported model");
	HostVerifyReset();
	failModel = 0;
	for (int i = 0; i <= VERIFY_RECEIPTS; ++i) { HostVerifyReceive(ITEM + i, 0); }
	HostVerifyFrame();
	CTR_TEST_CHECK(strstr(message, "INDETERMINATE"), "tally overflow");
	return CtrTest_Summary();
}
