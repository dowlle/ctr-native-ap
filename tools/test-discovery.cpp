// Hidden Mode's list of places found (ap/ap_discovery.h): what is kept in the
// room, and what waits for a connection.
#include <cstdio>
#include "../ap/ap_discovery.h"

static int checks, failures;
static void expect(const char *name, bool ok)
{
	checks++;
	if (!ok) { std::printf("FAIL %s\n", name); failures++; }
}

int main()
{
	using J = nlohmann::json;
	expect("ids", AP_DiscoveryNode(16) == 16 && AP_DiscoveryNode(AP_CONTENT_GARAGE_CUP_PAD + 3) == 203 && AP_DiscoveryLeg(104, 4) == 2044 &&
	                  AP_DiscoveryLeg(AP_CONTENT_GARAGE_CUP_PAD, 1) == 3001);
	APDiscovery d;
	d.connect("SEED", 0, 2);
	expect("key", d.key == "ctr_discovery_v1:4:SEED:0:2");
	expect("nothing before the list arrives", !d.ready && !d.has(3));
	expect("a new place waits", d.record(3) && !d.record(3) && d.has(3) && d.update() == J{{"3", 1}});
	d.retrieved(J{{"5", 1}, {"1012", 1}});
	expect("the list joins it", d.ready && d.has(3) && d.has(5) && d.has(1012) && d.pending.size() == 1);
	d.reply(J{{"3", 1}, {"5", 1}, {"1012", 1}, {"7", 1}});
	expect("the answer settles it, another computer's too", d.pending.empty() && d.has(7));
	d.disconnected();
	expect("offline keeps what was found", !d.ready && d.has(5) && d.record(200));
	d.connect("SEED", 0, 2);
	expect("the same room keeps it", d.has(5) && d.pending.count(200) == 1);
	d.retrieved(J());
	expect("a room that lost its list gets the waiting place", d.ready && d.pending.count(200) == 1);
	d.connect("SEED", 0, 3);
	expect("another player starts with nothing", !d.has(5) && d.pending.empty() && !d.ready);
	for (const J &v : {J(3), J::array({3}), J{{"x", 1}}, J{{"-1", 1}}, J{{"123456", 1}}, J{{"", 1}}}) {
		d.retrieved(v);
		expect("an unreadable list is left alone", !d.ready && d.found.empty());
	}
	d.retrieved(J::object());
	expect("an empty list", d.ready && d.found.empty());
	std::printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
