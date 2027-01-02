"""Current Seed downloads refuse before any state change (#133 PR 7).

Compiles the production Project Saphi download worker out of
ap/ap_custom_track_download.cpp (everything but its HTTPS transport) with a
stub https_get that serves canned metadata and files, then drives
ap_custom_track_download_start_pinned against a temporary assets folder.

Cases, each checked against the file system afterwards:
  1. a package root outside tracks/<one folder> is refused before any request,
  2. Saphi listing a size other than the room's pin refuses before the files
     are fetched, and creates no folder,
  3. a network failure on either file, a hash mismatch, and bytes that differ
     from the pin all refuse with no folder created,
  4. an existing different track.lev is never replaced: refused, the file and
     the folder are unchanged, no .part file is left,
  5. an existing identical track.lev is kept and only the VRM is written,
  6. a clean install creates the folder only after verification, writes the
     pinned bytes and leaves no .part file,
  7. the legacy unpinned download keeps its behaviour (no size pin, replaces
     track.lev in the folder the caller prepared),
  8. links and other files are never written through or touched: a linked
     package folder or original folder refuses, a link or file at an old
     temporary name is left as it was, a linked track.lev refuses,
  9. a VRM that cannot be published leaves the verified LEV in place, says
     so, touches nothing else, and installing again adds the VRM,
 10. on POSIX a backslash is a file-name character: "tracks\\x" is a sibling
     of tracks and is refused,
 11. races with another program in the same folder: the package folder
     swapped for a link after it was opened, a file appearing at track.lev
     before publish, our LEV replaced before a failed VRM, our LEV changed
     after publish; and the fallback without O_TMPFILE, including a file
     swapped onto its fresh name before the link, and a failed fsync. None writes outside
     tracks, through a link, or over or away another program's file, none
     reports success with other bytes, and no temporary name is left,
 12. a track withdrawal prevents the first request with no registry index,
     a withdrawal during connection setup prevents sending the GET, and one
     received after the LEV prevents the VRM request.
"""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "ap/ap_custom_track_download.cpp").read_text(encoding="utf-8")
part_a = source[source.index("namespace\n{\n"):source.index("#ifdef _WIN32\nstd::wstring widen_ascii")]
start_b = source.index("// One allow-listed GET")
part_b = source[start_b:source.index("#ifdef CTR_CUSTOM_PACKAGES\n// Track Manager", start_b)]

prelude = r'''
#include "ap_custom_track_download.h"
#include "ap_seed_content_logic.h"
#include <nlohmann/json.hpp>
#include <openssl/evp.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <fcntl.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <fcntl.h>
#include <stdio.h>
#include <dlfcn.h>
#include <dirent.h>
#include <cstdarg>
// File-operation hooks for the race and failure cases (8, 9, 11): the worker
// publishes with linkat, creates folders with mkdirat and its unnamed files
// with openat(O_TMPFILE); each hook runs at its named boundary (returning
// true once it acted), then the real call.
static bool deny_vrm_link;
static bool (*before_link)(const char *name);
static bool (*before_mkdir)(const char *name);
extern "C" int linkat(int a, const char *from, int b, const char *to, int flags)
{
	static int (*real)(int, const char *, int, const char *, int) =
		(int (*)(int, const char *, int, const char *, int))dlsym(RTLD_NEXT, "linkat");
	if (before_link) { auto hook = before_link; if (hook(to) && before_link == hook) before_link = nullptr; }
	if (deny_vrm_link && !std::strcmp(to, "track.vrm")) { errno = EACCES; return -1; }
	return real(a, from, b, to, flags);
}
static bool no_tmpfile;
static int tmpfile_refused;
extern "C" int openat(int dir, const char *path, int flags, ...)
{
	static int (*real)(int, const char *, int, ...) = (int (*)(int, const char *, int, ...))dlsym(RTLD_NEXT, "openat");
	mode_t mode = 0;
	if (flags & (O_CREAT | O_TMPFILE)) { va_list ap; va_start(ap, flags); mode = (mode_t)va_arg(ap, int); va_end(ap); }
	if (no_tmpfile && (flags & O_TMPFILE) == O_TMPFILE) { tmpfile_refused++; errno = EOPNOTSUPP; return -1; }
	return real(dir, path, flags, mode);
}
// Case 11h: one forced fsync failure.
static bool fail_one_fsync;
extern "C" int fsync(int fd)
{
	static auto real = (int (*)(int))dlsym(RTLD_NEXT, "fsync");
	if (fail_one_fsync) { fail_one_fsync = false; errno = EIO; return -1; }
	return real(fd);
}
// Case 11g: swap the fallback's fresh name just before the install checks it.
static const char *before_fstatat_name;
static void (*swap_fresh)();
extern "C" int fstatat(int dir, const char *name, struct stat *st, int flags)
{
	static int (*real)(int, const char *, struct stat *, int) =
		(int (*)(int, const char *, struct stat *, int))dlsym(RTLD_NEXT, "fstatat");
	if (swap_fresh && before_fstatat_name && !std::strncmp(name, before_fstatat_name, std::strlen(before_fstatat_name)))
	{ auto hook = swap_fresh; swap_fresh = nullptr; hook(); }
	return real(dir, name, st, flags);
}
extern "C" int mkdirat(int dir, const char *name, mode_t mode)
{
	static int (*real)(int, const char *, mode_t) = (int (*)(int, const char *, mode_t))dlsym(RTLD_NEXT, "mkdirat");
	if (before_mkdir && before_mkdir(name)) before_mkdir = nullptr;
	return real(dir, name, mode);
}
#include "ap_track_consent.h"
#include "ap_track_jobs.h"
#include "ap_track_registry.h"

static std::atomic<bool> withdrawn{false};
bool ap_https_get(const char *host, const std::string &path, size_t max_bytes,
                  std::vector<unsigned char> &body, std::string &error)
{
	if (std::strcmp(host, AP_TRACK_CONSENT_HOST) || path != AP_TRACK_CONSENT_PATH)
	{
		error = "unexpected registry or consent request";
		return false;
	}
	using nlohmann::json;
	json consent = {{"format", 1}, {"authors", json::array({
		{{"saphi_author_id", 4}, {"name", "Fixture Author"},
		 {"client_listing", {{"status", "granted"}, {"scope", "all_saphi_tracks"}}}}})},
		{"tracks", json::array()}};
	if (withdrawn)
		consent["tracks"].push_back({{"track_key", "fixture-withdrawn"}, {"saphi_track_id", 101},
		                              {"client_listing", {{"status", "withdrawn"}}}});
	const std::string text = consent.dump();
	body.assign(text.begin(), text.end());
	return body.size() <= max_bytes;
}

static bool refresh_consent(bool withdraw)
{
	withdrawn = withdraw;
	if (!ap_track_consent_refresh("")) return false;
	for (int i = 0; i < 2000; i++)
	{
		int source = AP_TRACK_CONSENT_SOURCE_NONE;
		const int state = ap_track_consent_status(&source, nullptr, 0);
		if (state != AP_TRACK_CONSENT_LOADING)
			return state == AP_TRACK_CONSENT_DONE && source == AP_TRACK_CONSENT_SOURCE_LIVE;
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	return false;
}
'''

stub = r'''
// The transport is the only stub: path -> body, or a failure.
std::map<std::string, std::vector<unsigned char>> served;
std::vector<std::string> requested;
std::mutex served_mutex;
bool withdraw_after_lev = false;
bool withdraw_during_connect = false;
bool https_get_host(const std::string &, const std::string &path, size_t max_bytes,
                    std::vector<unsigned char> &body, std::string &error, HttpOutcome &,
                    const TrackDownloadPermission *permission)
{
	if (withdraw_during_connect && !refresh_consent(true))
	{
		error = "fixture consent refresh failed";
		return false;
	}
	if (!track_request_allowed(permission, error)) return false;
	std::lock_guard<std::mutex> lock(served_mutex);
	requested.push_back(path);
	auto it = served.find(path);
	if (it == served.end()) { error = "Could not reach Project Saphi: stub network failure"; return false; }
	if (it->second.size() > max_bytes) { error = "too large"; return false; }
	body = it->second;
	if (withdraw_after_lev && path == "/api/v2/tracks/101/downloads/1" && !refresh_consent(true))
	{
		error = "fixture consent refresh failed";
		return false;
	}
	return true;
}
'''

tests = r'''
static int failures, checks;
static void expect(bool ok, const std::string &what)
{
	checks++;
	if (!ok) { failures++; std::printf("FAIL: %s\n", what.c_str()); }
}
static std::string sha(const std::vector<unsigned char> &b)
{
	unsigned char d[32]; unsigned int n = 0;
	EVP_Digest(b.data(), b.size(), d, &n, EVP_sha256(), nullptr);
	static const char hex[] = "0123456789abcdef";
	std::string out;
	for (unsigned i = 0; i < n; i++) { out += hex[d[i] >> 4]; out += hex[d[i] & 15]; }
	return out;
}
static bool exists(const std::string &p) { struct stat st; return lstat(p.c_str(), &st) == 0; }
static bool is_link(const std::string &p) { struct stat st; return lstat(p.c_str(), &st) == 0 && S_ISLNK(st.st_mode); }
static int entries(const std::string &dir)
{
	int n = 0; DIR *d = opendir(dir.c_str());
	if (!d) return -1;
	for (struct dirent *e; (e = readdir(d));) if (std::strcmp(e->d_name, ".") && std::strcmp(e->d_name, "..")) n++;
	closedir(d);
	return n;
}
static std::vector<unsigned char> slurp(const std::string &p)
{
	std::ifstream f(p, std::ios::binary);
	return std::vector<unsigned char>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
static void spit(const std::string &p, const std::vector<unsigned char> &b)
{
	std::ofstream f(p, std::ios::binary); f.write((const char *)b.data(), (std::streamsize)b.size());
}
static const char *api = "https://www.projectsaphi.com/api/v2/tracks/101/downloads";
static std::vector<unsigned char> lev(3000, 0x4c), vrm(1200, 0x56);
static void serve(long long lev_listed, long long vrm_listed, bool lev_up = true, bool vrm_up = true,
                  const std::vector<unsigned char> *lev_body = nullptr)
{
	std::lock_guard<std::mutex> lock(served_mutex);
	served.clear(); requested.clear();
	nlohmann::json meta = {{"data", nlohmann::json::array({
		{{"type", "lev"}, {"version", "1.0.2"}, {"download_url", "/api/v2/tracks/101/downloads/1"}, {"file_size", lev_listed}},
		{{"type", "vrm"}, {"version", "1.0.2"}, {"download_url", "/api/v2/tracks/101/downloads/2"}, {"file_size", vrm_listed}}})}};
	const std::string text = meta.dump();
	served["/api/v2/tracks/101/downloads"] = std::vector<unsigned char>(text.begin(), text.end());
	if (lev_up) served["/api/v2/tracks/101/downloads/1"] = lev_body ? *lev_body : lev;
	if (vrm_up) served["/api/v2/tracks/101/downloads/2"] = vrm;
}
static int finish(std::string &detail)
{
	char text[512];
	int state;
	for (int i = 0; i < 2000; i++)
	{
		state = ap_custom_track_download_status(text, sizeof text);
		if (state != AP_CT_DOWNLOAD_RUNNING) { detail = text; return state; }
		std::this_thread::sleep_for(std::chrono::milliseconds(2));
	}
	detail = "timeout";
	return -1;
}
static int requests()
{
	std::lock_guard<std::mutex> lock(served_mutex);
	return (int)requested.size();
}
int main()
{
	char tmpl[] = "/tmp/ctr-seed-download-XXXXXX";
	if (!mkdtemp(tmpl)) return 2;
	const std::string assets = tmpl, tracks = assets + "/tracks", pkg = tracks + "/baby-t-park-1.0.2";
	const std::string orig = pkg + "/original", tlev = orig + "/track.lev", tvrm = orig + "/track.vrm";
	mkdir(tracks.c_str(), 0755);
	const std::string ls = sha(lev), vs = sha(vrm);
	const uint32_t lb = (uint32_t)lev.size(), vb = (uint32_t)vrm.size();
	std::string detail;

	// Consent is available even though the separate identity index has not loaded.
	serve(lb, vb);
	ap_track_consent_note_saphi(101, 4, AP_TRACK_PERMISSION_ALLOW);
	expect(ap_track_registry_status(nullptr, nullptr, 0) == AP_TRACK_REGISTRY_IDLE &&
	       refresh_consent(true), "track-specific withdrawal loaded independently of the registry");
	expect(!ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb) &&
	       requests() == 0 && !exists(pkg), "withdrawn track starts no request despite the author's and Saphi's grants");
	expect(refresh_consent(false), "load the earlier grant");
	withdraw_during_connect = true;
	expect(ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb),
	       "a connection can start with the grant present");
	expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && requests() == 0 && !exists(pkg) &&
	       detail.find("has not allowed") != std::string::npos, "withdrawal during connection setup prevents sending the GET");
	withdraw_during_connect = false;
	expect(refresh_consent(false), "restore the grant before testing a mid-install withdrawal");
	withdraw_after_lev = true;
	expect(ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb),
	       "a transfer can start with the grant present");
	expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && requests() == 2 && !exists(pkg) &&
	       detail.find("has not allowed") != std::string::npos, "withdrawal after LEV prevents VRM and leaves no files");
	withdraw_after_lev = false;
	expect(refresh_consent(false), "restore the grant for the other download cases");

	// 1. Unsafe roots.
	serve(lb, vb);
	expect(!ap_custom_track_download_start_pinned(tracks.c_str(), (tracks + "/../escape").c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb),
	       "a traversal root is refused at start");
	expect(!ap_custom_track_download_start_pinned(tracks.c_str(), (tracks + "/a/b").c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb),
	       "a nested root is refused at start");
	expect(!ap_custom_track_download_start_pinned(tracks.c_str(), tracks.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb),
	       "tracks itself is refused at start");
	expect(!ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), 0, vs.c_str(), vb),
	       "a zero size pin is refused at start");
	expect(!ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), "https://example.com/x", "1.0.2", ls.c_str(), lb, vs.c_str(), vb) ||
	       (finish(detail) == AP_CT_DOWNLOAD_FAILED && requests() == 0), "a foreign API host never sends a request");
	expect(requests() == 0 && !exists(pkg), "no request and no folder after the start refusals");

	// 2. Listed size disagrees with the pin.
	serve(lb + 1, vb);
	expect(ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb), "start");
	expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && detail.find("file size") != std::string::npos, "listed size mismatch refuses: " + detail);
	expect(requests() == 1 && !exists(pkg), "only the metadata was fetched; no folder");

	// 3. Network failures, hash and size mismatches.
	serve(lb, vb, false, true);
	ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
	expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && !exists(pkg), "LEV network failure: no folder");
	serve(lb, vb, true, false);
	ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
	expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && !exists(pkg), "VRM network failure after a good LEV: no folder");
	{
		std::vector<unsigned char> other = lev; other[10] ^= 1;
		serve(lb, vb, true, true, &other);
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && detail.find("does not match") != std::string::npos && !exists(pkg),
		       "LEV hash mismatch: no folder");
		std::vector<unsigned char> shorter(lev.begin(), lev.end() - 1);
		serve(lb, vb, true, true, &shorter);
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && !exists(pkg), "a short LEV: no folder");
		// Saphi agrees with itself but not with the room: listed and served size both differ from the pin.
		serve((long long)shorter.size(), vb, true, true, &shorter);
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", sha(shorter).c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && !exists(pkg), "listed and served size both off the pin: no folder");
	}

	// 4. An existing different track.lev is never replaced.
	mkdir(pkg.c_str(), 0755); mkdir(orig.c_str(), 0755);
	const std::vector<unsigned char> player(77, 0x01);
	spit(tlev, player);
	serve(lb, vb);
	ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
	expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && detail.find("Move it out") != std::string::npos, "different track.lev refuses: " + detail);
	expect(slurp(tlev) == player && !exists(tvrm) && !exists(orig + "/.saphi-track.lev.part") && !exists(orig + "/.saphi-track.vrm.part"),
	       "the player's file is unchanged, nothing else written");

	// 5. An existing identical track.lev is kept; only the VRM is written.
	spit(tlev, lev);
	struct stat before; stat(tlev.c_str(), &before);
	serve(lb, vb);
	ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
	expect(finish(detail) == AP_CT_DOWNLOAD_SUCCEEDED, "identical track.lev: succeeds " + detail);
	struct stat after; stat(tlev.c_str(), &after);
	expect(slurp(tlev) == lev && slurp(tvrm) == vrm && before.st_ino == after.st_ino, "LEV kept in place, VRM written");
	unlink(tlev.c_str()); unlink(tvrm.c_str()); rmdir(orig.c_str()); rmdir(pkg.c_str());

	// 6. A clean install.
	serve(lb, vb);
	ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
	expect(finish(detail) == AP_CT_DOWNLOAD_SUCCEEDED && requests() == 3, "clean install succeeds with three requests");
	expect(slurp(tlev) == lev && slurp(tvrm) == vrm && !exists(orig + "/.saphi-track.lev.part") && !exists(orig + "/.saphi-track.vrm.part"),
	       "pinned bytes in place, no .part left");
	expect(!ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb) ||
	       finish(detail) == AP_CT_DOWNLOAD_SUCCEEDED, "a second install over the same files keeps them");
	expect(slurp(tlev) == lev && slurp(tvrm) == vrm, "files unchanged by the repeat");

	// 7. The legacy download is unchanged: no pin, replaces track.lev.
	spit(tlev, player);
	serve(lb + 5, vb);  // no pin: the listed size only has to match what Saphi serves
	{
		std::vector<unsigned char> served_lev(lev.begin(), lev.end()); served_lev.resize(lb + 5, 0x4c);
		serve((long long)served_lev.size(), vb, true, true, &served_lev);
		ap_custom_track_download_start(pkg.c_str(), api, "1.0.2", sha(served_lev).c_str(), vs.c_str());
		expect(finish(detail) == AP_CT_DOWNLOAD_SUCCEEDED && slurp(tlev) == served_lev, "legacy download replaces track.lev as before");
	}
	unlink(tlev.c_str()); unlink(tvrm.c_str()); rmdir(orig.c_str()); rmdir(pkg.c_str());

	// 8. Links.
	{
		const std::string outside = assets + "/outside", victim = assets + "/victim.bin";
		mkdir(outside.c_str(), 0755);
		const std::vector<unsigned char> keep(55, 0x07);
		spit(victim, keep);
		expect(symlink(outside.c_str(), pkg.c_str()) == 0, "link the package folder outside");
		serve(lb, vb);
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && detail.find("link") != std::string::npos, "a linked package folder refuses: " + detail);
		expect(!exists(outside + "/original") && !exists(outside + "/track.lev"), "nothing written through it");
		unlink(pkg.c_str());
		mkdir(pkg.c_str(), 0755);
		expect(symlink(outside.c_str(), orig.c_str()) == 0, "link the original folder outside");
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && !exists(outside + "/track.lev") && !exists(outside + "/track.vrm"),
		       "a linked original folder refuses, nothing written through it");
		unlink(orig.c_str());
		mkdir(orig.c_str(), 0755);
		expect(symlink(victim.c_str(), (orig + "/.saphi-track.lev.part").c_str()) == 0, "plant a link at the old .part name");
		spit(orig + "/.saphi-track.vrm.part", player);
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_SUCCEEDED && slurp(victim) == keep && slurp(tlev) == lev && slurp(tvrm) == vrm &&
		       slurp(orig + "/.saphi-track.vrm.part") == player && is_link(orig + "/.saphi-track.lev.part") && entries(orig) == 4,
		       "other files and links in the folder are never touched; no temporary name is left");
		unlink((orig + "/.saphi-track.lev.part").c_str()); unlink((orig + "/.saphi-track.vrm.part").c_str());
		unlink(tlev.c_str()); unlink(tvrm.c_str());
		expect(symlink(victim.c_str(), tlev.c_str()) == 0, "link track.lev to a player file");
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && slurp(victim) == keep && !exists(tvrm), "a linked track.lev refuses");
		unlink(tlev.c_str());

		// 9. VRM publish fails: the verified LEV stays, nothing else is touched, and installing again completes it.
		spit(orig + "/other.bin", player);
		deny_vrm_link = true;
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_FAILED && slurp(tlev) == lev && !exists(tvrm) && slurp(orig + "/other.bin") == player &&
		       entries(orig) == 2 && detail.find("Install again") != std::string::npos,
		       "a failed VRM publish keeps the verified LEV and says so: " + detail);
		deny_vrm_link = false;
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		expect(finish(detail) == AP_CT_DOWNLOAD_SUCCEEDED && slurp(tlev) == lev && slurp(tvrm) == vrm, "installing again adds the VRM");
		unlink(tlev.c_str()); unlink(tvrm.c_str()); unlink((orig + "/other.bin").c_str());
		rmdir(orig.c_str()); rmdir(pkg.c_str());

		// 11. Races with another program writing the same folder.
		static std::string g_pkg, g_orig, g_outside, g_victim, g_moved;
		g_pkg = pkg; g_orig = orig; g_outside = outside; g_victim = victim; g_moved = tracks + "/moved";
		// a. The package folder is swapped for a link after it was opened.
		before_mkdir = [](const char *name) {
			if (std::strcmp(name, "original")) return false;
			rename(g_pkg.c_str(), g_moved.c_str());
			symlink(g_outside.c_str(), g_pkg.c_str());
			return true;
		};
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		finish(detail);
		expect(before_mkdir == nullptr && exists(g_moved), "the swap happened");
		expect(entries(outside) == 0, "a folder swapped for a link mid-install: nothing outside tracks");
		unlink(pkg.c_str());
		expect(std::system(("rm -rf '" + g_moved + "'").c_str()) == 0, "clean up the moved folder");
		mkdir(pkg.c_str(), 0755); mkdir(orig.c_str(), 0755);
		// c. A player file appears at track.lev just before publish.
		before_link = [](const char *name) {
			if (std::strcmp(name, "track.lev")) return false;
			std::ofstream f(g_orig + "/track.lev", std::ios::binary); f << "player";
			return true;
		};
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		{ const int st = finish(detail);
		  expect(st == AP_CT_DOWNLOAD_FAILED && before_link == nullptr &&
		         slurp(tlev) == std::vector<unsigned char>({'p','l','a','y','e','r'}) && !exists(tvrm) && entries(orig) == 1,
		         "a file that appears before publish is never replaced: " + detail); }
		unlink(tlev.c_str());
		// d. Our LEV is replaced by another program, then the VRM fails: the other file stays.
		before_link = [](const char *name) {
			if (std::strcmp(name, "track.vrm")) return false;
			unlink((g_orig + "/track.lev").c_str());
			std::ofstream f(g_orig + "/track.lev", std::ios::binary); f << "theirs";
			deny_vrm_link = true;
			return true;
		};
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		{ const int st = finish(detail);
		  expect(st == AP_CT_DOWNLOAD_FAILED && before_link == nullptr &&
		         slurp(tlev) == std::vector<unsigned char>({'t','h','e','i','r','s'}) && entries(orig) == 1,
		         "another program's file at track.lev is never removed: " + detail); }
		deny_vrm_link = false; before_link = nullptr;
		unlink(tlev.c_str());
		// e. Our published LEV is changed in place before the read-back.
		before_link = [](const char *name) {
			if (std::strcmp(name, "track.vrm")) return false;
			const int fd = open((g_orig + "/track.lev").c_str(), O_WRONLY);
			if (fd >= 0) { if (write(fd, "EVIL", 4) != 4) {} close(fd); }
			return true;
		};
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		{ const int st = finish(detail);
		  expect(st == AP_CT_DOWNLOAD_FAILED && before_link == nullptr && detail.find("changed") != std::string::npos,
		         "bytes changed after publish fail the install: " + detail); }
		before_link = nullptr;
		unlink(tlev.c_str()); unlink(tvrm.c_str());
		// f. Without O_TMPFILE the fallback uses fresh names, leaves none behind and touches nothing else.
		spit(orig + "/.saphi-" + std::to_string(getpid()) + "-0.part", player);
		no_tmpfile = true;
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		{ const int st = finish(detail);
		  expect(st == AP_CT_DOWNLOAD_SUCCEEDED && tmpfile_refused > 0 && slurp(tlev) == lev && slurp(tvrm) == vrm &&
		         slurp(orig + "/.saphi-" + std::to_string(getpid()) + "-0.part") == player && entries(orig) == 3,
		         "fallback install: fresh names, none left, a file at the first fresh name kept: " + detail); }
		unlink(tlev.c_str()); unlink(tvrm.c_str());
		// g. Fallback: another program puts its file at our fresh name before the link.
		static std::string g_fresh;
		g_fresh = orig + "/.saphi-" + std::to_string(getpid()) + "-1.part";
		before_fstatat_name = ".saphi-";
		swap_fresh = []() {
			std::ofstream f(g_fresh + ".x", std::ios::binary); f << "THEIRS"; f.close();
			rename((g_fresh + ".x").c_str(), g_fresh.c_str());
		};
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		{ const int st = finish(detail);
		  expect(st == AP_CT_DOWNLOAD_FAILED && swap_fresh == nullptr &&
		         slurp(g_fresh) == std::vector<unsigned char>({'T','H','E','I','R','S'}) && !exists(tlev),
		         "fallback: a file swapped onto the fresh name is neither published nor removed: " + detail); }
		before_fstatat_name = nullptr;
		unlink(g_fresh.c_str());
		no_tmpfile = false;
		unlink((orig + "/.saphi-" + std::to_string(getpid()) + "-0.part").c_str());
		unlink(tlev.c_str()); unlink(tvrm.c_str());
		// h. Fallback: a failed fsync removes its own fresh name and says nothing was installed.
		no_tmpfile = true; fail_one_fsync = true;
		ap_custom_track_download_start_pinned(tracks.c_str(), pkg.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb);
		{ const int st = finish(detail);
		  expect(st == AP_CT_DOWNLOAD_FAILED && !fail_one_fsync && entries(orig) == 0 && !exists(tlev) && !exists(tvrm) &&
		         detail.find("Nothing was installed") != std::string::npos,
		         "fallback: a failed fsync leaves no temporary name: " + detail); }
		no_tmpfile = false;
		rmdir(orig.c_str()); rmdir(pkg.c_str());

		// 10. A backslash sibling on POSIX.
		const std::string sibling = tracks + "\\sibling";
		expect(!ap_custom_track_download_start_pinned(tracks.c_str(), sibling.c_str(), api, "1.0.2", ls.c_str(), lb, vs.c_str(), vb) &&
		       !exists(sibling), "tracks\\sibling is refused at start");
		unlink(victim.c_str()); rmdir(outside.c_str());
	}
	rmdir(tracks.c_str()); rmdir(assets.c_str());
	std::printf("%d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
'''

with tempfile.TemporaryDirectory() as tmp:
    src, exe = Path(tmp) / "seed_download.cpp", Path(tmp) / "seed_download"
    src.write_text(prelude + part_a + stub + part_b + tests, encoding="utf-8")
    subprocess.run(["g++", "-m32", "-std=c++17", "-Wall", "-Wextra", "-Werror", "-Wno-unused-function",
                    "-I" + str(root / "ap"), "-I" + str(root / "include"),
                    "-I" + str(root / "ap/vendor/json/include"), str(src),
                    "ap/ap_track_consent.cpp", "ap/ap_track_registry.cpp",
                    "-o", str(exe), "-lcrypto", "-pthread", "-ldl"], check=True, cwd=root)
    subprocess.run([str(exe)], check=True, cwd=root)
print("PASS: Current Seed download: unsafe roots, size pins, network failures, hash mismatches, links and an existing "
      "different file all refuse with no folder or file changed; a failed VRM keeps only the verified LEV; races never "
      "write outside tracks or touch another file; O_TMPFILE fallback; legacy download unchanged")
