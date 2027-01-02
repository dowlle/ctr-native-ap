// Solo mode (#89): runtime jobs and the private solo server. See ap_solo.h.
//
// Child processes use SDL3's process API. Their stdout pipe is non-blocking,
// so the game thread polls it every frame; nothing here blocks a frame except
// AP_Solo_Shutdown at quit. A child is only ever ended through its own
// SDL_Process handle, never by name or PID lookup.
#include "ap_solo.h"
#include "ap_save_room.h"
#include "ap_solo_logic.hpp"
#include "ap_solo_track_visibility.hpp"
#include "ap_net.h"
#include "../include/platform/native_custom_track_visibility.h"
#include "../include/platform/native_sha256.h" // PS2: loose copies are checked by hash (every AP build)
#ifdef CTR_CUSTOM_PACKAGES
#include <platform/native_custom_package.h>
#include <platform/native_custom_track_library.h>
#include <platform/native_track_credit.h>
#include <platform/native_track_sources.h>
#include "ap_cortex_track.h"
#include "ap_track_collections.h"
#include "ap_track_registry.h"
#include "ap_content_registry.hpp"
#elif defined(CTR_EXPANDED_AP)
#include "ap_solo_expanded.h"
#include "ap_track_collections.h"
#include <platform/native_track_sources.h>
#include "ap_cortex_track.h"
#include "ap_track_registry.h"
#endif

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>
#include <map>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <sys/stat.h>
#define AP_SOLO_GETPID() ((long)_getpid())
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#define AP_SOLO_GETPID() ((long)getpid())
#endif

extern "C" {
const char *NativeAssets_GetBaseDir(void);
const char *NativeAssets_GetAssetDir(void);
void AP_LogLine(const char *msg);
int Platform_SetClipboardText(const char *text);
void AP_Net_Reconnect(const char *uri, const char *slot, const char *password);
void AP_Net_Shutdown(void);
void ap_net_set_check_journal(const char *path, const char *seed);
}

namespace fs = std::filesystem;

namespace {

#ifdef _WIN32
const char *const kInterpreter = "solo-runtime/python/python.exe";
#else
const char *const kInterpreter = "solo-runtime/python/bin/python3.12";
#endif
const char *const kScript = "solo-runtime/ctr_solo.py";
const uint64_t kGenerateLimitMs = 120000;
const uint64_t kQuickLimitMs = 60000;   // list, describe, imports
const uint64_t kReadyLimitMs = 30000;
const uint64_t kConnectLimitMs = 20000;
const size_t kDescriptorMax = 64 * 1024; // the wrapper reads no larger descriptor
const size_t kMenuMessageMax = 170;       // the menus print "%.170s" of a publication error

void Log(const std::string &line)
{
	std::string out = "[AP SOLO] " + line + "\n";
	AP_LogLine(out.c_str());
}

std::string BaseDir()
{
	const char *base = NativeAssets_GetBaseDir();
	std::string dir = base ? base : "";
	if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
		dir += '/';
	return dir;
}

std::string ClientPath(const char *rel) { return BaseDir() + rel; }
std::string SoloPath(const std::string &rel) { return BaseDir() + "solo/" + rel; }

std::string Interpreter()
{
	// Development only: a checkout without the bundled runtime.
	const char *over = SDL_getenv("CTR_SOLO_PYTHON");
	if (over && *over)
		return over;
	return ClientPath(kInterpreter);
}

// The solo folder must be a real folder in the client folder: a link could
// send rooms, saves and the check journal somewhere else.
bool SoloRootIsLink()
{
	std::error_code ec;
	std::string root = BaseDir() + "solo";
	return fs::is_symlink(fs::u8path(root), ec);
}

bool FileExists(const std::string &path)
{
	std::error_code ec;
	return fs::is_regular_file(fs::u8path(path), ec);
}

// A plain file of at most `limit` bytes, or "" (a link, a FIFO or anything
// larger is not read). On POSIX the open does not follow a link and does not
// wait for a FIFO writer, and the opened file itself is checked.
std::string ReadSmallPlainFile(const fs::path &path, size_t limit)
{
#ifdef _WIN32
	std::error_code ec;
	const fs::file_status st = fs::symlink_status(path, ec);
	if (ec || !fs::is_regular_file(st) || fs::file_size(path, ec) > limit || ec)
		return std::string();
	std::ifstream in(path, std::ios::binary);
	std::string data(limit + 1, '\0');
	in.read(&data[0], (std::streamsize)data.size());
	data.resize((size_t)in.gcount());
#else
	const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return std::string();
	struct stat st;
	std::string data;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && (size_t)st.st_size <= limit)
	{
		data.resize(limit + 1);
		ssize_t got = 0, n;
		while ((size_t)got < data.size() && (n = read(fd, &data[(size_t)got], data.size() - (size_t)got)) > 0)
			got += n;
		data.resize(got > 0 ? (size_t)got : 0);
	}
	close(fd);
#endif
	return data.size() > limit ? std::string() : data;
}

// Creates `path` (it must not exist: never through a link left there) and
// writes `text`. 1 written; 0 not created (it exists, or no access): the
// path is someone else's; -1 created by this call but the write failed.
int WriteNewFile(const fs::path &path, const std::string &text)
{
#ifdef _WIN32
	const int fd = _wopen(path.wstring().c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE);
	if (fd < 0)
		return 0;
	const bool ok = _write(fd, text.data(), (unsigned)text.size()) == (int)text.size();
	return (_close(fd) == 0) && ok ? 1 : -1;
#else
	const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
	if (fd < 0)
		return 0;
	size_t done = 0;
	while (done < text.size())
	{
		const ssize_t n = write(fd, text.data() + done, text.size() - done);
		if (n <= 0)
		{
			close(fd);
			return -1;
		}
		done += (size_t)n;
	}
	return close(fd) == 0 ? 1 : -1;
#endif
}

// Returns false when src did not fit (the copy is cut).
bool CopyText(char *dst, size_t size, const std::string &src)
{
	if (size == 0)
		return false;
	std::snprintf(dst, size, "%s", src.c_str());
	return src.size() < size;
}

// ---------------------------------------------------------------------------
// One child process with a JSON-lines stdout.

struct Child
{
	SDL_Process *proc = nullptr;
	SDL_IOStream *out = nullptr;
	SDL_IOStream *in = nullptr;
	SDL_IOStream *err = nullptr; // stderr redirected to a log file
	std::string buffer;
	uint64_t started = 0;
	bool exited = false;
	int exitCode = 0;

	bool running() const { return proc != nullptr && !exited; }

	bool start(const std::vector<std::string> &args, const std::string &logPath, bool filterTracks = false)
	{
		std::vector<const char *> argv;
		argv.push_back(nullptr); // interpreter, set below
		std::string interp = Interpreter();
		argv[0] = interp.c_str();
		static const char *const flags[] = {"-I", "-B"};
		for (const char *f : flags)
			argv.push_back(f);
		std::string script = ClientPath(kScript);
		std::string hiddenHashes;
		if (filterTracks)
		{
			for (const char *hash : kCustomTrackHiddenLevs)
			{
				if (!hiddenHashes.empty()) hiddenHashes += ',';
				hiddenHashes += hash;
			}
			argv.push_back("-c");
			argv.push_back(kSoloTrackVisibility);
		}
		argv.push_back(script.c_str());
		if (filterTracks) argv.push_back(hiddenHashes.c_str());
#ifdef CTR_EXPANDED_AP
		argv.push_back("--track-folders");
#endif
		for (const auto &a : args)
			argv.push_back(a.c_str());
		argv.push_back(nullptr);

		SDL_Environment *env = SDL_CreateEnvironment(true);
		if (env)
		{
			SDL_SetEnvironmentVariable(env, "PYTHONDONTWRITEBYTECODE", "1", true);
			SDL_SetEnvironmentVariable(env, "PYTHONUTF8", "1", true);
			SDL_SetEnvironmentVariable(env, "PYTHONIOENCODING", "utf-8", true);
			SDL_SetEnvironmentVariable(env, "SKIP_REQUIREMENTS_UPDATE", "1", true);
			SDL_UnsetEnvironmentVariable(env, "PYTHONPATH");
			SDL_UnsetEnvironmentVariable(env, "PYTHONHOME");
		}
		std::error_code ec;
		fs::create_directories(fs::u8path(SoloPath("")), ec);
		err = SDL_IOFromFile(logPath.c_str(), "wb");

		SDL_PropertiesID props = SDL_CreateProperties();
		SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, (void *)argv.data());
		if (env)
			SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, env);
		SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
		SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
		if (err)
		{
			SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
			SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_POINTER, err);
		}
		else
			SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_NUMBER, SDL_PROCESS_STDIO_NULL);
#ifdef _WIN32
		// No console window for python.exe. On POSIX, background means a
		// double fork whose exit code cannot be read, so it stays off there.
		SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
		proc = SDL_CreateProcessWithProperties(props);
		SDL_DestroyProperties(props);
		if (env)
			SDL_DestroyEnvironment(env);
		if (!proc)
		{
			Log(std::string("could not start the runtime: ") + SDL_GetError());
			if (err)
			{
				SDL_CloseIO(err);
				err = nullptr;
			}
			return false;
		}
		out = SDL_GetProcessOutput(proc);
		in = SDL_GetProcessInput(proc);
		started = SDL_GetTicks();
		exited = false;
		exitCode = 0;
		buffer.clear();
		return true;
	}

	// New complete lines since the last call. Detects exit.
	std::vector<std::string> poll()
	{
		std::vector<std::string> lines;
		if (!proc)
			return lines;
		char chunk[4096];
		for (int guard = 0; out && guard < 64; guard++)
		{
			size_t n = SDL_ReadIO(out, chunk, sizeof chunk);
			if (n == 0)
				break;
			buffer.append(chunk, n);
		}
		if (!exited)
		{
			int code = 0;
			if (SDL_WaitProcess(proc, false, &code))
			{
				exited = true;
				exitCode = code;
				for (int guard = 0; out && guard < 256; guard++)
				{
					size_t n = SDL_ReadIO(out, chunk, sizeof chunk);
					if (n == 0)
						break;
					buffer.append(chunk, n);
				}
				if (!buffer.empty() && buffer.back() != '\n')
					buffer += '\n';
			}
		}
		lines = AP_SoloTakeLines(buffer);
		return lines;
	}

	void write(const char *text)
	{
		if (in && running())
		{
			SDL_WriteIO(in, text, std::strlen(text));
			SDL_FlushIO(in);
		}
	}

	void closeInput()
	{
		if (in)
		{
			// The stdin stream belongs to the process; closing it signals EOF,
			// which the server treats as "the client is gone".
			SDL_CloseIO(in);
			in = nullptr;
		}
	}

	void kill() { if (running()) SDL_KillProcess(proc, true); }

	void release()
	{
		if (proc)
		{
			if (!exited)
			{
				SDL_KillProcess(proc, true);
				SDL_WaitProcess(proc, true, nullptr);
			}
			SDL_DestroyProcess(proc);
		}
		proc = nullptr;
		out = nullptr;
		in = nullptr;
		if (err)
			SDL_CloseIO(err);
		err = nullptr;
		buffer.clear();
		exited = false;
	}
};

// ---------------------------------------------------------------------------
// Jobs

enum JobKind { JOB_NONE, JOB_LIST, JOB_DESCRIBE, JOB_GENERATE, JOB_IMPORT_ROOM, JOB_IMPORT_YAML, JOB_TRACKS, JOB_SAVE_ROOM_YAML, JOB_PAD_PREVIEW, JOB_POOL_PREVIEW };

struct Job
{
	JobKind kind = JOB_NONE;
	Child child;
	int state = AP_SOLO_JOB_IDLE;
	std::string phase;
	std::string errorText;
	std::string errorOption;
	std::string resultRoom;
	nlohmann::json result;
	APSoloPoolRoll roll;
	uint64_t limitMs = kQuickLimitMs;
} g_job;

struct Lists
{
	std::vector<APSoloRoomInfo> rooms;
	std::vector<APSoloStartInfo> starts;
	std::string inbox;
} g_lists;

std::vector<APSoloOption> g_options;
std::vector<APSoloTrackInfo> g_tracks; // the custom-track step (decision 32)
std::map<std::string, int> g_trackStarts; // original YAML picks, before edits
std::string g_trackSource; // start whose library is shown before player review
int g_trackMinimum = 0, g_trackEligible = 0;
std::string g_optionOverridesFile, g_playersFile;

void ClearOptionOverrides()
{
	for (auto *file : {&g_optionOverridesFile, &g_playersFile})
	{
		if (file->empty()) continue;
		std::error_code ec;
		fs::remove(fs::u8path(*file), ec);
		file->clear();
	}
}

bool WriteJobSidecar(const std::string &data, const char *prefix, std::string &ownedPath)
{
	if (SoloRootIsLink()) return false;
	static unsigned serial = 0;
	for (int tries = 0; tries < 16; ++tries)
	{
		const std::string path = SoloPath(std::string(prefix) + "-" + std::to_string(AP_SOLO_GETPID()) + "-" + std::to_string(++serial) + ".json");
		const int wrote = WriteNewFile(fs::u8path(path), data);
		if (!wrote) continue; // never replace someone else's file
		ownedPath = path;
		if (wrote != 1) { ClearOptionOverrides(); return false; }
		return true;
	}
	return false;
}

bool AddJobFile(const std::string &data, const char *prefix, const char *option, std::string &ownedPath,
                std::vector<std::string> &args)
{
	if (!WriteJobSidecar(data, prefix, ownedPath)) return false;
	args.push_back(option);
	args.push_back(ownedPath);
	return true;
}

bool AddOptionOverrides(const std::vector<std::string> &sets, std::vector<std::string> &args)
{
	const std::string data = nlohmann::json(sets).dump();
	if (data.size() > 4096)
		return AddJobFile(data, "options", "--set-file", g_optionOverridesFile, args);
	for (const auto &set : sets) { args.push_back("--set"); args.push_back(set); }
	return true;
}

// The folder the client loads custom tracks from (assets/tracks/<key>/original).
std::string AssetsDir()
{
	const char *assets = NativeAssets_GetAssetDir();
	return assets ? assets : "";
}

// ---------------------------------------------------------------------------
// Session

struct Session
{
	Child child;
	int state = AP_SOLO_SESSION_NONE;
	std::string roomId;
	std::string player;
	std::string seed;
	std::string error;
	int port = 0;
	uint64_t phaseStart = 0;
	uint64_t stopStart = 0;
	int runningRetries = 0;
	uint64_t retryAt = 0;      // a respawn waiting for an old server to exit
	std::string pendingRoom;   // the next room, once this session has stopped
	std::string pendingPlayer;
	std::map<int, std::string> players;
	bool reconnecting = false; // our own AP_Net_Reconnect call
} g_session;

// Deliberately session-local: empty means an ordinary loopback room without
// a password. The player can set it before starting or resuming a room.
std::string g_sessionPassword;

void FinishJob()
{
	g_job.child.release();
	ClearOptionOverrides();
}

void JobFail(const std::string &kind, const std::string &message, const std::string &option)
{
	g_job.roll = {};
	g_job.state = AP_SOLO_JOB_FAILED;
	g_job.errorText = AP_SoloErrorText(kind, message);
	g_job.errorOption = option;
	Log("job failed (" + kind + "): " + message);
}

void AddNeedsLapsRows(std::vector<APSoloTrackInfo> &rows); // below, by its writer
std::string NeedsLapsFileName(const APSoloTrackInfo &t);

void ReadTrackCreditPins(APSoloTrackInfo &info, const nlohmann::json &descriptor)
{
	if (!descriptor.is_object() || AP_SoloJsonString(descriptor, "id") != AP_SoloRowBaseId(info.id)) return;
	const auto files = descriptor.find("files");
	if (files != descriptor.end() && files->is_array())
		for (const auto &file : *files)
		{
			const auto role = AP_SoloJsonString(file, "role");
			const auto hash = AP_SoloJsonString(file, "sha256");
			if (role == "lev") CopyText(info.creditLev, sizeof info.creditLev, hash);
			if (role == "vrm") CopyText(info.creditVrm, sizeof info.creditVrm, hash);
		}
#ifdef CTR_CUSTOM_PACKAGES
	const auto locator = descriptor.find("locator");
	if (locator != descriptor.end())
	{
		const auto name = AP_SoloJsonString(*locator, "patch_name");
		const auto sha256 = AP_SoloJsonString(*locator, "patch_sha256");
		const char *source = CustomTrackCredit_PatchSource(name.c_str(), sha256.c_str());
		if (source) CopyText(info.creditSource, sizeof info.creditSource, source);
	}
#endif
}

bool HiddenTrackDescriptor(const nlohmann::json &descriptor)
{
	const auto files = descriptor.find("files");
	if (files == descriptor.end() || !files->is_array()) return false;
	for (const auto &pin : *files)
		if (AP_SoloJsonString(pin, "role") == "lev")
			return CustomTrack_IsHiddenLev(AP_SoloJsonString(pin, "sha256").c_str());
	return false;
}

// PS2: the source a Play Solo title names when two builds share a track key
// and version, as "Big Forest - Saphi": "Saphi", "<patch> patch" (the patch file players know, from
// the track source table), "patch" or "local files". `origin` is the solo
// runtime's {"kind": "saphi"|"patch"|"local", "patch_sha256"} or a
// descriptor's locator; "" when it says nothing.
std::string BuildSourceLabel(const nlohmann::json &origin)
{
	if (!origin.is_object())
		return std::string();
	const std::string kind = AP_SoloJsonString(origin, "kind");
	if (kind == "saphi")
		return "Saphi";
	if (kind == "local")
		return "local files";
	if (kind != "patch" && kind != "xdelta")
		return std::string();
	std::string patch;
#ifdef CTR_CUSTOM_PACKAGES
	const std::string sha = AP_SoloJsonString(origin, "patch_sha256");
	const char *file = sha.empty() ? nullptr : CustomTrackCredit_PatchSource(nullptr, sha.c_str());
	if (file && std::strcmp(file, "an imported xdelta pack") != 0)
		patch = file;
#endif
	const size_t dot = patch.rfind('.');
	if (dot != std::string::npos && dot > 0)
		patch.resize(dot);
	return patch.empty() ? "patch" : patch + " patch";
}

// PS2: the source a waiting build's own package recorded (its metadata file
// beside the files a room's lookup finds), or null when unknown. A Saphi
// download without authored laps waits for laps too.
nlohmann::json StoreOrigin(const nlohmann::json &d)
{
#ifdef CTR_CUSTOM_PACKAGES
	std::string lev, vrm;
	uint64_t levBytes = 0, vrmBytes = 0;
	char levPath[4096], vrmPath[4096], uuid[37] = {};
	if (!AP_SoloDescriptorPins(d, lev, levBytes, vrm, vrmBytes) ||
	    !CustomPackage_FindPinnedFilesWithIdentity(AssetsDir().c_str(), AP_SoloJsonString(d, "revision").c_str(),
	                                               AP_SoloJsonString(d, "uuid").c_str(), lev.c_str(), (unsigned long)levBytes,
	                                               vrm.c_str(), (unsigned long)vrmBytes, levPath, sizeof levPath, vrmPath,
	                                               sizeof vrmPath, uuid))
		return nullptr;
	std::error_code ec;
	const fs::path package = fs::u8path(levPath).parent_path().parent_path();
	if (fs::exists(package / "metadata/saphi-source.json", ec) || fs::exists(package / "metadata/seed-source.json", ec))
		return {{"kind", "saphi"}};
	if (fs::exists(package / "metadata/xdelta-source.json", ec))
		return {{"kind", "patch"}};
	return nullptr;
#else
	(void)d;
	return nullptr;
#endif
}

// PS2: rows that share a descriptor id are builds of one track key and version
// with other files. Each title gets its source, so a player can tell them
// apart; two builds from the same source also get their build tag.
// `origins` holds the solo runtime's origin per row id; a waiting row is an
// import, its descriptor's locator names the patch.
void LabelBuilds(std::vector<APSoloTrackInfo> &rows, const std::map<std::string, nlohmann::json> &origins)
{
	std::map<std::string, std::vector<size_t>> groups;
	for (size_t i = 0; i < rows.size(); i++)
		groups[AP_SoloRowBaseId(rows[i].id)].push_back(i);
	for (const auto &group : groups)
	{
		if (group.second.size() < 2)
			continue;
		std::vector<std::string> labels;
		for (size_t i : group.second)
		{
			const auto found = origins.find(rows[i].id);
			nlohmann::json origin = found != origins.end() ? found->second : nlohmann::json();
			if (!origin.is_object() && rows[i].needsLaps && rows[i].file[0])
			{
				const auto d = nlohmann::json::parse(
				    ReadSmallPlainFile(fs::u8path(SoloPath("needs-laps")) / fs::u8path(rows[i].file), kDescriptorMax), nullptr, false);
				origin = d.is_object() && d.contains("locator") ? d["locator"] : StoreOrigin(d);
			}
			labels.push_back(BuildSourceLabel(origin));
		}
		for (size_t n = 0; n < group.second.size(); n++)
		{
			APSoloTrackInfo &row = rows[group.second[n]];
			std::string label = labels[n];
			if (std::count(labels.begin(), labels.end(), label) > 1 || label.empty())
			{
				// Two builds from one source: 8 hex digits of the LEV, or of
				// the VRM when they share a LEV.
				const std::string tag = row.build;
				bool sameLev = false;
				for (size_t m = 0; m < group.second.size(); m++)
					sameLev = sameLev || (m != n && std::string(rows[group.second[m]].build).substr(0, 16) == tag.substr(0, 16));
				label += std::string(label.empty() ? "" : " ") + (sameLev && tag.size() == 32 ? tag.substr(16, 8) : tag.substr(0, 8));
			}
			if (label.empty())
				continue;
			std::string title = row.title;
			const std::string suffix = " - " + label; // the menu font has no parentheses
			if (title.size() + suffix.size() >= sizeof row.title)
			{
				size_t cut = sizeof row.title - 1 - suffix.size(); // never inside a UTF-8 sequence
				while (cut > 0 && ((unsigned char)title[cut] & 0xc0) == 0x80)
					cut--;
				title.resize(cut);
			}
			CopyText(row.title, sizeof row.title, title + suffix);
		}
	}
}

// The same row in two lists (PS2): the same descriptor id and build tag, since
// a row id gains or loses "@<build>" when another build of its track appears
// or goes, and a plain row id may name other files after a reinstall.
bool SameTrackRow(const APSoloTrackInfo &a, const APSoloTrackInfo &b)
{
	if (a.build[0] && b.build[0])
		return std::strcmp(a.build, b.build) == 0 && AP_SoloRowBaseId(a.id) == AP_SoloRowBaseId(b.id);
	return std::strcmp(a.id, b.id) == 0; // an older runtime reports no build tag
}

// A new track list keeps the picks of the tracks still in it. The first list of a
// start begins as the YAML has each track.
void ParseTracks(const nlohmann::json &r)
{
	g_trackMinimum = g_trackEligible = 0;
	if (const auto chaos = r.find("custom_chaos"); chaos != r.end() && chaos->is_object())
	{
		g_trackMinimum = std::max(0, AP_SoloJsonInt(*chaos, "minimum", 0));
		g_trackEligible = std::max(0, AP_SoloJsonInt(*chaos, "available", 0));
	}
	std::map<std::string, nlohmann::json> origins; // PS2: row id -> recorded source
	std::vector<APSoloTrackInfo> next;
	if (r.contains("tracks") && r["tracks"].is_array())
		for (const auto &t : r["tracks"])
		{
			if (!t.is_object())
				continue;
			APSoloTrackInfo info;
			std::memset(&info, 0, sizeof info);
			if (!CopyText(info.id, sizeof info.id, AP_SoloJsonString(t, "id")) || info.id[0] == '\0')
				continue;
			CopyText(info.title, sizeof info.title, AP_SoloJsonString(t, "display_name"));
			CopyText(info.revision, sizeof info.revision, AP_SoloJsonString(t, "revision"));
			CopyText(info.author, sizeof info.author, AP_SoloJsonString(t, "author"));
			const std::string build = AP_SoloJsonString(t, "build");
			if (build.size() == 32)
				CopyText(info.build, sizeof info.build, build);
			if (t.contains("origin"))
				origins[info.id] = t["origin"];
			if (AP_SoloJsonString(t, "source") == "file")
			{
				// PS2: the build's file is the plain name when that holds its
				// pins, else its build name.
				const std::string plain = NeedsLapsFileName(info);
				const auto read = [](const std::string &name) {
					return name.empty() ? nlohmann::json() : nlohmann::json::parse(
					    ReadSmallPlainFile(fs::u8path(SoloPath("tracks")) / fs::u8path(name), kDescriptorMax), nullptr, false);
				};
				nlohmann::json d = read(plain);
				std::string name = plain;
				if (info.build[0] && (!d.is_object() || AP_SoloBuildTag(d.value("files", nlohmann::json())) != info.build))
				{
					const std::string revision = AP_SoloJsonString(t, "revision");
					name = AP_SoloBuildDescriptorFileName(AP_SoloJsonString(t, "content_id"), revision, info.build);
					d = read(name);
				}
				if (d.is_object())
				{
					CopyText(info.file, sizeof info.file, name);
					ReadTrackCreditPins(info, d);
				}
			}
			CopyText(info.modes, sizeof info.modes, AP_SoloTrackModes(t.value("modes", nlohmann::json())));
			CopyText(info.modeReason, sizeof info.modeReason, AP_SoloJsonString(t, "mode_reason"));
			info.timeTrial = t.value("time_trial", false) ? 1 : 0;
			info.pick = AP_SoloTrackStart(t);
			g_trackStarts[info.id] = info.pick;
			for (const auto &old : g_tracks)
				if (SameTrackRow(old, info))
					info.pick = old.pick;
			// A rescan may have invalidated an earlier pick for this preset.
			if (g_trackMinimum > 0 && t.contains("seed_usable") && t["seed_usable"] == false)
			{
				info.modes[0] = '\0';
				info.pick = g_trackStarts[info.id] = AP_SOLO_TRACK_OFF;
			}
			next.push_back(info);
		}
	AddNeedsLapsRows(next);
	LabelBuilds(next, origins);
	for (APSoloTrackInfo &info : next)
		for (const auto &old : g_tracks)
			if (info.needsLaps && old.needsLaps && SameTrackRow(old, info))
				info.laps = old.laps;
	g_tracks = next;
}

static int ReadRoomPlayers(const nlohmann::json &slots, APSoloPlayer *players)
{
	if (!slots.is_array() || slots.empty() || slots.size() > AP_SOLO_MAX_PLAYERS) return 0;
	int count = 0;
	for (const auto &slot : slots)
	{
		auto &player = players[count];
		if (!slot.is_object() || !CopyText(player.name, sizeof player.name, AP_SoloJsonString(slot, "name")) || !player.name[0]) return 0;
		player.id = AP_SoloJsonInt(slot, "slot_id", 0);
		if (player.id <= 0) return 0;
		for (int i = 0; i < count; i++)
			if (player.id == players[i].id || !std::strcmp(player.name, players[i].name)) return 0;
		player.checksTotal = AP_SoloJsonInt(slot, "locations_total", 0);
		player.checksDone = AP_SoloJsonInt(slot, "checks_done", -1);
		player.goal = slot.contains("goal") && slot["goal"] == true;
		count++;
	}
	return count;
}

void ParseList(const nlohmann::json &r)
{
	g_lists = Lists();
	g_lists.inbox = AP_SoloJsonString(r, "inbox_path");
	if (r.contains("rooms") && r["rooms"].is_array())
		for (const auto &room : r["rooms"])
		{
			if (!room.is_object())
				continue;
			APSoloRoomInfo info;
			std::memset(&info, 0, sizeof info);
			const std::string id = AP_SoloJsonString(room, "room_id");
			if (!AP_SoloRoomIdValid(id))
				continue;
			CopyText(info.roomId, sizeof info.roomId, id);
			CopyText(info.seedName, sizeof info.seedName, AP_SoloJsonString(room, "seed_name"));
			CopyText(info.slot, sizeof info.slot, AP_SoloJsonString(room, "slot"));
			std::string origin = AP_SoloJsonString(room, "origin");
			std::string preset = AP_SoloJsonString(room, "preset");
			CopyText(info.source, sizeof info.source,
			         origin == "imported" ? std::string("Imported room") : (!preset.empty() ? preset : std::string("YAML")));
			CopyText(info.created, sizeof info.created, AP_SoloJsonString(room, "created").substr(0, 10));
			info.checksDone = room.contains("checks_done") && room["checks_done"].is_number_integer()
			                      ? room["checks_done"].get<int>() : -1;
			info.checksTotal = AP_SoloJsonInt(room, "locations_total", 0);
			info.done = room.contains("done") && room["done"] == true;
			if (room.contains("slots"))
			{
				info.playerCount = ReadRoomPlayers(room["slots"], info.players);
				if (!info.playerCount) continue;
			}
			const std::string rv = AP_SoloJsonString(room, "room_world_version");
			const std::string wv = AP_SoloJsonString(room, "world_version");
			CopyText(info.worldVersion, sizeof info.worldVersion, rv.empty() ? wv : rv);
			info.versionMatches = rv.empty() || rv == wv;
			CopyText(info.regenerationProblem, sizeof info.regenerationProblem,
			         room.contains("regeneration_problem") ? AP_SoloJsonString(room, "regeneration_problem")
			                                               : std::string("Update the solo runtime to reuse settings."));
			g_lists.rooms.push_back(info);
		}
	auto addStarts = [](const nlohmann::json &arr, bool preset) {
		if (!arr.is_array())
			return;
		for (const auto &e : arr)
		{
			if (!e.is_object())
				continue;
			APSoloStartInfo s;
			std::memset(&s, 0, sizeof s);
			s.isPreset = preset ? 1 : 0;
			std::string label = preset ? AP_SoloJsonString(e, "label")
			                           : AP_SoloJsonString(e, "file") + (e.contains("name") ? " (" + AP_SoloJsonString(e, "name") + ")" : "");
			if (!preset && AP_SoloJsonString(e, "source") == "inbox")
				label = "Inbox: " + label;
			CopyText(s.label, sizeof s.label, label);
			CopyText(s.error, sizeof s.error, AP_SoloJsonString(e, "error"));
			if (!CopyText(s.path, sizeof s.path, AP_SoloJsonString(e, "path")))
				CopyText(s.error, sizeof s.error, "The path of this file is too long.");
			CopyText(s.presetId, sizeof s.presetId, AP_SoloJsonString(e, "id"));
			if (preset)
			{
				CopyText(s.summary, sizeof s.summary, AP_SoloJsonString(e, "summary"));
				CopyText(s.category, sizeof s.category, AP_SoloJsonString(e, "category"));
				CopyText(s.length, sizeof s.length, AP_SoloJsonString(e, "length"));
				CopyText(s.difficulty, sizeof s.difficulty, AP_SoloJsonString(e, "difficulty"));
				CopyText(s.detail, sizeof s.detail, AP_SoloJsonString(e, "detail"));
				CopyText(s.requirements, sizeof s.requirements, AP_SoloJsonString(e, "requirements"));
			}
			CopyText(s.name, sizeof s.name, AP_SoloJsonString(e, "name"));
			g_lists.starts.push_back(s);
		}
	};
	addStarts(r.value("presets", nlohmann::json()), true);
	addStarts(r.value("yamls", nlohmann::json()), false);
	addStarts(r.value("inbox", nlohmann::json()), false);
}

// Store verification runs separately from the SDL child job. Cancellation
// discards its result without joining a worker on the frame thread.
bool TrackPublicationBusy();
bool StorePublicationBusy();
bool TickTrackPublication();
bool StartTrackPublication(const std::vector<std::string> &args, JobKind kind = JOB_TRACKS);
void CancelTrackPublication();
void FinishTrackPublication();

bool JobStart(JobKind kind, const std::vector<std::string> &args, uint64_t limitMs)
{
	if (g_job.state == AP_SOLO_JOB_RUNNING || TrackPublicationBusy() || !AP_Solo_RuntimePresent())
		return false;
	g_job.roll = {};
	if (SoloRootIsLink())
	{
		g_job.kind = kind;
		g_job.state = AP_SOLO_JOB_RUNNING;
		JobFail("link", "The solo folder is a link. Make it a normal folder inside the client folder.", "");
		return true;
	}
	g_job.child.release();
	g_job.kind = kind;
	g_job.state = AP_SOLO_JOB_RUNNING;
	g_job.phase = "Starting runtime";
	g_job.errorText.clear();
	g_job.errorOption.clear();
	g_job.resultRoom.clear();
	g_job.result = nlohmann::json();
	// Item counts run the room planner, just like generation.
	g_job.limitMs = kind == JOB_POOL_PREVIEW ? kGenerateLimitMs : limitMs;
	const bool filterTracks = kind == JOB_TRACKS || kind == JOB_GENERATE || kind == JOB_SAVE_ROOM_YAML ||
	                          kind == JOB_PAD_PREVIEW || kind == JOB_POOL_PREVIEW;
	if (!g_job.child.start(args, SoloPath("runtime.log"), filterTracks))
	{
		JobFail("start", "", "");
		return true; // started and failed: the menu shows the error
	}
	return true;
}

void TickJob()
{
	if (TickTrackPublication())
		return;
	if (g_job.state != AP_SOLO_JOB_RUNNING)
		return;
	for (const std::string &line : g_job.child.poll())
	{
		APSoloEvent ev = AP_SoloParseLine(line);
		if (ev.kind == AP_SOLO_EV_PROGRESS)
			g_job.phase = ev.phase;
		else if (ev.kind == AP_SOLO_EV_RESULT)
			g_job.result = ev.body;
		else if (ev.kind == AP_SOLO_EV_ERROR)
		{
			// The wrapper exits right after an error line; end and reap it now
			// so no child outlives a refused job.
			JobFail(ev.errorKind, ev.message, ev.option);
			FinishJob();
			return;
		}
	}
	if (AP_SoloJobTimedOut(SDL_GetTicks() - g_job.child.started, g_job.limitMs))
	{
		JobFail(g_job.kind == JOB_GENERATE || g_job.kind == JOB_POOL_PREVIEW ? "timeout" : "internal", "the runtime did not answer in time", "");
		FinishJob();
		return;
	}
	if (g_job.child.exited)
	{
		if (g_job.result.is_object())
		{
			g_job.state = AP_SOLO_JOB_DONE;
			if (g_job.kind == JOB_LIST)
				ParseList(g_job.result);
			else if (g_job.kind == JOB_DESCRIBE)
				g_options = AP_SoloBuildOptions(g_job.result);
			else if (g_job.kind == JOB_TRACKS)
				ParseTracks(g_job.result);
			else if (g_job.kind == JOB_GENERATE || g_job.kind == JOB_IMPORT_ROOM)
				g_job.resultRoom = AP_SoloJsonString(g_job.result, "room_id");
		}
		else
			JobFail("internal", "the runtime exited without an answer", "");
		FinishJob();
	}
}

// ---------------------------------------------------------------------------
// Session lifecycle

#ifdef _WIN32
const bool kWindowsClient = true;
#else
const bool kWindowsClient = false;
#endif

void SessionFail(const std::string &message)
{
	g_session.error = message;
	Log("session failed: " + message);
	// The journal stays on this room: checks earned while the server is gone
	// are recorded and sent when the seed is resumed. Any other connection
	// clears it (AP_Solo_BeforeReconnect).
	AP_Net_Shutdown();
	if (g_session.child.running())
	{
		g_session.child.write("/save\n/exit\n");
		g_session.stopStart = SDL_GetTicks();
		g_session.state = AP_SOLO_SESSION_STOPPING;
		g_session.error = message;
		return;
	}
	g_session.child.release();
	g_session.state = AP_SOLO_SESSION_FAILED;
}

bool SessionSpawn()
{
	std::vector<std::string> args = {"serve", "--room", g_session.roomId, "--game-pid",
	                                 std::to_string(AP_SOLO_GETPID())};
	if (!g_session.player.empty())
		args.push_back("--player=" + g_session.player);
	if (!g_sessionPassword.empty())
	{
		args.push_back("--password=" + g_sessionPassword);
	}
	g_session.child.release();
	if (!g_session.child.start(args, SoloPath("rooms/" + g_session.roomId + "/runtime.log")))
		return false;
	g_session.state = AP_SOLO_SESSION_STARTING;
	g_session.phaseStart = SDL_GetTicks();
	return true;
}

void TickSession()
{
	Session &s = g_session;
	if (s.state == AP_SOLO_SESSION_NONE || s.state == AP_SOLO_SESSION_FAILED)
		return;
	if (s.retryAt != 0)
	{
		if (SDL_GetTicks() < s.retryAt)
			return;
		s.retryAt = 0;
		if (!SessionSpawn())
		{
			s.error = AP_SoloErrorText("start", "");
			s.state = AP_SOLO_SESSION_FAILED;
		}
		return;
	}
	std::vector<std::string> lines = s.child.poll();
	for (const std::string &line : lines)
	{
		APSoloEvent ev = AP_SoloParseLine(line);
		if (ev.kind == AP_SOLO_EV_READY && s.state == AP_SOLO_SESSION_STARTING)
		{
			if (ev.roomId != s.roomId || (!s.player.empty() && ev.slot != s.player))
			{
				SessionFail("The solo runtime opened a different room or player.");
				return;
			}
			if (!AP_SoloReadyPortAllowed(ev.port, ev.portSource, kWindowsClient))
			{
				SessionFail("The solo runtime chose a port outside its range.");
				return;
			}
			s.seed = ev.seedName;
			s.port = ev.port;
			char uri[64];
			std::snprintf(uri, sizeof uri, "ws://127.0.0.1:%d", ev.port);
			const int players = AP_SoloJsonInt(ev.body, "player_count", 1);
			const int slot = AP_SoloJsonInt(ev.body, "slot_id", 1);
			if (players > 1)
			{
				APSoloPlayer roster[AP_SOLO_MAX_PLAYERS]{};
				const auto entries = ev.body.find("slots");
				if (entries == ev.body.end() || ReadRoomPlayers(*entries, roster) != players)
				{
					SessionFail("The solo runtime returned an incomplete player list.");
					return;
				}
				for (int i = 0; i < players; i++) s.players.emplace(roster[i].id, roster[i].name);
				auto found = s.players.find(slot);
				if (found == s.players.end() || found->second != ev.slot)
				{
					SessionFail("The solo runtime returned a different player number.");
					return;
				}
			}
			if (players < 1 || players > 4 || slot < 1 || (players > 1 && !ev.body.contains("slot_id")))
			{
				SessionFail("The solo runtime returned invalid player information.");
				return;
			}
			const std::string file = "checks-" + std::to_string(slot) + ".journal";
			const std::string journal = SoloPath("rooms/" + s.roomId + "/" + file);
			if (players == 1)
			{
				// Only a single-player room can identify the legacy journal owner.
				// The helper holds this room's session lock before reporting ready.
				const auto legacy = SoloPath("rooms/" + s.roomId + "/checks.journal");
				std::error_code ec;
				if (std::filesystem::exists(legacy, ec) && !ec)
				{
					if (std::filesystem::exists(journal, ec))
					{
						SessionFail("Both old and new check journals exist. Keep both for recovery.");
						return;
					}
					if (!ec)
						std::filesystem::rename(legacy, journal, ec);
				}
				if (ec)
				{
					SessionFail("Could not migrate the saved checks for this player.");
					return;
				}
			}
			// The journal's seed is also the seed ap_net expects in RoomInfo
			// before it sends the slot and password.
			ap_net_set_check_journal(journal.c_str(), s.seed.c_str());
			s.reconnecting = true;
			AP_Net_Reconnect(uri, ev.slot.c_str(), ev.password.c_str());
			s.reconnecting = false;
			s.state = AP_SOLO_SESSION_CONNECTING;
			s.phaseStart = SDL_GetTicks();
			Log("server ready on port " + std::to_string(ev.port) + " for room " + s.roomId);
		}
		else if (ev.kind == AP_SOLO_EV_ERROR && s.state == AP_SOLO_SESSION_STARTING)
		{
			// "running": a server from a moment ago (the game restarted
			// quickly) still holds the lock; its watchdog ends it within a
			// second. Try again a few times.
			if (ev.errorKind == "running" && s.runningRetries < 3)
			{
				s.runningRetries++;
				s.child.release();
				s.retryAt = SDL_GetTicks() + 1200;
				return;
			}
			s.child.release();
			s.error = AP_SoloErrorText(ev.errorKind, ev.message);
			s.state = AP_SOLO_SESSION_FAILED;
			Log("serve refused (" + ev.errorKind + "): " + ev.message);
			return;
		}
		else if (ev.kind == AP_SOLO_EV_STOPPED)
			Log("server stopped (" + AP_SoloJsonString(ev.body, "reason") + ")");
	}

	const uint64_t now = SDL_GetTicks();
	if (s.state == AP_SOLO_SESSION_STOPPING)
	{
		APSoloStopStep step = AP_SoloStopStep(s.child.exited || !s.child.proc, now - s.stopStart);
		if (step == AP_SOLO_STOP_KILL)
		{
			Log("server ignored /exit; ending it");
			s.child.kill();
			s.child.release();
		}
		if (step != AP_SOLO_STOP_WAIT)
		{
			s.child.release();
			s.state = s.error.empty() ? AP_SOLO_SESSION_NONE : AP_SOLO_SESSION_FAILED;
		}
		return;
	}
	if (s.child.exited)
	{
		SessionFail("The solo server stopped. Resume the seed to start it again.");
		return;
	}
	if (s.state == AP_SOLO_SESSION_STARTING && now - s.phaseStart > kReadyLimitMs)
	{
		// Still running and it reported no error, so this is no sign of damage.
		SessionFail(AP_SoloErrorText("slow", ""));
		return;
	}
	if (s.state == AP_SOLO_SESSION_CONNECTING || s.state == AP_SOLO_SESSION_LIVE)
	{
		char seed[128] = {0};
		ap_net_seed_name(seed, sizeof seed);
		APSoloIdentity id = AP_SoloIdentity(seed, s.seed);
		if (id == AP_SOLO_ID_FOREIGN)
		{
			SessionFail("Another program is using port " + std::to_string(s.port) + ".");
			return;
		}
		if (s.state == AP_SOLO_SESSION_CONNECTING)
		{
			if (id == AP_SOLO_ID_MATCH && ap_net_is_connected())
			{
				s.state = AP_SOLO_SESSION_LIVE;
				Log("connected to the solo room " + s.roomId);
			}
			else if (ap_net_status() == AP_NET_STATUS_ERROR)
			{
				// The room was refused at slot-connect (for example a slot_data
				// schema this client cannot admit). Show the client's reason.
				const char *why = ap_net_last_error();
				SessionFail(std::string("The client refused this room") + (why && *why ? ": " + std::string(why) : "."));
			}
			else if (now - s.phaseStart > kConnectLimitMs)
				SessionFail("Could not connect to the solo server.");
		}
	}
}

} // namespace

// ---------------------------------------------------------------------------
// C API

extern "C" int AP_Solo_RuntimePresent(void)
{
	return FileExists(Interpreter()) && FileExists(ClientPath(kScript)) ? 1 : 0;
}

// The first missing file as a sentence for the menu, or NULL when all are there.
// Only listing works without ctr.apworld, so this gates opening Play Solo.
extern "C" const char *AP_Solo_RuntimeProblem(void)
{
	static std::string text, logged;
	std::error_code ec;
	const bool folder = fs::is_directory(fs::u8path(ClientPath("solo-runtime")), ec);
	text = AP_SoloRuntimeProblemText(folder, FileExists(Interpreter()), FileExists(ClientPath(kScript)),
	                                 FileExists(ClientPath("ctr.apworld")));
	if (!text.empty() && text != logged)
		Log("runtime check: " + text + " (looked in " + BaseDir() + ")");
	logged = text;
	return text.empty() ? nullptr : text.c_str();
}

extern "C" int AP_Solo_ListStart(void)
{
	if (g_job.state == AP_SOLO_JOB_RUNNING && g_job.kind == JOB_LIST) return 1;
	return JobStart(JOB_LIST, {"list"}, kQuickLimitMs) ? 1 : 0;
}

extern "C" int AP_Solo_DescribeStart(const char *yamlPath)
{
	std::vector<std::string> args = {"describe"};
	if (yamlPath && *yamlPath)
	{
		args.push_back("--yaml");
		args.push_back(yamlPath);
	}
	return JobStart(JOB_DESCRIBE, args, kQuickLimitMs) ? 1 : 0;
}

extern "C" int AP_Solo_ImportRoomStart(const char *path)
{
	if (!path || !*path)
		return 0;
	return JobStart(JOB_IMPORT_ROOM, {"import-room", path}, kQuickLimitMs) ? 1 : 0;
}

extern "C" int AP_Solo_ImportYamlStart(const char *path)
{
	if (!path || !*path)
		return 0;
	return JobStart(JOB_IMPORT_YAML, {"import-yaml", path}, kQuickLimitMs) ? 1 : 0;
}

extern "C" int AP_Solo_TracksStart(const char *yamlPath)
{
	std::vector<std::string> args = {"tracks", "--assets", AssetsDir()};
	if (yamlPath && *yamlPath)
	{
		args.push_back("--yaml");
		args.push_back(yamlPath);
	}
	if (!StartTrackPublication(args)) return 0;
	g_trackSource = yamlPath ? yamlPath : "";
	return 1;
}

extern "C" const char *AP_Solo_JobResultYaml(void)
{
	static std::string path;
	path = AP_SoloJsonString(g_job.result, "yaml_path");
	return path.c_str();
}

static int StartSetupJob(JobKind kind, std::vector<std::string> args, int useOptions, bool preset,
                         const nlohmann::json &players = nullptr)
{
	const bool shareTracks = players.is_array();
	const auto options = useOptions ? AP_SoloSetArgs(g_options) : std::vector<std::string>();
	APSoloPoolRoll next;
	// Match the players and options themselves, ignoring temporary sidecar filenames.
	if (preset && (kind == JOB_POOL_PREVIEW || (kind == JOB_GENERATE && g_job.roll.approved())))
	{
		next.players = shareTracks ? (int)players.size() : 1;
		next.setup = {{"players", shareTracks ? players : nlohmann::json(std::vector<std::string>(args.begin() + 1, args.end()))},
		              {"options", options}};
	}
	if (useOptions)
	{
		if (!AddOptionOverrides(options, args))
		{
			JobFail("option", "Could not save the selected options. Check free space and folder permissions.", "");
			return 1;
		}
	}
	// Picked custom tracks go with a preset's options and with an imported or
	// inbox YAML alike (round 2 decision 5); the picks are cleared whenever a
	// new start is chosen.
	std::vector<std::pair<std::string, int>> picks;
	bool tracksChanged = false;
	for (const APSoloTrackInfo &t : g_tracks)
		if (!t.needsLaps) // off rows still tell a YAML's track page to remove them
		{
			picks.emplace_back(t.id, t.pick);
			tracksChanged = tracksChanged || t.pick != g_trackStarts[t.id];
		}
	// Export includes known Relic pins even when the imported picks are unchanged.
	if (tracksChanged || shareTracks || kind == JOB_SAVE_ROOM_YAML)
		for (const std::string &arg : AP_SoloTrackArgs(picks))
			if (tracksChanged || shareTracks || arg != "--tracks-page")
				args.push_back(arg);
	if (next.players)
	{
		next.setup["tracks"] = picks;
		if (kind == JOB_POOL_PREVIEW)
		{
			static std::mt19937_64 draws((uint64_t)std::chrono::high_resolution_clock::now().time_since_epoch().count());
			next.seed = std::to_string(std::uniform_int_distribution<uint64_t>(1, 9000000000000000000ULL)(draws));
		}
		else if (g_job.roll.setup == next.setup)
			next.seed = g_job.roll.seed;
		if (!next.seed.empty()) args.insert(args.end(), {"--seed", next.seed});
	}
	g_job.roll = {};
	const bool started = JobStart(kind, args, kind == JOB_GENERATE ? kGenerateLimitMs : kQuickLimitMs);
	if (started && kind == JOB_POOL_PREVIEW && g_job.state != AP_SOLO_JOB_FAILED)
		g_job.roll = std::move(next);
	if (!started) ClearOptionOverrides();
	return started ? 1 : 0;
}

static int StartSoloSetupJob(JobKind kind, const char *command, const char *yamlPath, const char *slotName,
                             const char *presetId, int useOptions)
{
	if (!yamlPath || !*yamlPath || g_job.state == AP_SOLO_JOB_RUNNING || TrackPublicationBusy() ||
	    StorePublicationBusy())
		return 0;
	std::vector<std::string> args = {command, "--yaml", yamlPath, "--assets", AssetsDir()};
	if (slotName && *slotName)
	{
		// argparse otherwise treats a leading dash in a slot name as an option.
		args.push_back(std::string("--name=") + slotName);
	}
	if (presetId && *presetId)
	{
		args.push_back("--preset");
		args.push_back(presetId);
		// A YAML this client builds from a preset says which versions made it.
		args.push_back("--stamp-requires");
	}
	return StartSetupJob(kind, std::move(args), useOptions, presetId && *presetId);
}

extern "C" int AP_Solo_RegenerateStart(const char *roomId)
{
	// Bypass StartSetupJob so unfinished option edits and track picks cannot leak into this roll.
	if (!roomId || !AP_SoloRoomIdValid(roomId) || StorePublicationBusy()) return 0;
	return JobStart(JOB_GENERATE, {"regenerate", "--room", roomId, "--assets", AssetsDir()}, kGenerateLimitMs) ? 1 : 0;
}

extern "C" int AP_Solo_GenerateStart(const char *yamlPath, const char *slotName, const char *presetId, int useOptions)
{
	return StartSoloSetupJob(JOB_GENERATE, "generate", yamlPath, slotName, presetId, useOptions);
}

extern "C" int AP_Solo_SaveRoomYamlStart(const char *yamlPath, const char *slotName, const char *presetId, int useOptions)
{
	return StartSoloSetupJob(JOB_SAVE_ROOM_YAML, "export-room-yaml", yamlPath, slotName, presetId, useOptions);
}

extern "C" int AP_Solo_ExportReadyYamlStart(void)
{
#if defined(CTR_CUSTOM_PACKAGES) || defined(CTR_EXPANDED_AP)
	const auto targets = nlohmann::json(AP_CORTEX_RELIC_TARGETS.time);
	return StartTrackPublication({"export-ready-yaml", targets.dump(), "--assets", AssetsDir()},
	                             JOB_SAVE_ROOM_YAML) ? 1 : 0;
#else
	return 0;
#endif
}

#if defined(CTR_CUSTOM_PACKAGES) || defined(CTR_EXPANDED_AP)
#include "ap_track_collections.hpp"
#endif

extern "C" void AP_Solo_ExportReadyYamlResult(char *out, size_t size)
{
	std::snprintf(out, size, "Exported %d tracks, %d omitted. Saved to: %s",
	              g_job.result.value("exported", 0), g_job.result.value("omitted", 0), AP_Solo_JobResultYaml());
}

static int StartPlayersJob(JobKind kind, const char *command, const char *const *yamls, const char *const *names, int count, int useOptions)
{
	if (g_job.state == AP_SOLO_JOB_RUNNING || TrackPublicationBusy() || StorePublicationBusy()) return 0;
	if (!yamls || !names || count < 2 || count > AP_SOLO_MAX_PLAYERS) return 0;
	auto players = nlohmann::json::array();
	std::set<std::string> used;
	for (int i = 0; i < count; ++i)
	{
		if (!names[i] || !*names[i] || !yamls[i] || !*yamls[i] || !used.insert(names[i]).second)
		{
			JobFail("player", "Enter a different name and choose a YAML for every player.", "");
			return 1;
		}
		std::error_code ec;
		const auto path = fs::absolute(fs::u8path(yamls[i]), ec);
		if (ec) { JobFail("yaml", "Could not open the selected YAML.", ""); return 1; }
		// Players can switch sources after editing the library. A replacement
		// track page belongs only to players using that same preset or YAML.
		const bool usePicks = g_trackSource.empty() ? !std::strcmp(yamls[i], yamls[0]) : g_trackSource == yamls[i];
		players.push_back({{"name", names[i]}, {"yaml", path.u8string()}, {"use_track_picks", usePicks}});
	}
	std::vector<std::string> args = {command, "--assets", AssetsDir()};
	if (!AddJobFile(players.dump(), "players", "--players-file", g_playersFile, args))
	{
		JobFail("player", "Could not save the player settings. Check free space and folder permissions.", "");
		return 1;
	}
	// A shared custom roster requires every player to have selected a preset.
	const bool preset = useOptions && std::any_of(g_options.begin(), g_options.end(), [](const APSoloOption &row) {
		return (row.name == "custom_racers" || row.name == "skin_unlocks") &&
		       !row.roster.empty() && !AP_SoloSetEntries(row).empty();
	});
	return StartSetupJob(kind, std::move(args), useOptions, preset, players);
}

extern "C" int AP_Solo_PlayersStart(int saveYaml, const char *const *yamls, const char *const *names, int count, int useOptions)
{
	return StartPlayersJob(saveYaml ? JOB_SAVE_ROOM_YAML : JOB_GENERATE, saveYaml ? "export-room-yaml" : "generate",
	                       yamls, names, count, useOptions);
}

extern "C" int AP_Solo_PadPreviewStart(const char *const *yamls, const char *const *names, int count, const char *preset, int useOptions)
{
	if (!yamls || !names) return 0;
	if (count == 1)
		return StartSoloSetupJob(JOB_PAD_PREVIEW, "preview-pads", yamls[0], names[0], preset, useOptions);
	return StartPlayersJob(JOB_PAD_PREVIEW, "preview-pads", yamls, names, count, useOptions);
}

extern "C" int AP_Solo_PoolPreviewStart(const char *const *yamls, const char *const *names, int count, const char *preset, int useOptions)
{
	if (!yamls || !names) return 0;
	if (count == 1)
		return StartSoloSetupJob(JOB_POOL_PREVIEW, "preview-pool", yamls[0], names[0], preset, useOptions);
	return StartPlayersJob(JOB_POOL_PREVIEW, "preview-pool", yamls, names, count, useOptions);
}

extern "C" void AP_Solo_PoolPreviewResult(int player, int count, char *out, size_t size)
{
	const bool ready = g_job.kind == JOB_POOL_PREVIEW && g_job.state == AP_SOLO_JOB_DONE;
	const std::string text = ready ? AP_SoloPoolSummary(g_job.result, player, count) : std::string();
	std::snprintf(out, size, "%s", text.empty() ? "Item counts unavailable." : text.c_str());
}

extern "C" int AP_Solo_PoolShortfall(int player, int count)
{
	if (g_job.kind != JOB_POOL_PREVIEW || g_job.state != AP_SOLO_JOB_DONE) return -1;
	int missing = -1;
	AP_SoloPoolSummary(g_job.result, player, count, &missing);
	if (missing == 0 && count == g_job.roll.players && player == g_job.roll.reviewed)
		++g_job.roll.reviewed;
	else
		g_job.roll = {};
	return missing;
}

extern "C" void AP_Solo_PadPreviewResult(int player, int count, char *out, size_t size)
{
	std::snprintf(out, size, "Pad preview unavailable.");
	if (g_job.kind != JOB_PAD_PREVIEW || g_job.state != AP_SOLO_JOB_DONE || player < 0 || player >= count) return;
	const auto players = g_job.result.find("players");
	if (players == g_job.result.end() || !players->is_array() || players->size() != (size_t)count) return;
	const auto &p = (*players)[player];
	if (!p.is_object()) return;
	if (p.contains("ok") && p["ok"] == false)
	{
		const auto message = AP_SoloJsonString(p, "error");
		if (!message.empty()) std::snprintf(out, size, "%s", message.c_str());
		return;
	}
	if (!p.contains("ok") || p["ok"] != true || !p.contains("weighted") || !p["weighted"].is_boolean() ||
	    !p.contains("allocated") || !p.contains("requested") || !p.contains("guaranteed_tracks") ||
	    AP_SoloJsonInt(p, "schema", -1) != 1 || AP_SoloJsonInt(p, "capacity", -1) != 27) return;
	const auto &tracks = p["guaranteed_tracks"];
	const int retail = AP_SoloJsonInt(tracks, "retail", -1), custom = AP_SoloJsonInt(tracks, "custom", -1);
	const int cortex = AP_SoloJsonInt(tracks, "cortex_vortex", -1);
	const int cups = AP_SoloJsonInt(p["allocated"], "cups", -1), crystals = AP_SoloJsonInt(p["allocated"], "crystals", -1);
	const int askedCups = AP_SoloJsonInt(p["requested"], "cups", -1), askedCrystals = AP_SoloJsonInt(p["requested"], "crystals", -1);
	const int free = AP_SoloJsonInt(p, "remaining_track_slots", -1), pool = AP_SoloJsonInt(p, "optional_track_pool", -1);
	for (int n : {retail, custom, cortex, cups, crystals, free})
		if (n < 0 || n > 27) return;
	if (retail + custom + cortex + cups + crystals + free != 27 || askedCups < cups || askedCrystals < crystals || pool < 0) return;
	std::snprintf(out, size,
	              "Fixed tracks   %d of 27 pads\nOriginal %d   Custom %d\nCortex Vortex   %d\n"
	              "Cups   %d of %d requested\nCrystals   %d of %d requested\n"
	              "%sRemaining track slots   %d\nOptional tracks   %d",
	              retail + custom + cortex, retail, custom, cortex, cups, askedCups, crystals, askedCrystals,
	              p["weighted"] == true ? "Counts shared by weight.\n" :
	              askedCrystals > crystals ? "Limited by available arenas.\n" : "", free, pool);
}
extern "C" const char *AP_Solo_JobPhase(void) { return g_job.phase.c_str(); }
extern "C" int AP_Solo_JobState(void) { return g_job.state; }
extern "C" const char *AP_Solo_JobErrorText(void) { return g_job.errorText.c_str(); }
extern "C" const char *AP_Solo_JobErrorOption(void) { return g_job.errorOption.c_str(); }
extern "C" const char *AP_Solo_JobResultRoom(void) { return g_job.resultRoom.c_str(); }

extern "C" void AP_Solo_JobCancel(void)
{
	g_job.roll = {};
	// Generation writes into solo/tmp and moves the room only after success,
	// so ending the child loses nothing.
	if (g_job.state == AP_SOLO_JOB_RUNNING)
	{
		CancelTrackPublication();
		g_job.child.kill();
		g_job.child.release();
		g_job.state = AP_SOLO_JOB_IDLE;
		ClearOptionOverrides();
		Log("job cancelled");
	}
}

extern "C" void AP_Solo_JobClear(void)
{
	if (g_job.state != AP_SOLO_JOB_RUNNING)
	{
		if (g_job.state != AP_SOLO_JOB_DONE || !g_job.roll.approved()) g_job.roll = {};
		g_job.state = AP_SOLO_JOB_IDLE;
		ClearOptionOverrides();
	}
}

extern "C" int AP_Solo_TracksViaOptions(int isPreset) { return AP_SoloTracksViaOptions(isPreset != 0) ? 1 : 0; }

extern "C" int AP_Solo_TrackCount(void) { return (int)g_tracks.size(); }
extern "C" int AP_Solo_TrackMinimum(void) { return g_trackMinimum; }
extern "C" int AP_Solo_TrackEligible(void) { return g_trackEligible; }

extern "C" int AP_Solo_TrackGet(int index, struct APSoloTrackInfo *out)
{
	if (index < 0 || index >= (int)g_tracks.size() || !out)
		return 0;
	*out = g_tracks[index];
	return 1;
}

// One seed lists one copy of a track: the same track key, or (PS2) two keys
// the registry names as one track, which the solo runtime refuses together.
static bool SameTrackForPicks(const std::string &a, const std::string &b)
{
	if (AP_SoloTrackSameContent(a, b))
		return true;
#ifdef CTR_CUSTOM_PACKAGES
	const auto key = [](const std::string &id) {
		const size_t slash = id.find('/', 8);
		return id.compare(0, 8, "package/") == 0 && slash != std::string::npos ? id.substr(8, slash - 8) : std::string();
	};
	const std::string ka = key(a), kb = key(b);
	return !ka.empty() && !kb.empty() && ap_track_registry_canonical_key(ka) == ap_track_registry_canonical_key(kb);
#else
	return false;
#endif
}

extern "C" void AP_Solo_TrackCycle(int index)
{
	if (index >= 0 && index < (int)g_tracks.size() && !g_tracks[index].needsLaps)
	{
		g_tracks[index].pick = g_tracks[index].modes[0] ? AP_SoloTrackNextPick(g_tracks[index].pick) : AP_SOLO_TRACK_OFF;
		if (g_tracks[index].pick != AP_SOLO_TRACK_OFF)
			for (int other = 0; other < (int)g_tracks.size(); ++other)
				if (other != index && SameTrackForPicks(g_tracks[index].id, g_tracks[other].id))
					g_tracks[other].pick = AP_SOLO_TRACK_OFF;
	}
}

extern "C" int AP_Solo_TracksPicked(void)
{
	int n = 0;
	for (const APSoloTrackInfo &t : g_tracks)
		n += t.pick != AP_SOLO_TRACK_OFF;
	return n;
}

extern "C" void AP_Solo_TracksClear(void)
{
	g_tracks.clear();
	g_trackStarts.clear();
	g_trackSource.clear();
	g_trackMinimum = g_trackEligible = 0;
}

namespace
{
// Keeps `json` as solo/<folder>/<name>; true once the file holds it. On a
// refusal `why` (when given) gets a short reason a player can act on, and the
// log gets the file name and the system's error.
bool KeepDescriptorFile(const char *folder, const std::string &name, const std::string &json,
                        std::string *why = nullptr)
{
	const std::string where = std::string("solo/") + folder + "/" + name;
	auto refuse = [&](const std::string &reason, const std::string &detail) {
		if (why)
			*why = reason;
		Log("could not keep " + (name.empty() ? std::string("a descriptor") : where) + ": " + detail);
		return false;
	};
	if (name.empty())
		return refuse("its id or version is not a valid file name", "no valid descriptor file name");
	if (json.empty() || json.size() > kDescriptorMax)
		return refuse("its descriptor is empty or too large", "descriptor of " + std::to_string(json.size()) + " bytes");
	if (SoloRootIsLink())
		return refuse("the solo folder is a link; make it a normal folder", "solo is a link");
	std::error_code ec;
	const fs::path dir = fs::u8path(SoloPath(folder));
	if (fs::is_symlink(dir, ec))
		return refuse(std::string("solo/") + folder + " is a link; make it a normal folder",
		              std::string("solo/") + folder + " is a link");
	fs::create_directories(dir, ec);
	if (ec)
		return refuse(std::string("solo/") + folder + " could not be created", ec.message());
	const fs::path target = dir / fs::u8path(name);
	// Only a plain file of descriptor size is read or replaced: a link, a
	// FIFO or a huge file there is left alone (reading one could block or
	// stall the frame).
	const fs::file_status st = fs::symlink_status(target, ec);
	if (fs::exists(st))
	{
		if (!fs::is_regular_file(st) || fs::file_size(target, ec) > kDescriptorMax || ec)
			return refuse(std::string("its file in solo/") + folder + " is not a plain file; delete it", "not a plain descriptor file, left alone");
		if (ReadSmallPlainFile(target, kDescriptorMax) == json)
			return true;
	}
	// A fresh temp name, created exclusively (never through a link left
	// there). A name someone else holds is skipped, never removed.
	static unsigned serial = 0;
	fs::path tmp;
	int wrote = 0, err = 0;
	for (int tries = 0; tries < 16 && wrote == 0; tries++)
	{
		tmp = dir / fs::u8path(name + ".tmp-" + std::to_string(AP_SOLO_GETPID()) + "-" + std::to_string(++serial));
		errno = 0;
		wrote = WriteNewFile(tmp, json);
		err = errno;
	}
	if (wrote != 1)
	{
		if (wrote == -1)
			fs::remove(tmp, ec); // ours: created by this call
		return refuse("could not write in solo/" + std::string(folder) +
		                  " (read-only, full disk or blocked by antivirus)",
		              "temp file " + tmp.filename().u8string() + ": " + (err ? std::strerror(err) : "write failed"));
	}
	// rename replaces the old file in one step (MoveFileExW with
	// MOVEFILE_REPLACE_EXISTING under MinGW libstdc++, rename(2) on Linux).
	// If it fails, the old descriptor stays. Windows refuses to replace a
	// read-only file: our own descriptor gets its write bit back once.
	fs::rename(tmp, target, ec);
	if (ec)
	{
		std::error_code pe;
		const fs::file_status ts = fs::symlink_status(target, pe);
		if (!pe && fs::is_regular_file(ts) && (ts.permissions() & fs::perms::owner_write) == fs::perms::none)
		{
			fs::permissions(target, fs::perms::owner_write, fs::perm_options::add, pe);
			if (!pe)
			{
				Log("made " + where + " writable again");
				fs::rename(tmp, target, ec);
			}
		}
	}
	if (ec)
	{
		const std::string detail = ec.message();
		fs::remove(tmp, ec);
		return refuse(std::string("its file in solo/") + folder + " is read-only or in use (antivirus?)",
		              "replace failed: " + detail);
	}
	Log(std::string("kept the descriptor of ") + name + " in solo/" + folder);
	return true;
}

// Removes solo/needs-laps/<name> when it is a plain file: its track now has a
// complete descriptor in solo/tracks.
void DropNeedsLaps(const std::string &name)
{
	std::error_code ec;
	const fs::path dir = fs::u8path(SoloPath("needs-laps"));
	if (name.empty() || SoloRootIsLink() || fs::is_symlink(dir, ec))
		return;
	const fs::path target = dir / fs::u8path(name);
	if (fs::is_regular_file(fs::symlink_status(target, ec)))
		fs::remove(target, ec);
}

// PS2: DropNeedsLaps only while the waiting entry has these file pins: under
// a plain name another build may wait for its laps.
void DropNeedsLapsOf(const std::string &name, const nlohmann::json &files)
{
	const auto pending = nlohmann::json::parse(
	    ReadSmallPlainFile(fs::u8path(SoloPath("needs-laps")) / fs::u8path(name), kDescriptorMax), nullptr, false);
	if (!pending.is_object() || pending.value("files", nlohmann::json()) == files)
		DropNeedsLaps(name);
}

// solo/needs-laps/<track key>__<revision>.json of a listed row
// (id package/<track key>/<revision>), or "".
std::string NeedsLapsFileName(const APSoloTrackInfo &t)
{
	if (t.file[0])
		return t.file; // PS2: a build beside another one has its own name
	const std::string id = AP_SoloRowBaseId(t.id);
	const size_t slash = id.find('/', 8);
	if (id.compare(0, 8, "package/") != 0 || slash == std::string::npos)
		return std::string();
	return AP_SoloDescriptorFileName(id.substr(8, slash - 8), id.substr(slash + 1));
}

std::string FileSha256(const fs::path &path)
{
	std::ifstream in(path, std::ios::binary);
	NativeSha256Ctx ctx;
	NativeSha256_Init(&ctx);
	std::vector<char> buffer(65536);
	while (in.read(buffer.data(), (std::streamsize)buffer.size()) || in.gcount() > 0)
		NativeSha256_Update(&ctx, buffer.data(), (size_t)in.gcount());
	unsigned char digest[NATIVE_SHA256_DIGEST_BYTES];
	char hex[NATIVE_SHA256_HEX_BYTES];
	NativeSha256_Final(&ctx, digest);
	NativeSha256_ToHex(digest, hex);
	return hex;
}

// Where a track's loose files may be: assets/tracks/<key>/original, and on an
// Expanded host every folder of its library, which names them after the track.
std::vector<fs::path> LooseFolders(const std::string &key)
{
	const fs::path tracks = fs::u8path(AssetsDir()) / "tracks";
	std::vector<fs::path> folders = {tracks / fs::u8path(key) / "original"};
#ifdef CTR_EXPANDED_AP
	std::error_code ec;
	for (fs::directory_iterator it(tracks, ec), end; !ec && it != end; it.increment(ec))
	{
		std::error_code fe;
		if (fs::is_directory(it->symlink_status(fe)) && !fs::exists(it->path() / ".ctr-disabled", fe))
			folders.push_back(it->path());
	}
#endif
	return folders;
}

// A file in assets/tracks/<key>/original with the pin's suffix and size,
// whatever its name, so a waiting track is listed only while its files are
// installed. Size only: this runs on the game thread. The wrapper checks the
// SHA-256 too (ctr_solo.py _pinned_file) in its own job once the laps are
// kept, and lists the track only then.
bool PinnedFilePresent(const std::string &key, const nlohmann::json &pin)
{
	if (!pin.is_object())
		return false;
	const std::string role = AP_SoloJsonString(pin, "role");
	const auto bytes = pin.find("bytes");
	if ((role != "lev" && role != "vrm") || bytes == pin.end() || !bytes->is_number_unsigned())
		return false;
	const std::uintmax_t size = bytes->get<std::uintmax_t>();
	std::error_code ec;
	for (const fs::path &folder : LooseFolders(key))
	for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
	{
		std::string name = it->path().filename().u8string();
		for (char &c : name)
			c = (char)std::tolower((unsigned char)c);
		std::error_code fe;
		if (name.size() > 4 && name.compare(name.size() - 4, 4, "." + role) == 0 &&
		    fs::is_regular_file(it->symlink_status(fe)) && fs::file_size(it->path(), fe) == size && !fe)
			return true;
	}
	return false;
}

// The tracks in solo/needs-laps the wrapper's list does not already have and
// whose files are installed, as rows that wait for their laps (ruling of
// 2026-11-02).
void AddNeedsLapsRows(std::vector<APSoloTrackInfo> &rows)
{
	std::error_code ec;
	const fs::path dir = fs::u8path(SoloPath("needs-laps"));
	if (SoloRootIsLink() || fs::is_symlink(dir, ec) || !fs::is_directory(dir, ec))
		return;
	std::vector<std::string> names;
	for (fs::directory_iterator it(dir, ec), end; !ec && it != end && names.size() < 256; it.increment(ec))
	{
		const std::string name = it->path().filename().u8string();
		if (name.size() > 5 && name.compare(name.size() - 5, 5, ".json") == 0)
			names.push_back(name);
	}
	std::sort(names.begin(), names.end());
	for (const std::string &name : names)
	{
		const nlohmann::json d = nlohmann::json::parse(ReadSmallPlainFile(dir / fs::u8path(name), kDescriptorMax),
		                                               nullptr, false);
		if (!AP_SoloNeedsLapsDescriptor(d, name) || HiddenTrackDescriptor(d))
			continue;
		// MR2 round 4, finding 3: a Relic-only file an older client left
		// waiting for laps (a legacy loose install with no store for the
		// publication to retire it) is never offered as a track.
		{
			nlohmann::json probe = d;
			std::string note;
			if (AP_SoloApplyModePair(probe, AP_SoloKnownModePairs(), note) == AP_SOLO_PAIR_RELIC_ONLY)
				continue;
		}
		APSoloTrackInfo info;
		std::memset(&info, 0, sizeof info);
		if (!CopyText(info.id, sizeof info.id, AP_SoloJsonString(d, "id")) ||
		    !CopyText(info.revision, sizeof info.revision, AP_SoloJsonString(d, "revision")))
			continue;
		CopyText(info.title, sizeof info.title, AP_SoloJsonString(d, "display_name"));
		CopyText(info.author, sizeof info.author, AP_SoloJsonString(d, "author"));
		CopyText(info.build, sizeof info.build, AP_SoloBuildTag(d.value("files", nlohmann::json())));
		CopyText(info.file, sizeof info.file, name);
		ReadTrackCreditPins(info, d);
		// PS2: listed already when a row has this id and these files. A row
		// with this id and other files is another build: this one gets its own
		// row id. A row without a build tag (an older runtime) counts as this one.
		bool listed = false, other = false;
		for (const APSoloTrackInfo &row : rows)
			if (AP_SoloRowBaseId(row.id) == info.id)
			{
				const bool same = !row.build[0] || !info.build[0] || std::strcmp(row.build, info.build) == 0;
				listed = listed || same;
				other = other || !same;
			}
		if (listed)
			continue;
		if (other && !CopyText(info.id, sizeof info.id, AP_SoloBuildRowId(info.id, info.build)))
			continue;
		const auto files = d.find("files");
		bool installed = files != d.end() && files->is_array() && files->size() == 2;
		bool shared = false;
#ifdef CTR_CUSTOM_PACKAGES
		if (installed)
		{
			const auto &lev = (*files)[0], &vrm = (*files)[1];
			const auto levHash = AP_SoloJsonString(lev, "sha256"), vrmHash = AP_SoloJsonString(vrm, "sha256");
			if (lev.is_object() && vrm.is_object() && lev.value("role", "") == "lev" &&
			    vrm.value("role", "") == "vrm" && lev.contains("bytes") && vrm.contains("bytes") &&
			    lev["bytes"].is_number_unsigned() && vrm["bytes"].is_number_unsigned())
			{
				char levPath[4096], vrmPath[4096];
				shared = CustomPackage_FindPinnedFiles(AssetsDir().c_str(), AP_SoloJsonString(d, "revision").c_str(), nullptr,
					levHash.c_str(), lev["bytes"].get<unsigned long>(), vrmHash.c_str(), vrm["bytes"].get<unsigned long>(),
					levPath, sizeof levPath, vrmPath, sizeof vrmPath) != 0;
			}
		}
#endif
		if (installed && !shared)
			for (const auto &pin : *files)
				installed = installed && PinnedFilePresent(AP_SoloJsonString(d, "content_id"), pin);
		if (!installed)
			continue;
		info.needsLaps = 1;
		info.laps = AP_SOLO_LAPS_DEFAULT;
		rows.push_back(info);
	}
}
} // namespace

namespace
{
// "<revision>|lev:<sha256>:<bytes>|vrm:<sha256>:<bytes>" of a descriptor's
// file pins, or "" when they are not in that shape.
std::string PinSignature(const std::string &revision, const nlohmann::json &files)
{
	if (!files.is_array())
		return std::string();
	std::string out = revision;
	for (const auto &pin : files)
	{
		if (!pin.is_object() || !pin.contains("bytes") || !pin["bytes"].is_number_unsigned())
			return std::string();
		out += "|" + AP_SoloJsonString(pin, "role") + ":" + AP_SoloJsonString(pin, "sha256") + ":" +
		       std::to_string(pin["bytes"].get<std::uintmax_t>());
	}
	return out;
}

// What a descriptor write may replace. A kept descriptor for the same track
// id and version with other file pins is refused unless the caller knows the
// shared store: `live` holds the pin signature of every verified package in
// it. A kept descriptor whose files are no longer installed (in the store or
// in assets/tracks/<key>/original) is stale and is replaced. `fresh` is a
// package the player just installed: it takes over the entry from another
// installed copy. The new descriptor pins exactly the verified files of the
// package it came from, so no pin check is skipped.
struct DescriptorScope
{
	const std::set<std::string> *live = nullptr;
	bool fresh = false;
};

// MR2c: `kept` is the Relic pair and `fresh` the race pair of one known mode
// pair, by exact pins. An older client listed a split track's Relic build as
// a track of its own; when it shares the race build's key and version
// (Sunken Sprint, Cubic Circuit) the old row holds the race row's file name.
// A Relic pair is never a track's main pair, so the race row replaces it,
// wherever its files are installed (a legacy loose copy has no store entry
// for the kind 3 cleanup to find).
bool RelicRowOfRacePair(const nlohmann::json &kept, const nlohmann::json &fresh)
{
	std::string keptLev, keptVrm, freshLev, freshVrm;
	uint64_t keptLevBytes = 0, keptVrmBytes = 0, freshLevBytes = 0, freshVrmBytes = 0;
	if (!AP_SoloDescriptorPins(kept, keptLev, keptLevBytes, keptVrm, keptVrmBytes) ||
	    !AP_SoloDescriptorPins(fresh, freshLev, freshLevBytes, freshVrm, freshVrmBytes))
		return false;
	for (const APSoloModePair &p : AP_SoloKnownModePairs())
		if (AP_SoloModePairValid(p) && p.relicLev == keptLev && p.relicLevBytes == keptLevBytes && p.relicVrm == keptVrm &&
		    p.relicVrmBytes == keptVrmBytes && p.raceLev == freshLev && p.raceLevBytes == freshLevBytes &&
		    p.raceVrm == freshVrm && p.raceVrmBytes == freshVrmBytes)
			return true;
	return false;
}

// PS2: a file in assets/tracks/<folder>/original with the pin's suffix, size
// and SHA-256. PinnedFilePresent checks the size only (it runs for every
// listed row); this one decides whether another build's entry may be taken
// over.
bool LooseFileWithPin(const std::string &folderName, const nlohmann::json &pin)
{
	const std::string role = AP_SoloJsonString(pin, "role"), sha = AP_SoloJsonString(pin, "sha256");
	const auto bytes = pin.is_object() ? pin.find("bytes") : pin.end();
	if ((role != "lev" && role != "vrm") || sha.size() != 64 || bytes == pin.end() || !bytes->is_number_unsigned())
		return false;
	const std::uintmax_t size = bytes->get<std::uintmax_t>();
	std::error_code ec;
	for (const fs::path &folder : LooseFolders(folderName))
	for (fs::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
	{
		std::string name = it->path().filename().u8string();
		for (char &c : name)
			c = (char)std::tolower((unsigned char)c);
		std::error_code fe;
		if (name.size() <= 4 || name.compare(name.size() - 4, 4, "." + role) != 0 ||
		    !fs::is_regular_file(it->symlink_status(fe)) || fs::file_size(it->path(), fe) != size || fe)
			continue;
		if (NativeSha256_HexEquals(sha.c_str(), FileSha256(it->path()).c_str()))
			return true;
	}
	return false;
}

// PS2: every pin of `files` as a loose file, with its hash, in the track's
// own folder or its versioned folder (assets/tracks/<key>-<revision>), the
// folders a room's lookup and the solo runtime accept.
bool LooseCopyInstalled(const nlohmann::json &files, const std::string &key, const std::string &revision)
{
	if (!files.is_array() || files.empty())
		return false;
	for (const std::string &folder : {key, key + "-" + revision})
	{
		bool all = true;
		for (const auto &pin : files)
			all = all && LooseFileWithPin(folder, pin);
		if (all)
			return true;
	}
	return false;
}

// PS2: true while the files a kept descriptor pins are still installed: a
// verified package in the shared store with those pins under its version, or
// loose files in assets/tracks/<key>/original with those hashes. A fresh
// install asks this before it takes a name over: another installed build
// keeps its entry, and the new build gets its own file. It runs only when a
// name holds another build's pins.
bool KeptCopyInstalled(const nlohmann::json &kept, const std::string &key, const std::string &revision)
{
	const nlohmann::json files = kept.value("files", nlohmann::json());
#ifdef CTR_CUSTOM_PACKAGES
	std::string lev, vrm;
	uint64_t levBytes = 0, vrmBytes = 0;
	if (AP_SoloDescriptorPins(kept, lev, levBytes, vrm, vrmBytes))
	{
		char levPath[4096], vrmPath[4096];
		if (CustomPackage_FindPinnedFiles(AssetsDir().c_str(), revision.c_str(), nullptr, lev.c_str(),
		                                  (unsigned long)levBytes, vrm.c_str(), (unsigned long)vrmBytes, levPath,
		                                  sizeof levPath, vrmPath, sizeof vrmPath))
			return true;
	}
#else
	(void)revision;
#endif
	return LooseCopyInstalled(files, key, revision);
}

bool MayReplace(const nlohmann::json &kept, const nlohmann::json &fresh, const std::string &key,
                const std::string &revision, const DescriptorScope &scope)
{
	if (RelicRowOfRacePair(kept, fresh))
		return true;
	if ((scope.fresh || scope.live) && HiddenTrackDescriptor(kept))
		return true; // Only the discovery entry changes. The pinned package remains installed.
	if (scope.fresh)
	{
		// The same package cut again (one package uuid, other files) is the
		// newest install of that package, as the full scan folds it (A3-29).
		const std::string uuid = AP_SoloJsonString(kept, "uuid");
		if (!uuid.empty() && uuid == AP_SoloJsonString(fresh, "uuid"))
			return true;
		return !KeptCopyInstalled(kept, key, revision); // PS2: an installed build keeps its entry
	}
	if (!scope.live)
		return false;
	const nlohmann::json files = kept.value("files", nlohmann::json());
	if (scope.live->count(PinSignature(revision, files)))
		return false;
	return !LooseCopyInstalled(files, key, revision); // PS2: by hash, in either folder
}

// Removes our own plain descriptor file, clearing a read-only bit once.
bool RemoveDescriptorFile(const fs::path &target, std::string &detail)
{
	std::error_code ec;
	if (!fs::is_regular_file(fs::symlink_status(target, ec)))
		return true;
	if (fs::remove(target, ec) || !fs::exists(fs::symlink_status(target, ec)))
		return true;
	fs::permissions(target, fs::perms::owner_write, fs::perm_options::add, ec);
	if (!ec && fs::remove(target, ec))
		return true;
	detail = ec ? ec.message() : std::string("remove failed");
	return false;
}

// Removes the solo/tracks and solo/needs-laps files of a track key that an
// verified old package used, once the active copy lists the track under
// `keeperKey`. A descriptor owned by an unrelated package is left alone.
// Laps move to the active descriptor when it still needs them and its file
// pins match.
nlohmann::json WithModePair(nlohmann::json d, const nlohmann::json &kept);

bool RetireDescriptor(const std::string &key, const std::string &revision, const std::string &uuid,
                      const std::string &keeperKey, std::string &why, bool strict = false,
                      const std::string &keeperRevision = std::string())
{
	bool removedAll = true;
	const std::string plain = AP_SoloDescriptorFileName(key, revision);
	const std::string keeperRev = keeperRevision.empty() ? revision : keeperRevision;
	const std::string keeperPlain = AP_SoloDescriptorFileName(keeperKey, keeperRev);
	std::error_code ec;
	if (plain.empty() || keeperPlain.empty() || uuid.empty() || SoloRootIsLink())
		return true;
	for (const char *folder : {"tracks", "needs-laps"})
	{
		const fs::path dir = fs::u8path(SoloPath(folder));
		if (fs::is_symlink(dir, ec))
			continue;
		// PS2: the old copy's entry is under the plain name or, beside another
		// build of that key and version, under its own build name.
		std::vector<std::string> names = {plain};
		const std::string stem = plain.substr(0, plain.size() - 5) + "@";
		for (fs::directory_iterator it(dir, ec), end; !ec && it != end && names.size() < 16; it.increment(ec))
		{
			const std::string file = it->path().filename().u8string();
			if (file.size() == stem.size() + 37 && file.compare(0, stem.size(), stem) == 0)
				names.push_back(file);
		}
		for (const std::string &name : names)
		{
			const fs::path target = dir / fs::u8path(name);
			const auto d = nlohmann::json::parse(ReadSmallPlainFile(target, kDescriptorMax), nullptr, false);
			std::string detail;
			if (!d.is_object() || AP_SoloJsonString(d, "uuid") != uuid)
				continue;
			if (std::strcmp(folder, "tracks") == 0 && d.contains("laps"))
			{
				// The keeper has the same files. It waits under its plain name
				// or its build name (PS2), and its complete entry never goes
				// over another build's entry.
				const nlohmann::json files = d.value("files", nlohmann::json());
				const std::string keeperBuild = AP_SoloBuildDescriptorFileName(keeperKey, keeperRev, AP_SoloBuildTag(files));
				const auto at = [&](const char *where, const std::string &file) {
					return file.empty() ? nlohmann::json() : nlohmann::json::parse(
					    ReadSmallPlainFile(fs::u8path(SoloPath(where)) / fs::u8path(file), kDescriptorMax), nullptr, false);
				};
				const auto pinsAt = [&](const char *where, const std::string &file) {
					const auto j = at(where, file);
					return j.is_object() ? j.value("files", nlohmann::json()) : nlohmann::json();
				};
				const std::string pendingName = pinsAt("needs-laps", keeperPlain) == files ? keeperPlain :
				                                pinsAt("needs-laps", keeperBuild) == files ? keeperBuild : std::string();
				const nlohmann::json plainKept = pinsAt("tracks", keeperPlain);
				const std::string keeperName =
				    pendingName != keeperBuild && (plainKept.is_null() || plainKept == files) ? keeperPlain : keeperBuild;
				if (!pendingName.empty() && keeperName.empty())
					continue; // no file this build may use: the old entry keeps the laps
				auto merged = pendingName.empty() || keeperName.empty() ? nlohmann::json()
				                                                        : AP_SoloMergeNeedsLaps(d, at("needs-laps", pendingName));
				if (!merged.is_null())
					merged = WithModePair(merged, d); // MR2: the moved row keeps its Relic pair
				if (!merged.is_null())
				{
					// The old file holds the player's laps until they are safe in the new one.
					if (!KeepDescriptorFile("tracks", keeperName, merged.dump()))
					{
						why = "its laps could not be moved to solo/tracks/" + keeperName;
						Log("kept solo/tracks/" + name + ": " + why);
						return false;
					}
					DropNeedsLapsOf(pendingName, files);
				}
			}
			if (RemoveDescriptorFile(target, detail))
				Log(std::string("retired solo/") + folder + "/" + name + ": the active copy lists the track under another key");
			else
			{
				Log(std::string("could not retire solo/") + folder + "/" + name + ": " + detail);
				removedAll = false;
				why = "could not remove solo/" + std::string(folder) + "/" + name;
			}
		}
	}
	return removedAll || !strict;
}

// MR2: removes our own solo/tracks or solo/needs-laps file of a Relic-only
// package (same key, revision and file pins) that an older client listed as a
// track of its own. Anything else in those folders is left alone.
void HideRelicOnlyDescriptor(const std::string &key, const std::string &revision, const std::string &filesJson)
{
	const std::string plain = AP_SoloDescriptorFileName(key, revision);
	const nlohmann::json files = nlohmann::json::parse(filesJson, nullptr, false);
	std::error_code ec;
	if (plain.empty() || !files.is_array() || SoloRootIsLink())
		return;
	// PS2: a Relic build may also sit under its own build name.
	const std::string build = AP_SoloBuildDescriptorFileName(key, revision, AP_SoloBuildTag(files));
	for (const std::string &name : {plain, build})
	{
		for (const char *folder : {"tracks", "needs-laps"})
		{
			const fs::path dir = fs::u8path(SoloPath(folder));
			if (name.empty() || fs::is_symlink(dir, ec))
				continue;
			const fs::path target = dir / fs::u8path(name);
			const auto kept = nlohmann::json::parse(ReadSmallPlainFile(target, kDescriptorMax), nullptr, false);
			if (!kept.is_object() || kept.value("files", nlohmann::json()) != files)
				continue;
			std::string detail;
			if (RemoveDescriptorFile(target, detail))
				Log(std::string("retired solo/") + folder + "/" + name + ": it is the Relic Race file of a split track");
			else
				Log(std::string("could not retire solo/") + folder + "/" + name + ": " + detail);
		}
	}
}

// PS2: removes our own solo/tracks and solo/needs-laps entries with exactly
// these file pins and this package uuid (`retiring` holds both) under the
// key's plain or build name: an older cut of a package whose newest cut is
// now listed. Its package stays in the store for
// the rooms that pin it; only the Play Solo entry goes.
void RetireExactBuild(const std::string &key, const std::string &revision, const std::string &retiring)
{
	const nlohmann::json what = nlohmann::json::parse(retiring, nullptr, false);
	const nlohmann::json files = what.is_object() ? what.value("files", nlohmann::json()) : nlohmann::json();
	const std::string uuid = what.is_object() ? AP_SoloJsonString(what, "uuid") : std::string();
	const std::string plain = AP_SoloDescriptorFileName(key, revision);
	std::error_code ec;
	if (plain.empty() || !files.is_array() || uuid.empty() || SoloRootIsLink())
		return;
	const std::string build = AP_SoloBuildDescriptorFileName(key, revision, AP_SoloBuildTag(files));
	for (const std::string &name : {plain, build})
	{
		for (const char *folder : {"tracks", "needs-laps"})
		{
			const fs::path dir = fs::u8path(SoloPath(folder));
			if (name.empty() || fs::is_symlink(dir, ec))
				continue;
			const fs::path target = dir / fs::u8path(name);
			const auto kept = nlohmann::json::parse(ReadSmallPlainFile(target, kDescriptorMax), nullptr, false);
			if (!kept.is_object() || kept.value("files", nlohmann::json()) != files || AP_SoloJsonString(kept, "uuid") != uuid)
				continue;
			std::string detail;
			if (RemoveDescriptorFile(target, detail))
				Log(std::string("retired solo/") + folder + "/" + name + ": a newer cut of the same package is listed");
			else
				Log(std::string("could not retire solo/") + folder + "/" + name + ": " + detail);
		}
	}
}

// MR2: a split track's race pair keeps its Relic pair when its lap count is
// added (a pair needs laps, so a needs-laps row was written without it) and
// when its laps move to a replacement key. relic_revision names the version
// the Relic files are installed under, so a room built from the row finds
// them; the kept row's revision is preferred when it is one of those.
nlohmann::json WithModePair(nlohmann::json d, const nlohmann::json &kept)
{
	std::string note;
	if (AP_SoloApplyModePair(d, AP_SoloKnownModePairs(), note) == AP_SOLO_PAIR_MERGED)
	{
		const std::string preferred =
		    kept.is_object() && kept.value("relic_files", nlohmann::json()) == d["relic_files"] ? AP_SoloJsonString(kept, "relic_revision")
		                                                                                     : std::string();
		note += AP_SoloUseInstalledRelicRevision(d, AP_SoloInstalledVersionsByPins(d["relic_files"]), preferred);
		Log(AP_SoloJsonString(d, "id") + ": " + note);
	}
	return d;
}

// The one writer behind both C entry points and the store publication: kind 1
// is a complete descriptor for solo/tracks, kind 2 one that waits for its laps
// in solo/needs-laps. Every refusal is logged with its file name and gives
// `why` a short reason the player can act on.
//
// PS2: the file is solo/<folder>/<key>__<revision>.json, the plain name,
// unless that name holds another build of the same key and version (other
// file pins) that may not be replaced: then this build keeps its own entry
// under AP_SoloBuildDescriptorFileName, and both stay listed. A build that
// already has a file keeps using it. Nothing is refused for a clash of names.
bool RecordDescriptor(int kind, const char *contentId, const char *revision, const char *json,
                      const DescriptorScope &scope, std::string &why)
{
	if (!contentId || !revision || !json)
	{
		why = "internal error";
		Log("refused a descriptor without id, revision or body");
		return false;
	}
	const std::string plain = AP_SoloDescriptorFileName(contentId, revision);
	std::string name = plain;
	auto refuse = [&](const std::string &reason, const std::string &detail) {
		why = reason;
		Log("refused " + (name.empty() ? std::string(contentId) + " " + revision : name) + ": " + detail);
		return false;
	};
	if (name.empty())
		return refuse("its id or version is not a valid file name", "not a valid descriptor file name");
	const nlohmann::json fresh = nlohmann::json::parse(json, nullptr, false);
	if (!fresh.is_object() || !fresh.contains("files"))
		return refuse("its descriptor is not valid", "descriptor is not an object with file pins");
	if (SoloRootIsLink())
		return refuse("the solo folder is a link; make it a normal folder", "solo is a link");
	std::error_code ec;
	const fs::path tracks = fs::u8path(SoloPath("tracks"));
	if (fs::is_symlink(tracks, ec))
		return refuse("solo/tracks is a link; make it a normal folder", "solo/tracks is a link");
	auto readAt = [&](const char *folder, const std::string &file) {
		return nlohmann::json::parse(ReadSmallPlainFile(fs::u8path(SoloPath(folder)) / fs::u8path(file), kDescriptorMax),
		                             nullptr, false);
	};
	auto pinsOf = [](const nlohmann::json &d) {
		return d.is_object() && d.contains("files") ? d["files"] : nlohmann::json();
	};
	// Where this build's descriptor goes (PS2).
	const std::string build = AP_SoloBuildDescriptorFileName(contentId, revision, AP_SoloBuildTag(fresh["files"]));
	{
		const nlohmann::json plainKept = readAt("tracks", plain), plainPending = readAt("needs-laps", plain);
		bool plainOurs = pinsOf(plainKept) == fresh["files"] || pinsOf(plainPending) == fresh["files"];
		// Only waiting under the plain name while another installed build
		// holds its complete entry there: a complete descriptor moves out.
		if (plainOurs && kind != 2 && pinsOf(plainKept) != fresh["files"] && pinsOf(plainKept).is_array() &&
		    !MayReplace(plainKept, fresh, contentId, revision, scope))
			plainOurs = false;
		if (!plainOurs && !build.empty())
		{
			const bool buildUsed = pinsOf(readAt("tracks", build)).is_array() || pinsOf(readAt("needs-laps", build)).is_array();
			std::string holder;
			for (const nlohmann::json *d : {&plainKept, &plainPending})
				if (holder.empty() && pinsOf(*d).is_array() && !MayReplace(*d, fresh, contentId, revision, scope))
					holder = AP_SoloJsonString(*d, "display_name");
			if (buildUsed || !holder.empty())
			{
				name = build;
				if (!buildUsed)
					Log("listing " + plain + " beside another installed build of the same version" +
					    (holder.empty() ? std::string() : " (" + holder + ")") + " as " + build);
			}
		}
	}
	const nlohmann::json kept = readAt("tracks", name);
	const nlohmann::json pending = readAt("needs-laps", name);
	const bool keptOther = kept.is_object() && kept.contains("files") && kept["files"] != fresh["files"];
	const bool pendingOther = pending.is_object() && pending.contains("files") && pending["files"] != fresh["files"];
	// Under the plain name, the other folder may hold another installed build
	// beside this one (an entry an older client wrote): it is left alone.
	const bool keptOurs = kept.is_object() && kept.contains("files") && !keptOther;
	const bool pendingOurs = pending.is_object() && pending.contains("files") && !pendingOther;
	bool replaceKept = false, replacePending = false;
	for (const auto &[other, d, folder, replace] : {std::make_tuple(keptOther, &kept, "solo/tracks", &replaceKept),
	                                               std::make_tuple(pendingOther, &pending, "solo/needs-laps", &replacePending)})
	{
		if (!other)
			continue;
		if (!MayReplace(*d, fresh, contentId, revision, scope))
		{
			if (keptOurs || pendingOurs)
			{
				Log(std::string("left ") + folder + "/" + name + " alone: it is another installed build of this version");
				continue;
			}
			return refuse("another installed copy has the same name and version but other files; "
			              "reinstall the copy you want to play",
			              std::string(folder) + " holds other file pins of a copy that is still installed");
		}
		*replace = true;
		Log(std::string("replacing ") + folder + "/" + name + ": " +
		    (RelicRowOfRacePair(*d, fresh) ? "it is the Relic Race file of this track, which the race file carries" :
		     HiddenTrackDescriptor(*d) ? "the previous copy is hidden" :
		     scope.fresh && !AP_SoloJsonString(*d, "uuid").empty() && AP_SoloJsonString(*d, "uuid") == AP_SoloJsonString(fresh, "uuid")
		         ? "a newer cut of the same package was just installed" :
		     scope.fresh ? "a copy with other files was just installed, the old files are gone" :
		     "its files are no longer installed"));
	}
	// A replaced entry for other files goes first, so a file that cannot be
	// removed (in use, antivirus) leaves one state, not both.
	std::string detail;
	if (replacePending && !RemoveDescriptorFile(fs::u8path(SoloPath("needs-laps")) / fs::u8path(name), detail))
		return refuse("its file in solo/needs-laps is read-only or in use (antivirus?)", "stale entry kept: " + detail);
	if (kind == 2 && replaceKept && !RemoveDescriptorFile(tracks / fs::u8path(name), detail))
		return refuse("its file in solo/tracks is read-only or in use (antivirus?)", "stale entry kept: " + detail);
	if (kind != 2)
	{
		if (keptOther && !replaceKept)
			return refuse("its file in solo/tracks belongs to another installed build", "solo/tracks/" + name + " kept");
		if (!KeepDescriptorFile("tracks", name, json, &why))
			return false;
		DropNeedsLapsOf(name, fresh["files"]);
		if (name != plain)
			DropNeedsLapsOf(plain, fresh["files"]); // this build waited under the plain name before
		return true;
	}
	// A chosen lap count stays with the same pins. A reinstall may change
	// title, author or capabilities: publish those, keep the player's laps.
	if (keptOurs)
	{
		// A different source with no lap count cannot take over a verified
		// Relic entry, even when both editions use the same course bytes.
		if (kept.contains("relic_targets") && AP_SoloJsonString(kept, "uuid") != AP_SoloJsonString(fresh, "uuid"))
			return true;
		auto merged = AP_SoloMergeNeedsLaps(kept, fresh);
		if (!merged.is_null())
			merged = WithModePair(merged, kept);
		if (merged.is_null())
			return refuse("its kept lap count is not 1 to 7; delete its file in solo/tracks",
			              "kept laps are missing or out of range");
		if (!AP_SoloDescriptorUnchanged(kept, merged) && !KeepDescriptorFile("tracks", name, merged.dump(), &why))
			return false;
		DropNeedsLapsOf(name, fresh["files"]);
		return true;
	}
	if (pendingOther && !replacePending)
		return refuse("its file in solo/needs-laps belongs to another installed build", "solo/needs-laps/" + name + " kept");
	return KeepDescriptorFile("needs-laps", name, json, &why);
}
} // namespace

extern "C" int AP_Solo_RecordTrackDescriptor(const char *contentId, const char *revision, const char *json)
{
	std::string why;
	return RecordDescriptor(1, contentId, revision, json, DescriptorScope(), why) ? 1 : 0;
}

extern "C" int AP_Solo_RecordTrackNeedsLaps(const char *contentId, const char *revision, const char *json)
{
	std::string why;
	return RecordDescriptor(2, contentId, revision, json, DescriptorScope(), why) ? 1 : 0;
}

extern "C" int AP_Solo_RecordImportedTrack(const char *contentId, const char *revision,
                                           const char *json, int needsLaps)
{
	DescriptorScope scope;
	scope.fresh = true;
	std::string why;
	if (!RecordDescriptor(needsLaps ? 2 : 1, contentId, revision, json, scope, why))
		return 0;
	if (StorePublicationBusy())
		AP_Solo_PublishInstalledStoreStart();
	return 1;
}

// The importer replaced an old copy of a track (A3-20): its Play Solo
// descriptor key stops listing the track once the new copy lists it. Laps the
// player picked move to the new key. 1 when nothing is left to retire.
extern "C" int AP_Solo_RetireReplacedTrack(const char *oldKey, const char *revision, const char *uuid, const char *newKey,
                                            const char *newRevision)
{
	std::string why;
	if (!oldKey || !revision || !uuid || !newKey || !newRevision)
		return 0;
	if (std::strcmp(oldKey, newKey) == 0 && std::strcmp(revision, newRevision) == 0)
		return 1;
	return RetireDescriptor(oldKey, revision, uuid, newKey, why, true, newRevision) ? 1 : 0;
}

#ifdef CTR_CUSTOM_PACKAGES
namespace {
// PinSignature of a verified store package's LEV and VRM, or "".
std::string StoreSignature(const CustomPackageManifest &m)
{
	const CustomPackageFile *lev = nullptr, *vrm = nullptr;
	for (unsigned int i = 0; i < m.count; i++)
	{
		if (!std::strcmp(m.files[i].role, "lev")) lev = &m.files[i];
		if (!std::strcmp(m.files[i].role, "vrm")) vrm = &m.files[i];
	}
	if (!lev || !vrm)
		return std::string();
	return std::string(m.version) + "|lev:" + lev->sha256 + ":" + std::to_string((std::uintmax_t)lev->bytes) +
	       "|vrm:" + vrm->sha256 + ":" + std::to_string((std::uintmax_t)vrm->bytes);
}

// A short name for a store package in a menu message: its title, else its pin.
std::string PackageLabel(const CustomPackageStoreEntry &entry)
{
	std::string title = entry.manifest.title[0] ? entry.manifest.title : "package " + std::string(entry.pin).substr(0, 12);
	if (title.size() > 40)
	{
		size_t cut = 37; // never inside a UTF-8 sequence
		while (cut > 0 && ((unsigned char)title[cut] & 0xc0) == 0x80)
			cut--;
		title = title.substr(0, cut) + "...";
	}
	return title;
}

struct StorePublication
{
	// kind 0 retires `key` (json holds the package uuid) once the copy `keeper`
	// (pin, under keeperKey) is published. Kind 5 (PS2) retires the entry of
	// an older cut of the same package under the same key (json holds its
	// file pins) once `keeper` is published.
	struct Descriptor
	{
		int kind;
		std::string key, revision, json, title, pin, keeper, keeperKey;
		Descriptor(int k, std::string key_, std::string revision_, std::string json_, std::string title_, std::string pin_,
		           std::string keeper_ = std::string(), std::string keeperKey_ = std::string())
		    : kind(k), key(std::move(key_)), revision(std::move(revision_)), json(std::move(json_)), title(std::move(title_)),
		      pin(std::move(pin_)), keeper(std::move(keeper_)), keeperKey(std::move(keeperKey_)) {}
	};
	std::vector<Descriptor> descriptors;
	std::vector<Descriptor> hidden; // kind 3: Relic pairs of known race pairs (MR2), never listed
	std::vector<APSoloModePair> modePairs; // registry mode_pairs, then the built-in table
	std::string exportSources; // present only for a Library YAML export
	std::map<std::string, std::set<std::string>> versionByPins; // lev|bytes|vrm|bytes -> verified versions
	std::set<std::string> live; // StoreSignature of every verified package
	mutable std::set<std::string> listed; // pins whose descriptor was written
	std::vector<std::string> notes; // log lines from the worker, written on the game thread
	int failed = 0;
	int published = 0;
	std::string assets;
	std::string pin;
	std::string error;
	const std::atomic<bool> *cancel = nullptr;
};
void PublishStoreEntry(const CustomPackageStoreEntry *entry, void *opaque)
{
	std::string StoreDescriptorKey(const CustomPackageLocalInfo &local, const char *title);
	std::string PairPinsKey(const CustomPackageManifest &m);
	auto &result = *static_cast<StorePublication *>(opaque);
	if (result.cancel && result.cancel->load())
		throw std::runtime_error("Track verification cancelled");
	if (entry->verified)
	{
		result.live.insert(StoreSignature(entry->manifest));
		const std::string pins = PairPinsKey(entry->manifest);
		if (!pins.empty())
			result.versionByPins[pins].insert(entry->manifest.version);
	}
	if (!result.pin.empty() && result.pin != entry->pin) return;
	result.published++;
	// A full scan lists the usable packages even if another install is broken.
	// An explicit single-install request still reports its own refusal.
	if (!entry->verified)
	{
		const std::string named = PackageLabel(*entry) + ": " + entry->error + "; reinstall or remove this track";
		result.notes.push_back("package " + std::string(entry->pin) + " not published: " + named);
		if (!result.pin.empty())
		{
			result.failed++;
			if (result.error.empty()) result.error = named;
		}
		return;
	}
	if (CustomTrack_IsHiddenLev(entry->local.levSha256)) return;
	char key[65], revision[65], json[16384], error[256];
	const std::string knownKey = StoreDescriptorKey(entry->local, entry->manifest.title);
	const int kind = CustomPackage_StoreDescriptor(result.assets.c_str(), entry->pin,
		knownKey.empty() ? nullptr : knownKey.c_str(),
		key, sizeof key, revision, sizeof revision, json, sizeof json, error, sizeof error);
	if (!kind)
	{
		const std::string named = PackageLabel(*entry) + ": " + error;
		result.notes.push_back("package " + std::string(entry->pin) + " not published: " + named);
		if (!result.pin.empty())
		{
			result.failed++;
			if (result.error.empty()) result.error = named;
		}
	}
	else
		result.descriptors.push_back({kind, key, revision, json,
			entry->displayTitle[0] ? entry->displayTitle : entry->manifest.title, entry->pin});
}

// "<lev sha>|<bytes>|<vrm sha>|<bytes>" of an installed package: with the
// version, what a room's relic_files lookup needs (the uuid is only preferred).
std::string PairPinsKey(const CustomPackageManifest &m)
{
	const CustomPackageFile *lev = nullptr, *vrm = nullptr;
	for (unsigned int i = 0; i < m.count; i++)
	{
		if (!std::strcmp(m.files[i].role, "lev")) lev = &m.files[i];
		if (!std::strcmp(m.files[i].role, "vrm")) vrm = &m.files[i];
	}
	if (!lev || !vrm)
		return std::string();
	return std::string(lev->sha256) + "|" + std::to_string(lev->bytes) + "|" + vrm->sha256 + "|" + std::to_string(vrm->bytes);
}

// solo/pairs/mode-pairs.json for the solo runtime: every known Relic pair,
// so a Relic-only file from an older room's metadata is never offered as a
// track's main pair either.
std::string ModePairsFile(const std::vector<APSoloModePair> &pairs)
{
	nlohmann::json relic = nlohmann::json::array();
	for (const APSoloModePair &p : pairs)
		if (AP_SoloModePairValid(p))
			relic.push_back({{"track_key", p.trackKey}, {"race_revision", p.raceRevision},
			                 {"files", nlohmann::json::array({{{"role", "lev"}, {"sha256", p.relicLev}, {"bytes", p.relicLevBytes}},
			                                                  {{"role", "vrm"}, {"sha256", p.relicVrm}, {"bytes", p.relicVrmBytes}}})}});
	return nlohmann::json({{"schema_version", 1}, {"relic_only", relic}}).dump();
}

// Every version under which a verified package in `assets` carries exactly
// the LEV and VRM pins of `files`. Only matching manifests are verified.
std::set<std::string> InstalledVersionsByPins(const std::string &assets, const nlohmann::json &files)
{
	struct Search
	{
		std::string lev, vrm;
		uint64_t levBytes = 0, vrmBytes = 0;
		std::set<std::string> versions;
		bool matches(const CustomPackageManifest &m) const
		{
			bool hasLev = false, hasVrm = false;
			for (unsigned int i = 0; i < m.count; i++)
			{
				hasLev = hasLev || (!std::strcmp(m.files[i].role, "lev") && lev == m.files[i].sha256 && levBytes == m.files[i].bytes);
				hasVrm = hasVrm || (!std::strcmp(m.files[i].role, "vrm") && vrm == m.files[i].sha256 && vrmBytes == m.files[i].bytes);
			}
			return hasLev && hasVrm;
		}
	} search;
	const fs::path store = fs::u8path(assets) / "tracks/packages";
	std::error_code ec;
	if (assets.empty() || !fs::is_directory(store, ec) ||
	    !AP_SoloDescriptorPins(nlohmann::json({{"files", files}}), search.lev, search.levBytes, search.vrm, search.vrmBytes))
		return {};
	char error[256] = {};
	CustomPackage_ScanStoreMatching(
	    store.u8string().c_str(),
	    [](const char *, const CustomPackageManifest *m, void *opaque) -> int {
		    return m && static_cast<Search *>(opaque)->matches(*m);
	    },
	    [](const CustomPackageStoreEntry *entry, void *opaque) {
		    auto &s = *static_cast<Search *>(opaque);
		    if (entry->verified && s.matches(entry->manifest))
			    s.versions.insert(entry->manifest.version);
	    },
	    &search, error, sizeof error);
	return search.versions;
}

// Merged mode builds (MR2), after the scan and before one copy per entry is
// kept: a race pair gets its Relic pair, a Relic pair is never a row of its
// own. relic_revision is a version the Relic pair is installed under when it
// is installed (a room finds the pair by version and pins; a Saphi Library
// install keeps Saphi's version, 1.1.2 for Cubic Circuit's Relic build where
// the registry says 1.1.2-relic), else the pair's label. A full scan already
// knows every installed version; one install looks the Relic pins up.
void ApplyModePairs(StorePublication &result)
{
	std::vector<StorePublication::Descriptor> kept;
	for (auto &d : result.descriptors)
	{
		nlohmann::json body = nlohmann::json::parse(d.json, nullptr, false);
		std::string note;
		const int paired = body.is_object() ? AP_SoloApplyModePair(body, result.modePairs, note) : AP_SOLO_PAIR_NONE;
		const std::string label = d.title + " " + d.revision + " (package " + d.pin.substr(0, 12) + ")";
		if (paired == AP_SOLO_PAIR_RELIC_ONLY)
		{
			result.notes.push_back("left " + label + " out of Play Solo: " + note);
			result.hidden.push_back({3, d.key, d.revision, body["files"].dump(), d.title, d.pin});
			continue;
		}
		if (paired == AP_SOLO_PAIR_MERGED)
		{
			std::set<std::string> installed;
			if (result.pin.empty())
			{
				const auto &r = body["relic_files"];
				const auto found = result.versionByPins.find(
				    r[0].value("sha256", "") + "|" + std::to_string(r[0].value("bytes", 0ull)) + "|" +
				    r[1].value("sha256", "") + "|" + std::to_string(r[1].value("bytes", 0ull)));
				if (found != result.versionByPins.end())
					installed = found->second;
			}
			else
				installed = InstalledVersionsByPins(result.assets, body["relic_files"]);
			note += AP_SoloUseInstalledRelicRevision(body, installed, std::string());
			d.json = body.dump();
		}
		if (paired != AP_SOLO_PAIR_NONE)
			result.notes.push_back(label + ": " + note);
		kept.push_back(std::move(d));
	}
	result.descriptors = std::move(kept);
}

// The Library's single-track export (MR2): pairs the descriptor like Play
// Solo does and names the installed Relic version, so a room made from the
// exported YAML finds the installed Relic files.
int PairExportDescriptor(nlohmann::json &descriptor, const std::vector<APSoloModePair> &pairs, const std::string &assets,
                         std::string &note)
{
	const int paired = AP_SoloApplyModePair(descriptor, pairs, note);
	if (paired == AP_SOLO_PAIR_MERGED)
		note += AP_SoloUseInstalledRelicRevision(descriptor, InstalledVersionsByPins(assets, descriptor["relic_files"]), std::string());
	return paired;
}

std::string StoreDescriptorKey(const CustomPackageLocalInfo &local, const char *title)
{
	if (local.trackID <= 0)
		return {};
	ApTrackRegistryMatch match = {};
	if (ap_track_registry_lookup(local.levSha256, local.levBytes, local.vrmSha256, local.vrmBytes, &match) == AP_TRACK_REGISTRY_MATCH)
		return match.track_key;
	static const auto named = nlohmann::json::parse(kContentRegistryJSON).at("named_blocks");
	for (const auto &row : named)
		if (row.value("name", "") == title)
			return row.value("key", "");
	return {};
}

// One Play Solo entry per canonical key, declared version and file pins.
// Copies with the same files under keys that mean the same track keep the
// most recently published owner while it is installed, otherwise the newest
// install. Other copies stay in the store for the rooms that pin them.
// PS2: builds with other files (a Saphi download beside a patch import) are
// separate entries and all stay listed; RecordDescriptor gives a second build
// its own file. Copies of one package uuid and version still fold into the
// newest install (A3-29), and a folded older cut no longer counts as an
// installed build that keeps the plain name.
void KeepOneCopyPerEntry(StorePublication &result)
{
	using Descriptor = StorePublication::Descriptor;
	std::vector<Descriptor> &all = result.descriptors;
	std::vector<bool> skip(all.size(), false);
	auto pins = [](const std::string &json) {
		const auto d = nlohmann::json::parse(json, nullptr, false);
		return d.is_object() ? d.value("files", nlohmann::json()) : nlohmann::json();
	};
	auto files = [&](const Descriptor &d) { return pins(d.json); };
	auto installed = [&](const Descriptor &d) {
		std::error_code ec;
		const auto t = fs::last_write_time(fs::u8path(result.assets) / "tracks/packages" / d.pin / "manifest.json", ec);
		return ec ? fs::file_time_type::min() : t;
	};
	std::vector<std::string> entryNames;
	for (const Descriptor &d : all)
	{
		const std::string name = AP_SoloDescriptorFileName(ap_track_registry_canonical_key(d.key), d.revision);
		entryNames.push_back(name.empty() ? name : name + "|" + files(d).dump());
	}
	auto descriptorTime = [&](const Descriptor &d) {
		auto newest = fs::file_time_type::min();
		for (const std::string &name : {AP_SoloDescriptorFileName(d.key, d.revision),
		                                AP_SoloBuildDescriptorFileName(d.key, d.revision, AP_SoloBuildTag(files(d)))})
			for (const char *folder : {"tracks", "needs-laps"})
			{
				if (name.empty())
					continue;
				const fs::path path = fs::u8path(SoloPath(folder)) / fs::u8path(name);
				if (pins(ReadSmallPlainFile(path, kDescriptorMax)) != files(d))
					continue;
				std::error_code ec;
				const auto time = fs::last_write_time(path, ec);
				if (!ec && time > newest)
					newest = time;
			}
		return newest;
	};
	// One track imported again under another name has one package uuid and
	// revision but two packages and, when the name sets the key, two keys. Only
	// the newest install keeps a row; the key an older copy used is retired so
	// its descriptor file stops listing the same files a second time (A3-29).
	std::vector<Descriptor> retired;
	{
		std::vector<APSoloStoreCopy> copies;
		for (const Descriptor &d : all)
		{
			const auto parsed = nlohmann::json::parse(d.json, nullptr, false);
			const auto stamp = installed(d).time_since_epoch().count();
			copies.push_back({d.key, d.revision, parsed.is_object() ? AP_SoloJsonString(parsed, "uuid") : std::string(),
			                  d.pin, static_cast<long long>(stamp)});
		}
		const std::vector<size_t> into = AP_SoloFoldStoreCopies(copies);
		for (size_t i = 0; i < all.size(); i++)
		{
			if (into[i] == i)
				continue;
			skip[i] = true;
			result.notes.push_back("left " + all[i].title + " (package " + all[i].pin.substr(0, 12) + ") out of Play Solo: " +
			    all[into[i]].title + " (package " + all[into[i]].pin.substr(0, 12) + ") is the newest install of the same track");
			if (all[i].key != all[into[i]].key)
				retired.push_back({0, all[i].key, all[i].revision, copies[i].uuid, all[i].title, all[i].pin,
				                   all[into[i]].pin, all[into[i]].key});
			else if (files(all[i]) != files(all[into[i]]))
			{
				// PS2: an older cut under the same key: its own entry goes once
				// the newest cut is listed, unless another listed package (of
				// another uuid) has the same files and keeps the entry.
				bool claimed = false;
				for (size_t j = 0; j < all.size(); j++)
					claimed = claimed || (into[j] == j && files(all[j]) == files(all[i]));
				if (!claimed)
					retired.push_back({5, all[i].key, all[i].revision,
					                   nlohmann::json({{"files", files(all[i])}, {"uuid", copies[i].uuid}}).dump(),
					                   all[i].title, all[i].pin, all[into[i]].pin, all[into[i]].key});
			}
		}
		// PS2: an older cut of the same package (other files) is not a build
		// of its own: its entry may go to the newest install. A signature that
		// a listed copy also has stays live.
		std::set<std::string> listedSignatures;
		for (size_t i = 0; i < all.size(); i++)
			if (into[i] == i)
				listedSignatures.insert(PinSignature(all[i].revision, files(all[i])));
		for (size_t i = 0; i < all.size(); i++)
			if (into[i] != i && files(all[i]) != files(all[into[i]]))
			{
				const std::string signature = PinSignature(all[i].revision, files(all[i]));
				if (!listedSignatures.count(signature))
					result.live.erase(signature);
			}
	}
	std::set<std::string> grouped;
	for (size_t i = 0; i < all.size(); i++)
	{
		const std::string &name = entryNames[i];
		if (skip[i] || name.empty() || !grouped.insert(name).second)
			continue;
		std::vector<size_t> same;
		for (size_t j = i; j < all.size(); j++)
			if (!skip[j] && entryNames[j] == name)
				same.push_back(j);
		if (same.size() < 2)
			continue;
		size_t keep = same[0];
		auto ownerTime = fs::file_time_type::min();
		for (size_t j : same)
		{
			const auto time = descriptorTime(all[j]);
			if (time > ownerTime)
			{
				keep = j;
				ownerTime = time;
			}
		}
		if (ownerTime == fs::file_time_type::min())
			for (size_t j : same)
				if (installed(all[j]) > installed(all[keep]) ||
				    (installed(all[j]) == installed(all[keep]) && all[j].pin > all[keep].pin))
					keep = j;
		const nlohmann::json kept = files(all[keep]);
		for (size_t j : same)
			if (j != keep && (all[j].key != all[keep].key || files(all[j]) != kept))
			{
				skip[j] = true;
				for (Descriptor &old : retired)
					if (old.keeper == all[j].pin)
					{
						old.keeper = all[keep].pin;
						old.keeperKey = all[keep].key;
					}
				result.notes.push_back("left " + all[j].title + " (package " + all[j].pin.substr(0, 12) + ") out of Play Solo: " + name +
				    " belongs to " + all[keep].title + " (package " + all[keep].pin.substr(0, 12) + "), " +
				    (ownerTime != fs::file_time_type::min() ? "which owns it now" : "the newest install"));
				if (all[j].key != all[keep].key)
				{
					const auto parsed = nlohmann::json::parse(all[j].json, nullptr, false);
					if (parsed.is_object())
						retired.push_back({0, all[j].key, all[j].revision, AP_SoloJsonString(parsed, "uuid"),
						                   all[j].title, all[j].pin, all[keep].pin, all[keep].key});
				}
			}
	}
	std::vector<Descriptor> out;
	for (size_t i = 0; i < all.size(); i++)
		if (!skip[i])
			out.push_back(std::move(all[i]));
	for (Descriptor &d : retired)
		out.push_back(std::move(d));
	all = std::move(out);
}
StorePublication CollectInstalledStore(const std::string &assets, const std::string &pin,
                                      const std::atomic<bool> *cancel = nullptr)
{
	StorePublication result;
	result.assets = assets;
	result.pin = pin;
	result.cancel = cancel;
	{
		const fs::path store = fs::u8path(assets) / "tracks/packages";
		std::error_code ec;
		// The registry cache is loaded first, also without a store: its
		// mode_pairs go into the mode pairs file with the built-in table.
		const auto cache = (fs::u8path(assets) / "track-registry-cache.json").u8string();
		if (cancel)
			ap_track_registry_prepare_identity(cache.c_str(), [](const void *context) -> int {
				return static_cast<const std::atomic<bool> *>(context)->load();
			}, cancel);
		else if (ap_track_registry_status(nullptr, nullptr, 0) == AP_TRACK_REGISTRY_IDLE)
			ap_track_registry_refresh(cache.c_str());
		if (cancel && cancel->load()) return result;
		result.modePairs = AP_SoloKnownModePairs();
		// No store (legacy loose-file installs): no rows to publish, but the
		// solo runtime still gets the mode pairs file, so an older room's
		// Relic-only entry is never offered as a track.
		if (!fs::exists(store, ec) && result.pin.empty())
		{
			result.descriptors.push_back({4, "", "", ModePairsFile(result.modePairs), "", ""});
			return result;
		}
		char scanError[256] = {};
		// One install publishes only its own revision: no other package is
		// read or hashed for it (A3-46). `live` is not needed then: a fresh
		// install may replace another copy's entry.
		const auto onlyPin = [](const char *pin, const CustomPackageManifest *, void *opaque) -> int {
			return static_cast<StorePublication *>(opaque)->pin == pin;
		};
		if (!CustomPackage_ScanStoreMatching(store.u8string().c_str(), result.pin.empty() ? nullptr : +onlyPin,
		                                     PublishStoreEntry, &result, scanError, sizeof scanError))
		{
			result.failed++;
			if (result.error.empty()) result.error = scanError;
		}
	}
	if (!result.pin.empty() && !result.published)
	{
		result.failed++;
		result.error = "Installed package was not found in the shared store";
	}
	ApplyModePairs(result);
	if (result.pin.empty())
		KeepOneCopyPerEntry(result);
	// Relic-only rows go first: an old row a Relic pair owns under the same
	// file name (Sunken Sprint, Cubic Circuit) must not block its race pair.
	for (auto &d : result.descriptors)
		result.hidden.push_back(std::move(d));
	result.descriptors = std::move(result.hidden);
	result.hidden.clear();
	if (result.pin.empty())
		result.descriptors.push_back({4, "", "", ModePairsFile(result.modePairs), "", ""});
	return result;
}

// Writes one collected descriptor. On a refusal `message` names the track and
// says what to do (the menus show at most 170 characters of it).
bool ApplyStoreDescriptor(const StorePublication::Descriptor &d, const StorePublication &from, std::string &message)
{
	if (d.kind == 4)
	{
		// Without this file the solo runtime cannot tell a Relic-only file in
		// an older room from a track, so a failed write fails the publication.
		std::string why;
		if (KeepDescriptorFile("pairs", "mode-pairs.json", d.json, &why))
			return true;
		Log("mode pairs for the solo runtime not written: " + why);
		message = "Could not write solo/pairs/mode-pairs.json: " + why;
		if (message.size() > kMenuMessageMax)
			message.resize(kMenuMessageMax);
		return false;
	}
	if (d.kind == 3)
	{
		HideRelicOnlyDescriptor(d.key, d.revision, d.json);
		return true;
	}
	if (d.kind == 5)
	{
		if (from.listed.count(d.keeper))
			RetireExactBuild(d.key, d.revision, d.json);
		return true;
	}
	if (d.kind == 0)
	{
		// Only once the copy that replaces it is listed: a failed write must not leave no row at all.
		std::string why;
		if (from.listed.count(d.keeper) && !RetireDescriptor(d.key, d.revision, d.json, d.keeperKey, why))
		{
			message = (d.title.empty() ? d.key : d.title) + " " + d.revision + ": " + why;
			return false;
		}
		return true;
	}
	DescriptorScope scope;
	scope.live = &from.live;
	scope.fresh = !from.pin.empty();
	std::string why;
	if (RecordDescriptor(d.kind, d.key.c_str(), d.revision.c_str(), d.json.c_str(), scope, why))
	{
		from.listed.insert(d.pin);
		return true;
	}
	std::string title = d.title.empty() ? d.key : d.title;
	if (title.size() > 40)
	{
		size_t cut = 37; // never inside a UTF-8 sequence
		while (cut > 0 && ((unsigned char)title[cut] & 0xc0) == 0x80)
			cut--;
		title = title.substr(0, cut) + "...";
	}
	Log("package descriptor not published: " + title + " " + d.revision + ": " + why);
	message = title + " " + (d.revision.size() > 16 ? d.revision.substr(0, 13) + "..." : d.revision) + ": " + why;
	if (message.size() > kMenuMessageMax)
	{
		size_t cut = kMenuMessageMax; // never inside a UTF-8 sequence
		while (cut > 0 && ((unsigned char)message[cut] & 0xc0) == 0x80)
			cut--;
		message.resize(cut);
	}
	return false;
}

std::future<StorePublication> g_trackPublication;
std::atomic<bool> g_trackPublicationCancel{false};
StorePublication g_trackPublicationResult;
std::vector<std::string> g_trackPublicationArgs;
std::string g_trackPublicationFailure; // the first refused track, for the menu
size_t g_trackPublicationIndex = 0;
bool g_trackPublishing = false;

// The Library's publication after a store scan (A3-46): the same collection on
// a worker and one descriptor per frame from AP_Solo_Tick, so a store of 100+
// packages is never verified on a frame. Play Solo's own publication covers
// every installed package before it lists them, so it supersedes this one.
std::future<StorePublication> g_storePublication;
std::atomic<bool> g_storePublicationCancel{false};
StorePublication g_storePublicationResult;
size_t g_storePublicationIndex = 0;
bool g_storePublishing = false;
bool g_storePublicationAgain = false; // start a worker once no other publication runs
bool g_storePublicationOwed = false;  // superseded by a Play Solo step that has not finished
} // namespace
#endif

#ifdef CTR_EXPANDED_AP
namespace { std::string ExportSources(); }
#include "ap_solo_expanded_tracks.hpp"
#endif

namespace {
int g_storePublicationOutcome = -1; // AP_Solo_PublishInstalledStorePoll's value
std::string g_storePublicationError;
} // namespace

namespace {
bool StorePublicationBusy()
{
#ifdef CTR_CUSTOM_PACKAGES
	return g_storePublication.valid() || g_storePublishing || g_storePublicationAgain;
#else
	return false;
#endif
}

#ifdef CTR_CUSTOM_PACKAGES
void StartStoreWorker()
{
	g_storePublicationAgain = false;
	g_storePublicationCancel.store(false);
	const std::string assets = AssetsDir();
	try
	{
		g_storePublication = std::async(std::launch::async, [assets] {
			return CollectInstalledStore(assets, "", &g_storePublicationCancel);
		});
	}
	catch (const std::exception &e)
	{
		g_storePublicationOutcome = -2;
		g_storePublicationError = e.what();
	}
}

// Play Solo publishes everything itself: the Library's run stops writing. A
// worker still verifying is left to finish and its result is dropped. `owe`:
// the step that supersedes it now owes the Library that publication; if the
// step is cancelled before it has written every descriptor, the Library's run
// starts again (CancelTrackPublication).
void SupersedeStorePublication(bool owe = false)
{
	if (owe && (g_storePublication.valid() || g_storePublishing || g_storePublicationAgain ||
	            g_storePublicationOutcome == 0))
		g_storePublicationOwed = true;
	g_storePublicationCancel.store(true);
	g_storePublicationAgain = false;
	g_storePublishing = false;
	g_storePublicationResult = StorePublication();
	if (g_storePublicationOutcome == 0)
		g_storePublicationOutcome = 1;
}

void TickStorePublication()
{
	if (!g_storePublication.valid() && g_storePublicationAgain && !TrackPublicationBusy())
		StartStoreWorker();
	if (g_storePublication.valid())
	{
		if (g_storePublication.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			return;
		const bool cancelled = g_storePublicationCancel.load();
		try { g_storePublicationResult = g_storePublication.get(); }
		catch (const std::exception &e)
		{
			if (!cancelled)
			{
				g_storePublicationOutcome = -2;
				g_storePublicationError = e.what();
				Log("package descriptor publication failed: " + g_storePublicationError);
			}
			g_storePublicationResult = StorePublication();
		}
		if (cancelled)
		{
			g_storePublicationResult = StorePublication();
			return; // a run asked for since starts on a later tick
		}
		if (g_storePublicationOutcome == -2)
			return;
		for (const std::string &note : g_storePublicationResult.notes)
			Log(note);
		g_storePublicationIndex = 0;
		g_storePublicationError = g_storePublicationResult.failed ? g_storePublicationResult.error : std::string();
		g_storePublishing = true;
		return;
	}
	if (!g_storePublishing)
		return;
	if (g_storePublicationIndex < g_storePublicationResult.descriptors.size())
	{
		// One small descriptor per frame, as Play Solo's publication does.
		const auto &d = g_storePublicationResult.descriptors[g_storePublicationIndex++];
		std::string message;
		if (!ApplyStoreDescriptor(d, g_storePublicationResult, message) && g_storePublicationError.empty())
			g_storePublicationError = message;
		return;
	}
	g_storePublishing = false;
	g_storePublicationResult = StorePublication();
	g_storePublicationOutcome = g_storePublicationError.empty() ? 1 : -2;
	if (!g_storePublicationError.empty())
		Log("package descriptor publication failed: " + g_storePublicationError);
}
#endif

bool TrackPublicationBusy()
{
#ifdef CTR_CUSTOM_PACKAGES
	return g_trackPublication.valid() || g_trackPublishing;
#elif defined(CTR_EXPANDED_AP)
	return LibraryBusy();
#else
	return false;
#endif
}

#if defined(CTR_CUSTOM_PACKAGES) || defined(CTR_EXPANDED_AP)
std::string ExportSources()
{
	auto registry = nlohmann::json::object();
	for (const auto &source : ap_track_registry_source_pins())
		registry[source.lev + ":" + source.vrm].push_back({source.lev_bytes, source.vrm_bytes, source.downloadable});
	auto fallback = nlohmann::json::array();
	auto patches = nlohmann::json::object();
	for (const auto &source : g_trackSources)
	{
		const auto pair = std::string(source.lev) + ":" + source.vrm;
		if (source.kind == TRACK_SOURCE_SAPHI && source.saphiTrack > 0 && source.levDownload > 0 && source.vrmDownload > 0)
			fallback.push_back(pair);
		else if (source.kind == TRACK_SOURCE_PATCH && source.page[0] && source.slot >= 0 && !patches.contains(pair))
			patches[pair] = {{"kind", "xdelta"}, {"patch_sha256", source.patchSha256},
			                 {"bigfile_index", source.slot}, {"source_url", source.page}, {"patch_name", source.patchFile}};
	}
	return nlohmann::json({{"registry", registry}, {"fallback", fallback}, {"patches", patches}}).dump();
}
#endif

bool StartTrackPublication(const std::vector<std::string> &args, JobKind kind)
{
#ifdef CTR_CUSTOM_PACKAGES
	if (g_job.state == AP_SOLO_JOB_RUNNING || TrackPublicationBusy() || !AP_Solo_RuntimePresent())
		return false;
	g_job.child.release();
	g_job.kind = kind;
	g_job.state = AP_SOLO_JOB_RUNNING;
	g_job.phase = "Verifying installed tracks";
	g_job.errorText.clear(); g_job.errorOption.clear(); g_job.resultRoom.clear();
	g_job.result = nlohmann::json();
	if (SoloRootIsLink())
	{
		JobFail("link", "The solo folder is a link. Make it a normal folder inside the client folder.", "");
		return true;
	}
	SupersedeStorePublication(true);
	g_trackPublicationArgs = args;
	g_trackPublicationCancel.store(false);
	const std::string assets = AssetsDir();
	try
	{
		g_trackPublication = std::async(std::launch::async, [assets, kind] {
			auto result = CollectInstalledStore(assets, "", &g_trackPublicationCancel);
			if (kind == JOB_SAVE_ROOM_YAML && !result.failed && !g_trackPublicationCancel.load())
				result.exportSources = ExportSources();
			return result;
		});
	}
	catch (const std::exception &e) { JobFail("publish", e.what(), ""); }
	return true;
#elif defined(CTR_EXPANDED_AP)
	return StartLibraryJob(args, kind);
#else
	return JobStart(kind, args, kQuickLimitMs);
#endif
}

bool TickTrackPublication()
{
#ifdef CTR_CUSTOM_PACKAGES
	if (g_trackPublication.valid())
	{
		if (g_trackPublication.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			return true;
		try { g_trackPublicationResult = g_trackPublication.get(); }
		catch (const std::exception &e)
		{
			if (!g_trackPublicationCancel.load())
			{
				JobFail("publish", e.what(), "");
				if (g_storePublicationOwed)
				{
					// Nothing was published: the Library's run starts again.
					g_storePublicationOwed = false;
					g_storePublicationAgain = true;
				}
			}
			return true;
		}
		if (g_trackPublicationCancel.load())
		{
			g_trackPublicationResult = StorePublication();
			return true;
		}
		for (const std::string &note : g_trackPublicationResult.notes)
			Log(note);
		// A refused package does not stop the others; the first is named at the end.
		g_trackPublicationIndex = 0;
		g_trackPublicationFailure = g_trackPublicationResult.failed ? g_trackPublicationResult.error : std::string();
		g_trackPublishing = true;
		g_job.phase = "Publishing track entries";
	}
	if (g_trackPublishing)
	{
		if (g_trackPublicationIndex < g_trackPublicationResult.descriptors.size())
		{
			// One small descriptor per frame; package verification never runs here.
			// A refused track does not stop the others.
			const auto &d = g_trackPublicationResult.descriptors[g_trackPublicationIndex++];
			std::string message;
			if (!ApplyStoreDescriptor(d, g_trackPublicationResult, message) && g_trackPublicationFailure.empty())
				g_trackPublicationFailure = message;
			return true;
		}
		g_trackPublishing = false;
		auto sources = std::move(g_trackPublicationResult.exportSources);
		g_trackPublicationResult = StorePublication();
		g_storePublicationOwed = false; // every installed package was published
		if (!g_trackPublicationFailure.empty())
		{
			JobFail("publish", g_trackPublicationFailure, "");
			return true;
		}
		if (g_job.kind == JOB_SAVE_ROOM_YAML)
		{
			// A collection travels in the existing export sidecar. Even a
			// 132-track selection must not overflow a Windows command line.
			if (g_trackPublicationArgs.size() == 6 && g_trackPublicationArgs[4] == "--collection")
			{
				auto doc = nlohmann::json::parse(sources);
				doc["collection"] = nlohmann::json::parse(g_trackPublicationArgs[5]);
				sources = doc.dump();
				g_trackPublicationArgs.resize(4);
			}
			if (!WriteJobSidecar(sources, "export-sources", g_optionOverridesFile))
			{
				JobFail("export", "Could not save the track source list. Check free space and folder permissions.", "");
				return true;
			}
			g_trackPublicationArgs.insert(g_trackPublicationArgs.begin() + 2, g_optionOverridesFile);
		}
		g_job.state = AP_SOLO_JOB_IDLE;
		if (!JobStart(g_job.kind, g_trackPublicationArgs, kQuickLimitMs))
		{
			// The menu is already busy on this job; an idle state would read as success.
			ClearOptionOverrides();
			JobFail("start", "the runtime is missing", "");
		}
		return true;
	}
#elif defined(CTR_EXPANDED_AP)
	if (TickLibraryJob())
		return true;
#endif
	return false;
}

void CancelTrackPublication()
{
#ifdef CTR_CUSTOM_PACKAGES
	g_trackPublicationCancel.store(true);
	g_trackPublishing = false;
	g_trackPublicationResult = StorePublication();
	if (g_storePublicationOwed)
	{
		// The Library's run this step replaced is started again.
		g_storePublicationOwed = false;
		g_storePublicationAgain = true;
	}
#elif defined(CTR_EXPANDED_AP)
	CancelLibraryJob();
#endif
}

void FinishTrackPublication()
{
#ifdef CTR_CUSTOM_PACKAGES
	g_storePublicationOwed = false; // quit: nothing starts again
	CancelTrackPublication();
	if (g_trackPublication.valid())
	{
		try { g_trackPublication.get(); } catch (const std::exception &) {}
	}
	SupersedeStorePublication();
	if (g_storePublication.valid())
	{
		try { g_storePublication.get(); } catch (const std::exception &) {}
	}
#elif defined(CTR_EXPANDED_AP)
	FinishLibraryJob();
#endif
}
} // namespace

extern "C" int AP_Solo_PublishInstalledStore(const char *pin, char *error, size_t errorSize)
{
	if (error && errorSize) error[0] = 0;
#ifdef CTR_CUSTOM_PACKAGES
	auto result = CollectInstalledStore(AssetsDir(), pin ? pin : "");
	if (pin && *pin && !result.failed && StorePublicationBusy())
		AP_Solo_PublishInstalledStoreStart();
	for (const std::string &note : result.notes)
		Log(note);
	for (const auto &d : result.descriptors)
	{
		std::string message;
		if (!ApplyStoreDescriptor(d, result, message) && !result.failed++)
			result.error = message;
	}
	if (result.failed)
	{
		if (error && errorSize) std::snprintf(error, errorSize, "%s", result.error.c_str());
		Log("package descriptor publication failed: " + result.error);
		return 0;
	}
#else
	(void)pin;
#endif
	return 1;
}

extern "C" int AP_Solo_PublishInstalledStoreStart(void)
{
#ifdef CTR_CUSTOM_PACKAGES
	g_storePublicationError.clear();
	if (TrackPublicationBusy())
	{
		// Play Solo is publishing every installed package already.
		g_storePublicationOutcome = 1;
		return 1;
	}
	// A newer scan replaces an older run: its writes stop, and a worker still
	// verifying is dropped when done and the store is verified again.
	SupersedeStorePublication();
	g_storePublicationOutcome = 0;
	if (g_storePublication.valid())
		g_storePublicationAgain = true;
	else
		StartStoreWorker();
#else
	g_storePublicationOutcome = 1;
#endif
	return 1;
}

extern "C" int AP_Solo_PublishInstalledStorePoll(char *error, size_t errorSize)
{
	if (error && errorSize) error[0] = 0;
	const int outcome = g_storePublicationOutcome;
	if (outcome == -2 && error && errorSize)
		std::snprintf(error, errorSize, "%s", g_storePublicationError.c_str());
	if (outcome != 0)
		g_storePublicationOutcome = -1;
	return outcome;
}

extern "C" void AP_Solo_TrackStepLaps(int index, int direction)
{
	if (index >= 0 && index < (int)g_tracks.size() && g_tracks[index].needsLaps)
		g_tracks[index].laps = AP_SoloLapsStep(g_tracks[index].laps, direction);
}

extern "C" int AP_Solo_TrackKeepLaps(int index)
{
	if (index < 0 || index >= (int)g_tracks.size() || !g_tracks[index].needsLaps)
		return 0;
	const std::string name = NeedsLapsFileName(g_tracks[index]);
	std::error_code ec;
	const fs::path dir = fs::u8path(SoloPath("needs-laps"));
	if (name.empty() || SoloRootIsLink() || fs::is_symlink(dir, ec))
		return 0;
	const nlohmann::json d =
	    nlohmann::json::parse(ReadSmallPlainFile(dir / fs::u8path(name), kDescriptorMax), nullptr, false);
	if (!AP_SoloNeedsLapsDescriptor(d, name))
		return 0;
	// PS2: the waiting file still holds the build the row showed.
	if (g_tracks[index].build[0] && AP_SoloBuildTag(d.value("files", nlohmann::json())) != g_tracks[index].build)
		return 0;
	std::string json = AP_SoloDescriptorWithLaps(d, g_tracks[index].laps);
	if (!json.empty())
		json = WithModePair(nlohmann::json::parse(json), nlohmann::json()).dump();
	// PS2: solo/tracks may hold another build's complete entry under this
	// name (left by an older client): this build then keeps its own file.
	std::string target = name;
	const auto kept = nlohmann::json::parse(
	    ReadSmallPlainFile(fs::u8path(SoloPath("tracks")) / fs::u8path(name), kDescriptorMax), nullptr, false);
	if (kept.is_object() && kept.contains("files") && kept["files"] != d["files"])
		target = AP_SoloBuildDescriptorFileName(AP_SoloJsonString(d, "content_id"), AP_SoloJsonString(d, "revision"),
		                                        AP_SoloBuildTag(d["files"]));
	if (json.empty() || target.empty() || !KeepDescriptorFile("tracks", target, json))
		return 0;
	DropNeedsLaps(name);
	return 1;
}

#include "ap_solo_track_preview.hpp"

extern "C" int AP_Solo_RoomCount(void) { return (int)g_lists.rooms.size(); }

extern "C" int AP_Solo_CachedRoomLabel(const char *roomId, const char *player, char *out, int capacity)
{
	if (!roomId || !out || capacity <= 0) return 0;
	for (const auto &room : g_lists.rooms)
		if (!std::strcmp(roomId, room.roomId))
		{
			char position[32] = "";
			for (int i = 0; player && room.playerCount > 1 && i < room.playerCount; i++)
				if (!std::strcmp(player, room.players[i].name))
					std::snprintf(position, sizeof position, ", P%d of %d", i+1, room.playerCount);
			std::snprintf(out, capacity, "Solo: %s%s%s", room.seedName, position, room.done ? ", done" : "");
			return 1;
		}
	return 0;
}

extern "C" int AP_Solo_RoomGet(int index, struct APSoloRoomInfo *out)
{
	if (index < 0 || index >= (int)g_lists.rooms.size() || !out)
		return 0;
	*out = g_lists.rooms[index];
	return 1;
}

extern "C" int AP_Solo_StartCount(void) { return (int)g_lists.starts.size(); }

extern "C" int AP_Solo_StartGet(int index, struct APSoloStartInfo *out)
{
	if (index < 0 || index >= (int)g_lists.starts.size() || !out)
		return 0;
	*out = g_lists.starts[index];
	return 1;
}

extern "C" const char *AP_Solo_InboxPath(void) { return g_lists.inbox.c_str(); }

#ifdef CTR_CUSTOM_PACKAGES
extern "C" int AP_Solo_ExportTrackYaml(const CustomTrackLibraryEntry *entry, int save, char *out, size_t size)
{
	char key[65], revision[65], json[16384], error[256];
	const auto knownKey = StoreDescriptorKey(entry->local, entry->title);
	const int kind = CustomPackage_StoreDescriptor(AssetsDir().c_str(), entry->manifestSha256,
		knownKey.c_str(), key, sizeof key, revision, sizeof revision, json, sizeof json, error, sizeof error);
	if (!kind)
	{
		std::snprintf(out, size, "%s", error);
		return 0;
	}
	const auto descriptorName = AP_SoloDescriptorFileName(key, revision);
	auto descriptor = nlohmann::json::parse(json);
	if (kind == 2)
	{
		// PS2: the laps of a build beside another one are under its build name.
		nlohmann::json merged;
		for (const std::string &name : {descriptorName, AP_SoloBuildDescriptorFileName(key, revision,
		                                     AP_SoloBuildTag(descriptor.value("files", nlohmann::json())))})
			if (merged.is_null() && !name.empty())
			{
				const auto kept = nlohmann::json::parse(
				    ReadSmallPlainFile(fs::u8path(SoloPath("tracks/" + name)), kDescriptorMax), nullptr, false);
				if (!kept.contains("relic_targets") || AP_SoloJsonString(kept, "uuid") == AP_SoloJsonString(descriptor, "uuid"))
					merged = AP_SoloMergeNeedsLaps(kept, descriptor);
			}
		descriptor = merged;
		if (descriptor.is_null())
		{
			std::snprintf(out, size, "This copy has no lap count for export. "
			              "Use Play Solo's lap controls if they appear for this copy.");
			return 0;
		}
	}
	std::string note;
	const int paired = PairExportDescriptor(descriptor, AP_SoloKnownModePairs(), AssetsDir(), note);
	if (paired == AP_SOLO_PAIR_RELIC_ONLY)
	{
		Log(std::string("export of ") + key + " " + revision + " refused: " + note);
		std::snprintf(out, size, "This is a Relic Race file. Export the track's race version: it carries the Relic Race too.");
		return 0;
	}
	if (paired != AP_SOLO_PAIR_NONE)
		Log(std::string("export of ") + key + " " + revision + ": " + note);
	descriptor["track_key"] = descriptor["content_id"];
	descriptor.erase("content_id");
	std::string yaml = "custom_tracks:\n  - {";
	for (auto field = descriptor.begin(); field != descriptor.end(); ++field)
	{
		if (field != descriptor.begin()) yaml += ",\n     ";
		yaml += field.key() + ": " + field.value().dump();
	}
	yaml += "}\n";
	if (!save)
	{
		const int copied = Platform_SetClipboardText(yaml.c_str());
		std::snprintf(out, size, "%s", copied ? "Verified custom_tracks YAML copied." : "Could not copy YAML.");
		return copied;
	}
	const std::string name = descriptorName.empty() ? "" :
		descriptorName.substr(0, descriptorName.size() - 5) + "-" + entry->manifestSha256 + ".yaml";
	std::string why;
	if (!KeepDescriptorFile("exports", name, yaml, &why))
	{
		std::snprintf(out, size, "%s", why.c_str());
		return 0;
	}
	const auto path = SoloPath("exports/" + name);
	Log("saved custom_tracks YAML to " + path);
	std::snprintf(out, size, "Saved to: %s", path.c_str());
	return 1;
}
#endif

extern "C" int AP_Solo_RoomDelete(const char *roomId)
{
	if (!roomId || !AP_SoloRoomIdValid(roomId))
		return 0;
	if (SoloRootIsLink() || (AP_Solo_SessionActive() && g_session.roomId == roomId))
		return 0;
	if (!AP_SaveRoom_DeleteUnlinkedSolo(roomId))
		return 0;
	Log(std::string("deleted solo room ") + roomId);
	for (size_t i = 0; i < g_lists.rooms.size(); i++)
		if (std::strcmp(g_lists.rooms[i].roomId, roomId) == 0)
		{
			g_lists.rooms.erase(g_lists.rooms.begin() + (long)i);
			break;
		}
	return 1;
}

#ifdef CTR_EXPANDED_AP
extern "C" int AP_Solo_OfferCharacter(const char *id, const char *name, int base, int engine, const char *parent)
{
	return AP_SoloAddCharacter(g_options, id, name, base, engine, parent);
}
#endif

extern "C" int AP_Solo_OptionCount(void) { return (int)g_options.size(); }

extern "C" int AP_Solo_OptionGet(int index, struct APSoloOptionInfo *out)
{
	if (index < 0 || index >= (int)g_options.size() || !out)
		return 0;
	const APSoloOption &o = g_options[index];
	std::memset(out, 0, sizeof *out);
	CopyText(out->name, sizeof out->name, o.name);
	const char *label = o.label.c_str();
	if (o.name == "race_type_selector")
		label = "Race Type Menu";
	else if (o.name == "ap_item_type_colors")
		label = "Marker Colours";
	CopyText(out->label, sizeof out->label, label);
	CopyText(out->group, sizeof out->group, o.group);
	/* A toggle is stored as the YAML "true" / "false" but shown as On / Off,
	   the words the option descriptions and the checklist rows use (A4-31). */
	const char *choice = o.value.c_str();
	if (o.kind == "choice")
	{
		if (o.name == "warp_pad_item_display" && o.value == "one_pile")
			choice = "One Pile";
		else if (o.name == "warp_pad_item_display" && o.value == "by_reward_type")
			choice = "By Reward Type";
		else if (o.name == "race_type_selector" && o.value == "productive")
			choice = "Only If Useful";
	}
	CopyText(out->value, sizeof out->value, o.kind == "set"      ? AP_SoloSetSummary(o)
	                                        : o.kind == "weights" ? AP_SoloWeightsSummary(o)
	                                        : o.kind == "toggle"  ? (o.value == "true" ? "On" : "Off")
	                                                              : choice);
	out->kind = o.kind == "toggle"   ? AP_SOLO_OPT_TOGGLE
	            : o.kind == "choice" ? AP_SOLO_OPT_CHOICE
	            : o.kind == "set"    ? AP_SOLO_OPT_SET
	            : o.kind == "weights" ? AP_SOLO_OPT_WEIGHTS
	                                 : AP_SOLO_OPT_RANGE;
	out->visible = AP_SoloOptionVisible(g_options, o) ? 1 : 0;
	out->forced = o.forced.empty() ? 0 : 1;
	out->changed = o.value != o.initial ? 1 : 0;
	const std::string guard = AP_SoloGuardReason(g_options, o);
	out->blocked = guard.empty() ? 0 : 1;
	if (!o.forced.empty())
		CopyText(out->note, sizeof out->note, o.forcedReason);
	else if (!guard.empty())
		CopyText(out->note, sizeof out->note, guard);
	else if (AP_SoloOptionWarns(g_options, o))
		CopyText(out->note, sizeof out->note, o.warnReason);
	else if (o.previewOnly && o.value == o.initial)
		CopyText(out->note, sizeof out->note, "YAML may roll or change this value; kept until edited.");
	return 1;
}

extern "C" int AP_Solo_OptionItemCount(int index)
{
	if (index < 0 || index >= (int)g_options.size() ||
	    (g_options[index].kind != "set" && g_options[index].kind != "weights"))
		return 0;
	return (int)g_options[index].keys.size();
}

extern "C" int AP_Solo_OptionItemGet(int index, int item, struct APSoloItemInfo *out)
{
	if (!out || item < 0 || item >= AP_Solo_OptionItemCount(index))
		return 0;
	const APSoloOption &o = g_options[index];
	std::memset(out, 0, sizeof *out);
	CopyText(out->label, sizeof out->label, o.keyLabels[item]);
	if (o.kind == "weights")
	{
		out->weight = item < (int)o.keyWeights.size() ? o.keyWeights[item] : 0;
		out->defaultWeight = item < (int)o.keyDefaultWeights.size() ? o.keyDefaultWeights[item] : 0;
		out->on = out->weight > 0 ? 1 : 0;
		out->isDefault = out->weight == out->defaultWeight ? 1 : 0;
		return 1;
	}
	out->on = AP_SoloSetHas(o, o.keys[item]) ? 1 : 0;
	out->isDefault = item < (int)o.keyDefault.size() && o.keyDefault[item] ? 1 : 0;
	return 1;
}

extern "C" int AP_Solo_OptionItemOnCount(int index)
{
	if (index < 0 || index >= (int)g_options.size()) return 0;
	const auto &row = g_options[index];
	if (row.kind == "set") return (int)AP_SoloSetEntries(row).size();
	return (int)std::count_if(row.keyWeights.begin(), row.keyWeights.end(), [](int w) { return w > 0; });
}

extern "C" void AP_Solo_OptionItemToggle(int index, int item)
{
	if (index >= 0 && index < (int)g_options.size())
	{
		AP_SoloSetToggle(g_options[index], item);
		if (!g_options[index].roster.empty()) { AP_SoloCheckRoster(g_options); }
	}
}

extern "C" void AP_Solo_OptionItemStep(int index, int item, int direction)
{
	if (index >= 0 && index < (int)g_options.size())
		AP_SoloWeightStep(g_options[index], item, direction);
}

extern "C" void AP_Solo_OptionItemReset(int index, int item)
{
	if (index >= 0 && index < (int)g_options.size())
		AP_SoloWeightReset(g_options[index], item);
}

extern "C" int AP_Solo_OptionsBlocked(void) { return AP_SoloFirstBlocked(g_options); }

extern "C" void AP_Solo_OptionStep(int index, int direction)
{
	if (index >= 0 && index < (int)g_options.size())
		AP_SoloOptionStep(g_options[index], direction);
}

extern "C" const char *AP_Solo_OptionHelp(int index)
{
	if (index < 0 || index >= (int)g_options.size())
		return "";
	return g_options[index].doc.c_str();
}

extern "C" int AP_Solo_OptionIndex(const char *name)
{
	for (size_t i = 0; name && i < g_options.size(); i++)
		if (g_options[i].name == name)
			return (int)i;
	return -1;
}

extern "C" void AP_Solo_OptionsReset(void)
{
	for (auto &o : g_options)
	{
		o.value = o.initial;
		o.rosterProblem.clear();
		o.keyWeights = o.keyInitialWeights; // weights rows: the start table, empty for other kinds
	}
}

namespace {
std::mutex g_pickLock;
int g_pickState = 0; // 0 idle, 1 open, 2 picked, 3 cancelled, 4 dialog error
std::string g_pickPath;

void SDLCALL PickCallback(void *, const char *const *files, int)
{
	std::lock_guard<std::mutex> lock(g_pickLock);
	if (files && files[0])
	{
		g_pickPath = files[0];
		g_pickState = 2;
	}
	else
		g_pickState = files ? 3 : 4;
}
} // namespace

extern "C" int AP_Solo_PickStart(int room)
{
	static const SDL_DialogFileFilter roomFilters[] = {{"Archipelago room", "zip;archipelago"}};
	static const SDL_DialogFileFilter yamlFilters[] = {{"Player YAML", "yaml;yml"}};
	{
		std::lock_guard<std::mutex> lock(g_pickLock);
		if (g_pickState == 1)
			return 0;
		g_pickState = 1;
	}
	SDL_ShowOpenFileDialog(PickCallback, nullptr, nullptr, room ? roomFilters : yamlFilters, 1, nullptr, false);
	return 1;
}

extern "C" int AP_Solo_PickTake(char *out, int size)
{
	std::lock_guard<std::mutex> lock(g_pickLock);
	if (g_pickState < 2)
		return 0;
	int result = g_pickState == 2 ? 1 : g_pickState == 4 ? -3 : -1;
	if (result == 1 && (!out || size <= 0 || g_pickPath.size() >= (size_t)size))
		result = -2; // the path does not fit: refuse it rather than pass a cut path
	if (result == 1)
		std::snprintf(out, (size_t)size, "%s", g_pickPath.c_str());
	g_pickState = 0;
	g_pickPath.clear();
	return result;
}

extern "C" const char *AP_Solo_Password(void) { return g_sessionPassword.c_str(); }

extern "C" int AP_Solo_SetPassword(const char *password)
{
	if (!password || std::strlen(password) >= 64 || AP_Solo_SessionActive())
		return 0;
	g_sessionPassword = password;
	return 1;
}

extern "C" int AP_Solo_SessionStart(const char *roomId)
{
	return AP_Solo_SessionStartPlayer(roomId, "");
}

extern "C" int AP_Solo_SessionStartPlayer(const char *roomId, const char *player)
{
	if (!roomId || !AP_SoloRoomIdValid(roomId) || !player || !AP_Solo_RuntimePresent())
		return 0;
	if (AP_Solo_SessionActive())
	{
		if (g_session.roomId == roomId && g_session.player == player && g_session.state != AP_SOLO_SESSION_STOPPING)
			return 1; // already running for this room: one server per room
		// Switch rooms without blocking the frame: stop this one, start the
		// next from AP_Solo_Tick once the old server has exited.
		std::string next = roomId;
		std::string nextPlayer = player;
		AP_Solo_SessionStop();
		g_session.pendingRoom = next;
		g_session.pendingPlayer = nextPlayer;
		return 1;
	}
	g_session.child.release();
	g_session = Session();
	g_session.roomId = roomId;
	g_session.player = player;
	if (SoloRootIsLink())
	{
		g_session.error = "The solo folder is a link. Make it a normal folder inside the client folder.";
		g_session.state = AP_SOLO_SESSION_FAILED;
		return 1;
	}
	if (!SessionSpawn())
	{
		g_session.error = AP_SoloErrorText("start", "");
		g_session.state = AP_SOLO_SESSION_FAILED;
	}
	return 1;
}

extern "C" int AP_Solo_SessionState(void) { return g_session.state; }
extern "C" int AP_Solo_LivePort(void)
{
	return g_session.state == AP_SOLO_SESSION_LIVE ? g_session.port : 0;
}
extern "C" const char *AP_Solo_SessionError(void) { return g_session.error.c_str(); }
extern "C" const char *AP_Solo_SessionRoom(void) { return g_session.roomId.c_str(); }

extern "C" int AP_Solo_RecipientSave(int playerId)
{
	if (g_session.state != AP_SOLO_SESSION_LIVE || g_session.players.size() < 2) return -1;
	auto found = g_session.players.find(playerId);
	return found == g_session.players.end() ? -1 : AP_SaveRoom_FindSolo(g_session.roomId.c_str(), found->second.c_str());
}

extern "C" int AP_Solo_SessionActive(void)
{
	const int s = g_session.state;
	return s == AP_SOLO_SESSION_STARTING || s == AP_SOLO_SESSION_CONNECTING || s == AP_SOLO_SESSION_LIVE ||
	       s == AP_SOLO_SESSION_STOPPING;
}

extern "C" int AP_Solo_SessionOwnsConnection(void)
{
	// Stopping has already closed the solo connection, so any connection then is
	// the next room's own.
	const int s = g_session.state;
	return s == AP_SOLO_SESSION_STARTING || s == AP_SOLO_SESSION_CONNECTING || s == AP_SOLO_SESSION_LIVE;
}

extern "C" void AP_Solo_SessionStop(void)
{
	Session &s = g_session;
	s.pendingRoom.clear();
	if (s.state == AP_SOLO_SESSION_NONE || s.state == AP_SOLO_SESSION_FAILED || s.state == AP_SOLO_SESSION_STOPPING)
		return;
	// The journal stays on this room until another connection is made, so a
	// check earned offline after leaving is still resent on the next resume.
	AP_Net_Shutdown();
	s.error.clear();
	if (s.child.running())
	{
		s.child.write("/save\n/exit\n");
		s.stopStart = SDL_GetTicks();
		s.state = AP_SOLO_SESSION_STOPPING;
	}
	else
	{
		s.child.release();
		s.state = AP_SOLO_SESSION_NONE;
	}
}

extern "C" void AP_Solo_BeforeReconnect(void)
{
	if (g_session.reconnecting)
		return;
	// Another connection (Connect, a room link): no queued room may start
	// later, the running session ends, and checks stop going to the journal.
	g_session.pendingRoom.clear();
	if (AP_Solo_SessionActive())
	{
		Log("another connection replaces the solo session");
		AP_Solo_SessionStop();
	}
	ap_net_set_check_journal(nullptr, nullptr);
}

extern "C" void AP_Solo_Tick(void)
{
	// A successful preflight submits synchronously. An idle frame means
	// the menu abandoned the approval instead.
	if (g_job.state == AP_SOLO_JOB_IDLE && !g_job.roll.seed.empty()) g_job.roll = {};
	static const std::string rooms = SoloPath("rooms");
	static const bool configured = (AP_SaveRoom_SetSoloRoot(rooms.c_str()), true);
	(void)configured;
	ap_net_set_solo_session_query(AP_Solo_SessionOwnsConnection);
#ifdef CTR_CUSTOM_PACKAGES
	TickStorePublication();
#endif
	TickJob();
	TickSession();
	if (!g_session.pendingRoom.empty() && !AP_Solo_SessionActive())
	{
		std::string next = g_session.pendingRoom;
		std::string player = g_session.pendingPlayer;
		g_session.pendingRoom.clear();
		AP_Solo_SessionStartPlayer(next.c_str(), player.c_str());
	}
}

extern "C" void AP_Solo_Shutdown(void)
{
	if (s_previewFuture.valid()) s_previewFuture.wait();
	g_session.pendingRoom.clear();
	AP_Solo_JobCancel();
	FinishTrackPublication(); // Quit only: never join a verifier from a frame.
	AP_Solo_SessionStop();
	// Bounded wait for the server to save and exit.
	while (g_session.state == AP_SOLO_SESSION_STOPPING)
	{
		TickSession();
		if (g_session.state == AP_SOLO_SESSION_STOPPING)
			SDL_Delay(20);
	}
	if (g_session.state == AP_SOLO_SESSION_FAILED)
		g_session.state = AP_SOLO_SESSION_NONE;
}

#if defined(CTR_CUSTOM_PACKAGES) || defined(CTR_EXPANDED_AP)
// Merged mode builds (MR2): every known race pair with its Relic pair.
std::vector<APSoloModePair> AP_SoloKnownModePairs()
{
	std::vector<APSoloModePair> out;
	// Cortex Vortex also ships as two loose bundled files. The official Relic
	// package is never independently selectable even if it is also installed.
	APSoloModePair cortex;
	cortex.trackKey = "cortex-vortex";
	cortex.raceRevision = "1.2.0";
	cortex.raceLev = CTR_CFG_CORTEX_LEV_SHA256;
	cortex.raceVrm = CTR_CFG_CORTEX_VRM_SHA256;
	cortex.raceLevBytes = 2484904;
	cortex.raceVrmBytes = 458808;
	cortex.relicRevision = "1.2.0-relic";
	cortex.relicLev = CTR_CFG_CORTEX_RELIC_LEV_SHA256;
	cortex.relicVrm = CTR_CFG_CORTEX_RELIC_VRM_SHA256;
	cortex.relicLevBytes = 2494240;
	cortex.relicVrmBytes = 458808;
	for (int tier = 0; tier < 3; tier++)
		cortex.targets[tier] = AP_CORTEX_RELIC_TARGETS.time[tier];
	cortex.source = "built-in";
	out.push_back(cortex);
	// The pairs bundled before 1.2.0 can still be installed as downloads.
	cortex.raceRevision = "1.1.5";
	cortex.raceLev = CTR_CFG_CORTEX_PREVIOUS_LEV_SHA256;
	cortex.relicRevision = "1.1.6";
	cortex.relicLev = CTR_CFG_CORTEX_PREVIOUS_RELIC_LEV_SHA256;
	cortex.relicLevBytes = 2490444;
	out.push_back(std::move(cortex));
	for (const ApTrackModePairPins &r : ap_track_mode_pairs())
	{
		APSoloModePair p;
		p.trackKey = r.key;
		p.raceRevision = r.race_revision;
		p.relicRevision = r.relic_revision;
		p.raceLev = r.race_lev;
		p.raceVrm = r.race_vrm;
		p.relicLev = r.relic_lev;
		p.relicVrm = r.relic_vrm;
		p.raceLevBytes = r.race_lev_bytes;
		p.raceVrmBytes = r.race_vrm_bytes;
		p.relicLevBytes = r.relic_lev_bytes;
		p.relicVrmBytes = r.relic_vrm_bytes;
		for (int i = 0; i < 3; i++)
			p.targets[i] = r.targets[i];
		p.source = r.registry ? "registry" : "built-in";
		p.relicLaps = r.relic_laps;
		out.push_back(std::move(p));
	}
	return out;
}

std::set<std::string> AP_SoloInstalledVersionsByPins(const nlohmann::json &files)
{
#ifdef CTR_CUSTOM_PACKAGES
	return InstalledVersionsByPins(AssetsDir(), files);
#else
	(void)files; // Expanded's library records no package versions
	return {};
#endif
}
#else
// Without the package library there are no installed packages to pair.
std::vector<APSoloModePair> AP_SoloKnownModePairs() { return {}; }
std::set<std::string> AP_SoloInstalledVersionsByPins(const nlohmann::json &) { return {}; }
#endif
