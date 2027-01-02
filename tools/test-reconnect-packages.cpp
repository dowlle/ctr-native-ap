// Game packages across a reconnect, and teardown during a DNS outage (#147).
//
// Drives the REAL vendored apclientpp and wswrap without a server. Needs
// ap/vendor/fetch-deps.sh. Build + run (from the repo root):
//   g++ -m32 -std=c++17 -O1 -DAP_NO_SCHEMA -DASIO_STANDALONE \
//       -D_WEBSOCKETPP_CPP11_THREAD_=1 -D_WEBSOCKETPP_CPP11_STL_=1 \
//       -Iap/vendor/apclientpp -Iap/vendor/wswrap/include -Iap/vendor/websocketpp \
//       -Iap/vendor/asio/include -Iap/vendor/json/include \
//       tools/test-reconnect-packages.cpp -lssl -lcrypto -lz -pthread \
//       -o /tmp/test-reconnect-packages && /tmp/test-reconnect-packages
//
// What it pins:
//   1. a reconnect with unchanged checksums reads no package and requests none,
//   2. only a changed package is read and requested again, and its names win,
//   3. names resolve the same whatever order the packages arrive in,
//   4. deleting a socket whose DNS lookup hangs does not wait for the lookup,
//      neither while connecting nor after the open timeout.
#include <chrono>
#include <cstdio>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>
#include <netdb.h>

#include <nlohmann/json.hpp>
#define private public
#include "apclient.hpp"
#undef private

static int g_failures;
static void expect(bool ok, const char *what)
{
	std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
	g_failures += !ok;
}

// Every lookup hangs well past the 5 s open timeout, then fails.
extern "C" int getaddrinfo(const char *, const char *, const struct addrinfo *, struct addrinfo **)
{
	std::this_thread::sleep_for(std::chrono::milliseconds(8000));
	return EAI_AGAIN;
}

struct Store : APDataPackageStore
{
	std::map<std::string, nlohmann::json> disk;
	int loads = 0, current_calls = 0;
	bool load(const std::string &game, const std::string &checksum, nlohmann::json &data) override
	{
		++loads;
		auto it = disk.find(game);
		if (it == disk.end() || it->second["checksum"] != checksum) return false;
		data = it->second;
		return true;
	}
	bool save(const std::string &game, const nlohmann::json &data) override { disk[game] = data; return true; }
#ifndef TEST_BASELINE
	void current(const std::string &, const std::string &) override { ++current_calls; }
#endif
};

static nlohmann::json package(const std::string &tag, const std::string &checksum)
{
	return {{"checksum", checksum},
	        {"item_name_to_id", {{tag + " item", 7}, {tag + " own", 100 + (int)tag[0]}}},
	        {"location_name_to_id", {{tag + " place", 9}}}};
}

static void room_info(APClient &client, const std::map<std::string, std::string> &sums)
{
	nlohmann::json games = nlohmann::json::array();
	for (const auto &sum : sums) games.push_back(sum.first);
	const nlohmann::json version = {{"major", 0}, {"minor", 6}, {"build", 7}, {"class", "Version"}};
	client._state = APClient::State::SOCKET_CONNECTED;
	client._pendingDataPackageRequests = 0;
	client.onmessage(nlohmann::json::array({{{"cmd", "RoomInfo"}, {"time", 0.0}, {"version", version},
	    {"generator_version", version}, {"seed_name", "s"}, {"games", games}, {"datapackage_checksums", sums}}}).dump());
}

static void deliver(APClient &client, const nlohmann::json &games)
{
	client.onmessage(nlohmann::json::array({{{"cmd", "DataPackage"}, {"data", {{"games", games}}}}}).dump());
}

static double destroy_ms(int polls_ms)
{
	auto socket = std::make_unique<wswrap::WS>("ws://room.invalid:1", [] {}, [] {}, [](const std::string &) {}, [](const std::string &) {});
	const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(polls_ms);
	while (std::chrono::steady_clock::now() < end)
	{
		socket->poll();
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	const auto start = std::chrono::steady_clock::now();
	socket.reset();
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

int main()
{
	const std::map<std::string, std::string> sums = {{"Archipelago", "a1"}, {"Beta", "b1"}, {"Alpha", "c1"}};
	for (int order = 0; order < 2; ++order)
	{
		Store store;
		APClient client("uuid", "Alpha", "ws://127.0.0.1:1", "", &store);
		// Requests need a socket. This one never opens, so sending throws and
		// onmessage() logs it. The test counts the pending request itself.
		client._ws = std::make_unique<wswrap::WS>("ws://127.0.0.1:1", [] {}, [] {}, [](const std::string &) {}, [](const std::string &) {});
		room_info(client, sums);
		expect(!client.is_data_package_valid(), "a new client asks for the packages");
		const char *first = order ? "Beta" : "Alpha", *second = order ? "Alpha" : "Beta";
		deliver(client, {{first, package(first, sums.at(first))}, {"Archipelago", package("Zero", "a1")}});
		deliver(client, {{second, package(second, sums.at(second))}});
		expect(client.get_item_name(7, "Alpha") == "Alpha item" && client.get_item_name(7, "Beta") == "Beta item" &&
		       client.get_location_name(9, "Beta") == "Beta place", "each game resolves its own names");
		expect(client.get_item_name(7, "") == "Beta item" && client.get_location_name(9, "") == "Beta place",
		       "a shared id without a game resolves to the last game by name");
		expect(client.get_item_id("Alpha own") == 100 + 'A', "names map back to ids");

		store.loads = 0;
		room_info(client, sums);
		expect(store.loads == 0, "reconnect: unchanged packages are not read again");
		expect(client.is_data_package_valid() && client._pendingDataPackageRequests == 0, "reconnect: nothing is requested");
		expect(store.current_calls == 3, "reconnect: the store still learns each checksum");
		expect(client.get_item_name(7, "Alpha") == "Alpha item", "reconnect: names remain");

		auto changed = sums;
		changed["Alpha"] = "c2";
		store.loads = 0;
		room_info(client, changed);
		expect(store.loads == 1 && store.current_calls == 5 && !client.is_data_package_valid(),
		       "changed: only that package is read, then requested");
		client._pendingDataPackageRequests = 1;
		auto update = package("Alpha", "c2");
		update["item_name_to_id"] = {{"Alpha renamed", 7}};
		deliver(client, {{"Alpha", update}});
		expect(client.is_data_package_valid() && client.get_item_name(7, "Alpha") == "Alpha renamed" &&
		       client.get_item_name(7, "") == "Beta item", "changed: the new names win");
		expect(client.get_item_name(100 + 'A', "Alpha") == "Unknown" &&
		       client.get_item_name(100 + 'A', "") == "Unknown", "changed: a retired item has no cached name");
		auto beta = package("Beta", "b2");
		beta["location_name_to_id"] = nlohmann::json::object();
		beta["item_name_to_id"] = nlohmann::json::object();
		deliver(client, {{"Beta", beta}});
		expect(client.get_item_name(7, "") == "Zero item" && client.get_location_name(9, "") == "Zero place",
		       "changed: a shared ID falls back to the remaining owner");
		client._state = APClient::State::DISCONNECTED;
	}

	double connecting = 0, timed_out = 0;
	std::thread a([&] { connecting = destroy_ms(300); }), b([&] { timed_out = destroy_ms(5500); });
	a.join();
	b.join();
	std::printf("INFO teardown while connecting %.1f ms, after the open timeout %.1f ms\n", connecting, timed_out);
	expect(connecting < 500, "teardown does not wait for a hanging lookup");
	expect(timed_out < 500, "teardown after the open timeout does not wait either");
	// Let the detached lookups finish, so a sanitizer build sees their cleanup.
	std::this_thread::sleep_for(std::chrono::milliseconds(3500));
	std::printf("%s\n", g_failures ? "FAILED" : "PASSED");
	return g_failures != 0;
}
