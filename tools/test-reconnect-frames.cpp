// Per-frame cost of ap_net_poll() across real reconnects (#147).
//
// Links the production transport and the real apclientpp, and drives it as the
// client does: one poll per 60 Hz frame, then one drain of up to 64 items.
// tools/test-reconnect-frames.py builds and runs every mode.
//
//   session URI ITEMS CONNECTIONS CODE...
//                                  fake-ap-reconnect-server.py must be running;
//                                  one open location per loss, earned offline
//   interrupted ...               same, every loss lands during catch-up
//   silent                         a server that accepts TCP and says nothing
//   dns                            a resolver that hangs, then fails
//
// The menu enters the hub once ap_net_doors_ready() holds. The HUB line shows the
// first connection's cost after that, and how many name packages came too late.
//
// Prints one RESULT line per connection (or per offline mode). Wall time is
// what the player feels; cpu time is the thread's own work and is stable on a
// busy machine. Exits 1 on any lost, repeated or reordered item, check or death.
#include <arpa/inet.h>
#include <dlfcn.h>
#include <netdb.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "../ap/ap_net.h"
#include "../ap/ap_seedcfg.h"

static bool g_verbose;
extern "C" void AP_LogLine(const char *line)
{
	if (g_verbose) std::fprintf(stderr, "LOG %s", line);
}

// Overrides libc for this program. asio resolves on its own thread.
static std::atomic<int> g_dns_delay_ms{0}, g_dns_calls{0};
extern "C" int getaddrinfo(const char *node, const char *service, const struct addrinfo *hints, struct addrinfo **out)
{
	if (g_dns_delay_ms > 0)
	{
		++g_dns_calls;
		std::this_thread::sleep_for(std::chrono::milliseconds(g_dns_delay_ms));
		return EAI_AGAIN;
	}
	using Real = int (*)(const char *, const char *, const struct addrinfo *, struct addrinfo **);
	static Real real = (Real)dlsym(RTLD_NEXT, "getaddrinfo");
	return real(node, service, hints, out);
}

using Clock = std::chrono::steady_clock;
static double cpu_ms()
{
	timespec t;
	clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

#ifdef CTR_EXPANDED_AP
#include "../ap/ap_expanded_venue.h"

static const char *check_tracks()
{
    static char why[256];
    const char *root = std::getenv("CTR_TEST_TRACKS");
    if (!root || !*root) return "Point CTR_TEST_TRACKS to the packaged assets/tracks folder.";
    if (!ap_xvenue_plan_supported(why, sizeof(why))) return why;
    for (int source = 0; source < AP_XVENUE_SOURCES; ++source) {
        if (!ap_xvenue_uses(source)) continue;
        ap_xvenue_pin pin;
        if (source < AP_XVENUE_CORTEX || !ap_xvenue_pin_of(source, &pin))
            return "Unexpected track in the catch-up fixture.";
        const auto dir = std::string(root) + (source == AP_XVENUE_CORTEX
            ? "/Cortex Vortex/" : "/Cortex Vortex Relic/");
        if (!ap_xvenue_check_files(&pin, (dir + "track.lev").c_str(),
                                   (dir + "track.vrm").c_str(), why, sizeof(why))) return why;
    }
    return nullptr;
}

static const char *const PHASES[AP_NET_PHASE_COUNT] = {"connect", "slot_data", "scouts", "items", "checks", "storage", "solo", "journal"};
static double g_phase_worst[AP_NET_PHASE_COUNT];
static void phase(enum APNetPhase id, int begin)
{
	static double start[AP_NET_PHASE_COUNT];
	if (begin) start[id] = cpu_ms();
	else g_phase_worst[id] = std::max(g_phase_worst[id], cpu_ms() - start[id]);
}
#endif

struct Cost
{
	double worst = 0, worst_cpu = 0, total_cpu = 0;
	int frames = 0, over16 = 0;
	void poll()
	{
		const double cpu = cpu_ms();
		const auto start = Clock::now();
		ap_net_poll();
		const double wall = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
		const double used = cpu_ms() - cpu;
		if (wall > worst) worst = wall;
		if (used > worst_cpu) worst_cpu = used;
		total_cpu += used;
		++frames;
		over16 += wall > 1000.0 / 60;
	}
	void add(const Cost &other)
	{
		worst = std::max(worst, other.worst);
		worst_cpu = std::max(worst_cpu, other.worst_cpu);
		total_cpu += other.total_cpu;
		frames += other.frames;
		over16 += other.over16;
	}
	void print(const char *name) const
	{
		std::printf("RESULT %s frames=%d worst_ms=%.2f worst_cpu_ms=%.2f total_cpu_ms=%.2f over_16ms=%d", name, frames,
		            worst, worst_cpu, total_cpu, over16);
	}
};

// Every downloaded name package is stored in the poll that handles it.
static int stored_packages()
{
	const char *cache = std::getenv("XDG_CACHE_HOME");
	std::error_code error;
	int count = 0;
	if (!cache) return 0;
	for (std::filesystem::recursive_directory_iterator it(cache, error), end; !error && it != end; it.increment(error))
		count += it->path().extension() == ".json";
	return count;
}

static int g_failures;
static void expect(bool ok, const char *what)
{
	if (ok) return;
	std::printf("FAIL %s\n", what);
	++g_failures;
}

static int offline(const char *name, const char *uri, int seconds)
{
	if (ap_net_init("reconnect-frames", "Crash Team Racing", uri)) return 2;
	ap_net_connect_slot("Harness", "");
	Cost cost;
	const auto end = Clock::now() + std::chrono::seconds(seconds);
	auto next = Clock::now();
	while (Clock::now() < end)
	{
		cost.poll();
		next = std::max(next + std::chrono::microseconds(16667), Clock::now());
		std::this_thread::sleep_until(next);
	}
	const auto start = Clock::now();
	ap_net_shutdown();
	cost.print(name);
	std::printf(" shutdown_ms=%.2f lookups=%d status=%d\n",
	            std::chrono::duration<double, std::milli>(Clock::now() - start).count(), g_dns_calls.load(), ap_net_status());
	return 0;
}

static int session(const char *uri, int wanted, int connections, bool interrupted, const std::vector<long long> &codes)
{
	if (ap_net_init("reconnect-frames", "Crash Team Racing", uri)) return 2;
#ifdef CTR_EXPANDED_AP
	ap_net_set_venue_verifier(check_tracks);
	ap_net_set_phase_timer(phase);
#endif
	ap_net_connect_slot("Harness", "");
	Cost cost, hub;
	int hub_packages = -1;
	int connection = 0, received = 0, drains = 0, deaths = 0, items_done_frame = 0;
	long long held = 0;
	int partial = 0;
	bool was_connected = false, named = false;
	double catchup_ms = 0;
	Clock::time_point dropped = Clock::now(), quiet{};
	auto finish = [&]() {
		char name[32];
		std::snprintf(name, sizeof name, "connection=%d", connection);
		cost.print(name);
		std::printf(" items=%d drains=%d catchup_frames=%d since_loss_ms=%.0f deaths=%d names=%d\n", received, drains,
		            items_done_frame, catchup_ms, deaths, named);
		// A connection may be cut during catch-up. The last one never is.
		const bool whole = !interrupted || connection == connections;
		partial += received < wanted;
		expect(whole ? received == wanted : received <= wanted, "every item arrives once per connection");
		expect(whole ? deaths == 1 : deaths <= 1, "one DeathLink per connection");
		expect(!whole || named, "item, sender and location names resolve");
#ifdef CTR_EXPANDED_AP
		std::printf("PHASES connection=%d worst cpu ms:", connection);
		for (int i = 0; i < AP_NET_PHASE_COUNT; ++i) std::printf(" %s=%.2f", PHASES[i], g_phase_worst[i]);
		std::printf("\n");
		std::fill(g_phase_worst, g_phase_worst + AP_NET_PHASE_COUNT, 0.0);
#endif
		cost = Cost();
		if (connection != 1) return;
		hub.print("hub");
		const int late = hub_packages < 0 ? 0 : stored_packages() - hub_packages;
		std::printf(" packages=%d late_packages=%d\n", hub_packages, late);
		// An interrupted first connection may never open the hub.
		expect(hub_packages > 0 || (interrupted && hub_packages < 0), "names arrive before the hub opens");
		expect(hub_packages < 0 || !late, "no name package is handled after the hub opens");
	};
	const auto deadline = Clock::now() + std::chrono::seconds(80);
	auto next = Clock::now();
	while (Clock::now() < deadline && ap_net_status() != AP_NET_STATUS_ERROR)
	{
		if (hub_packages >= 0 && connection == 1)
		{
			// Same poll, counted for both.
			Cost frame;
			frame.poll();
			cost.add(frame);
			hub.add(frame);
		}
		else cost.poll();
		const bool connected = ap_net_is_connected();
		if (was_connected && !connected)
		{
			finish();
			dropped = Clock::now();
			// Earned while the line is down. It must reach the room exactly once.
			held = connection <= (int)codes.size() ? codes[connection - 1] : 0;
			expect(ap_net_location_exists(held) && !ap_net_location_checked(held), "the held check is open");
			std::printf("EARNED %lld\n", held);
			ap_net_send_location(held);
			ap_net_send_location(held);
		}
		was_connected = connected;
		if (ap_net_take_recv_reset())
		{
			++connection;
			received = drains = deaths = 0;
			named = false;
			quiet = Clock::now();
		}
		long long items[64];
		const int n = connected ? ap_net_drain_items(items, 64) : 0;
		if (n) ++drains;
		for (int i = 0; i < n; ++i)
		{
			expect(ap_net_recv_batch_index(i) == received, "items keep the server's order");
			expect(items[i] == 35010000LL + received * 7LL % 190, "items keep their id");
			++received;
		}
		if (n && received == wanted)
		{
			items_done_frame = cost.frames;
			catchup_ms = std::chrono::duration<double, std::milli>(Clock::now() - dropped).count();
		}
		if (connected && !named && ap_net_scouts_ready())
		{
			char item[128], player[128];
			named = ap_net_item_text(35010000LL, 2, item, sizeof item, player, sizeof player) &&
			        std::strcmp(item, "Unknown") && *item && !std::strcmp(player, "Player2");
		}
		if (connection == 1 && hub_packages < 0 && ap_net_doors_ready()) hub_packages = stored_packages();
		char cause[128], source[128];
		while (ap_net_deathlink_take(cause, sizeof cause, source, sizeof source)) ++deaths;
		if (connection == connections && received == wanted && named && Clock::now() - quiet > std::chrono::milliseconds(1000)) break;
		next = std::max(next + std::chrono::microseconds(16667), Clock::now());
		std::this_thread::sleep_until(next);
	}
	expect(connection == connections, "every reconnect is admitted");
	expect(!interrupted || partial, "at least one loss lands during catch-up");
	finish();
	ap_net_shutdown();
	return g_failures != 0;
}

int main(int argc, char **argv)
{
	g_verbose = std::getenv("RECONNECT_VERBOSE") != nullptr;
	const std::string mode = argc > 1 ? argv[1] : "";
	if ((mode == "session" || mode == "interrupted") && argc >= 5)
	{
		std::vector<long long> codes;
		for (int i = 5; i < argc; ++i) codes.push_back(std::atoll(argv[i]));
		return session(argv[2], std::atoi(argv[3]), std::atoi(argv[4]), mode == "interrupted", codes);
	}
	if (mode == "silent")
	{
		const int server = socket(AF_INET, SOCK_STREAM, 0);
		sockaddr_in address{};
		address.sin_family = AF_INET;
		address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		socklen_t size = sizeof address;
		if (bind(server, (sockaddr *)&address, size) || listen(server, 16) || getsockname(server, (sockaddr *)&address, &size)) return 2;
		return offline("silent", ("ws://127.0.0.1:" + std::to_string(ntohs(address.sin_port))).c_str(), 14);
	}
	if (mode == "dns")
	{
		g_dns_delay_ms = 8000;
		return offline("dns", "ws://room.invalid:38281", 20);
	}
	std::fprintf(stderr, "usage: %s session URI ITEMS CONNECTIONS CODE... | silent | dns\n", argv[0]);
	return 2;
}
