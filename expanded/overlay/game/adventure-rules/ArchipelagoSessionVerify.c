// Part of ArchipelagoSession.c. Use the same log-only verdict and fixed-point
// sweep as native. Expanded owns the session and its received-item stream.
// Item codes can be sparse (custom racers). Saturating this table must yield
// an indeterminate verdict, never a false report that the seed is blocked.
enum { VERIFY_RECEIPTS = 4096 };
struct VerifyReceipt { int64_t code; int copies; };
static struct
{
	struct VerifyReceipt items[VERIFY_RECEIPTS];
	bool overflow;
	unsigned generation;
	int checked;
} s_verify;

static struct VerifyReceipt *HostVerifyItem(int64_t code)
{
	unsigned start = (uint64_t)code % VERIFY_RECEIPTS;
	for (unsigned i = 0; i < VERIFY_RECEIPTS; ++i)
	{
		struct VerifyReceipt *entry = &s_verify.items[(start + i) % VERIFY_RECEIPTS];
		if (!entry->copies || entry->code == code) { return entry; }
	}
	return NULL;
}

static int AP_VerifyForeignItemCodeCount(long long code)
{
	if (s_verify.overflow) { return -1; }
	const struct VerifyReceipt *entry = HostVerifyItem(code);
	return entry ? entry->copies : 0;
}

static unsigned AP_StateGen(void) { return s_verify.generation; }

#include <ap_verify.c>

static void HostVerifyReset(void)
{
	memset(&s_verify, 0, sizeof(s_verify));
	ap_vf_have = 0;
	ap_vf_last_success[0] = 0;
	ap_vf_wait_last_reachable = ap_vf_wait_last_keys = -1;
}

static void HostVerifyReceive(int64_t code, int position)
{
	// Own checks enter the sweep through scouts. Only starting inventory,
	// grants and rewards from other slots belong in the initial tally.
	if (ap_net_recv_batch_player(position) == ap_net_self_slot() && ap_net_recv_batch_location(position) > 0) { return; }
	struct VerifyReceipt *entry = HostVerifyItem(code);
	if (!entry || entry->copies == INT_MAX) { s_verify.overflow = true; }
	else
	{
		entry->code = code;
		++entry->copies;
	}
	++s_verify.generation;
}

static void HostVerifyFrame(void)
{
	// Do not diagnose half a replay (64 receipts per frame) or a check
	// still waiting for its server acknowledgement.
	if (!ap_net_doors_ready() || ap_net_checks_in_flight()) { return; }
	const int checked = ap_net_checked_count();
	if (checked != s_verify.checked)
	{
		s_verify.checked = checked;
		++s_verify.generation;
	}
	AP_VerifyOnFrame();
}
