// Real-apclientpp reconnect catch-up benchmark against tools/fake-ap-server.py.
//
// Build from the repository root after ap/vendor/fetch-deps.sh:
//   g++ -std=c++17 -O1 -m32 -DCTR_AP -DCTR_CUSTOM_TRACKS -DAP_NO_SCHEMA -DASIO_STANDALONE \
//     -D_WEBSOCKETPP_CPP11_THREAD_=1 -D_WEBSOCKETPP_CPP11_STL_=1 \
//     -Iap/vendor/apclientpp -Iap/vendor/wswrap/include -Iap/vendor/websocketpp \
//     -Iap/vendor/asio/include -Iap/vendor/json/include -Iap \
//     tools/test-reconnect-catchup.cpp ap/ap_net.cpp ap/ap_seedcfg.cpp \
//     -lssl -lcrypto -lz -pthread \
//     -o /tmp/test-reconnect-catchup
// Run a server first, then: /tmp/test-reconnect-catchup ws://127.0.0.1:PORT COUNT
// For Expanded link against the built libctr_ap_transport.a instead of the two
// AP sources, define CTR_EXPANDED_AP and set CTR_TEST_TRACKS to assets/tracks.

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

#include "../ap/ap_net.h"
#include "../ap/ap_seedcfg.h"
#ifdef CTR_EXPANDED_AP
#include "../ap/ap_expanded_venue.h"
#include <string>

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
#endif

// The REAL parser is linked in (ap/ap_seedcfg.cpp): this harness must exercise
// the production admission path, including the bundled final track on Expanded.
extern "C" void AP_LogLine(const char *) {}

int main(int argc, char **argv)
{
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s ws://host:port item-count\n", argv[0]);
        return 2;
    }
    const int wanted = std::atoi(argv[2]);
    if (wanted <= 0 || ap_net_init("catchup-harness", "Crash Team Racing", argv[1]) != 0)
        return 2;
#ifdef CTR_EXPANDED_AP
    ap_net_set_venue_verifier(check_tracks);
#endif
    ap_net_connect_slot("Harness", "");

    using clock = std::chrono::steady_clock;
    double worst_ms = 0.0;
    double poll_total_ms = 0.0;
    int poll_calls = 0;
    int received = 0;
    const auto deadline = clock::now() + std::chrono::seconds(10);
    while (received < wanted && clock::now() < deadline) {
        const auto start = clock::now();
        ap_net_poll();
        const double elapsed = std::chrono::duration<double, std::milli>(clock::now() - start).count();
        if (elapsed > worst_ms)
            worst_ms = elapsed;
        poll_total_ms += elapsed;
        poll_calls++;
        long long items[64];
        int n;
        while ((n = ap_net_drain_items(items, 64)) > 0)
        {
            for (int i = 0; i < n; ++i)
                if (items[i] != 35000000LL + received + i)
                {
                    std::fprintf(stderr, "Unexpected item at index %d\n", received + i);
                    ap_net_shutdown();
                    return 1;
                }
            received += n;
        }
        if (received < wanted)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    ap_net_shutdown();
    std::printf("RESULT items=%d received=%d polls=%d worst_poll_ms=%.3f total_poll_ms=%.3f\n",
                wanted, received, poll_calls, worst_ms, poll_total_ms);
    return received == wanted ? 0 : 1;
}
