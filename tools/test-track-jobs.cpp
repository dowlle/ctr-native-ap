// Compiled and run by tools/test-track-jobs-exit.py, on Linux and Windows.
//
// Starts the real registry, permission and download workers, then leaves main
// while they are busy. Usage: test-track-jobs now|key|done|download [TRACKS]
//   now       leave at once
//   key       leave when a byte arrives on stdin
//   done      wait for both lists, then leave
//   download  as done, then start a download and leave on a byte from stdin
// Prints "late N" from an exit handler that runs after the workers' own one:
// 0 when no worker is busy and no new one can start.
#include "ap_custom_track_download.h"
#include "ap_track_consent.h"
#include "ap_track_registry.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>

#ifndef _WIN32
#include <netdb.h>
#include <netinet/in.h>

// Every lookup leads to the local fixture server, or nowhere.
extern "C" int __real_getaddrinfo(const char *, const char *, const addrinfo *, addrinfo **);
extern "C" int __wrap_getaddrinfo(const char *, const char *, const addrinfo *hints, addrinfo **result)
{
	if (const char *delay = std::getenv("FIXTURE_DNS_MS"))
	{
		std::fprintf(stderr, "lookup started\n");
		std::this_thread::sleep_for(std::chrono::milliseconds(std::atoi(delay)));
		return EAI_NONAME;
	}
	const char *port = std::getenv("FIXTURE_PORT");
	return port ? __real_getaddrinfo("127.0.0.1", port, hints, result) : EAI_NONAME;
}
#endif

static bool busy()
{
	return ap_track_registry_status(nullptr, nullptr, 0) == AP_TRACK_REGISTRY_LOADING ||
	       ap_track_consent_status(nullptr, nullptr, 0) == AP_TRACK_CONSENT_LOADING ||
	       ap_custom_track_download_status(nullptr, 0) == AP_CT_DOWNLOAD_RUNNING;
}

static void late()
{
	const int running = busy();
	const int restarted = ap_track_registry_refresh("") || ap_track_consent_refresh("");
	std::printf("late %d\n", running + 2 * restarted);
	std::fflush(stdout);
}

int main(int argc, char **argv)
{
	const std::string mode = argc > 1 ? argv[1] : "";
	std::atexit(late);
	if (!ap_track_registry_refresh("") || !ap_track_consent_refresh("")) return 2;
	if (mode == "done" || mode == "download")
	{
		for (int i = 0; busy() && i < 5000; i++) std::this_thread::sleep_for(std::chrono::milliseconds(2));
		std::printf("lists %d %d\n", ap_track_registry_status(nullptr, nullptr, 0),
		            ap_track_consent_status(nullptr, nullptr, 0));
	}
	if (mode == "download")
	{
		const std::string tracks = argv[2], root = tracks + "/pair", a(64, 'a'), b(64, 'b');
		if (!ap_custom_track_download_start_registry(tracks.c_str(), root.c_str(), 2, 1, 2, a.c_str(), 100, b.c_str(), 200))
			return 3;
	}
	std::fflush(stdout);
	if (mode == "key" || mode == "download") std::getchar();
	return 0;
}
