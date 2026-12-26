// Included from ap_solo.cpp on an Expanded host. Expanded keeps each installed
// track in its own folder under assets/tracks and has no package store, so the
// descriptors Play Solo offers are measured from those files. A worker reads
// and hashes them; the game thread writes one descriptor per frame.
#include "ap_solo_expanded.h"
#include "ap_track_registry.h"
#include "ap_content_registry.hpp"
extern "C" {
#include "../include/platform/native_custom_content_verify.h"
}

namespace {
struct LibraryDescriptor
{
	int kind; // 1 complete, 2 waits for its laps
	std::string key, revision, json, title;
	bool saphi = false; // these exact files are on Project Saphi
};
struct LibraryScan
{
	std::vector<LibraryDescriptor> rows;
	std::set<std::string> live;
	std::set<std::string> enabled;
	std::vector<std::string> notes;
};
std::future<LibraryScan> g_libraryScan;
std::atomic<bool> g_libraryCancel{false};
LibraryScan g_library;
size_t g_libraryIndex = 0;
bool g_libraryWriting = false;
std::vector<std::string> g_libraryArgs;

// A track.ini may be in any encoding, and the host cuts long names by bytes.
std::string LibraryText(const char *text)
{
	return nlohmann::json::parse(nlohmann::json(text).dump(-1, ' ', false, nlohmann::json::error_handler_t::ignore)).get<std::string>();
}

std::string LibraryKey(const std::string &title)
{
	std::string key;
	for (unsigned char c : title)
	{
		if (std::isalnum(c) && c < 128)
			key += (char)std::tolower(c);
		else if (!key.empty() && key.back() != '-')
			key += '-';
		if (key.size() >= 40)
			break;
	}
	while (!key.empty() && key.back() == '-')
		key.pop_back();
	return key.empty() ? "track" : key;
}

// The key and version the room generator knows these files by, else one made
// from the title. Only the file pins ever decide which files a room loads.
void LibraryIdentity(const CustomContentVerification &report, const std::string &title, std::string &key, std::string &revision, bool &saphi)
{
	ApTrackRegistryMatch match = {};
	const int found = ap_track_registry_lookup(report.levSha256, (uint32_t)report.levBytes, report.vrmSha256, (uint32_t)report.vrmBytes, &match);
	saphi = found == AP_TRACK_REGISTRY_MATCH;
	if (found == AP_TRACK_REGISTRY_MATCH && AP_SoloDescriptorFileName(match.track_key, match.revision).size() &&
	    std::strlen(match.track_key) + std::strlen(match.revision) + 9 <= 64)
	{
		key = match.track_key;
		revision = match.revision;
		return;
	}
	revision = "1.0.0";
	key = LibraryKey(title);
	static const auto named = nlohmann::json::parse(kContentRegistryJSON).at("named_blocks");
	for (const auto &row : named)
		if (row.value("name", "") == title)
			key = row.value("key", key);
}

// Laps the player gave these files before.
int LibraryKeptLaps(const std::string &key, const std::string &revision, const nlohmann::json &files)
{
	for (const std::string &name : {AP_SoloDescriptorFileName(key, revision),
	                                AP_SoloBuildDescriptorFileName(key, revision, AP_SoloBuildTag(files))})
	{
		if (name.empty())
			continue;
		const auto kept = nlohmann::json::parse(
		    ReadSmallPlainFile(fs::u8path(SoloPath("tracks")) / fs::u8path(name), kDescriptorMax), nullptr, false);
		if (kept.is_object() && kept.value("files", nlohmann::json()) == files)
			return AP_SoloJsonInt(kept, "laps", 0);
	}
	return 0;
}

bool DescribeLibraryTrack(const APSoloHostTrack &track, LibraryDescriptor &out, std::string &pins, std::string &why)
{
	CustomContentVerification report = {};
	char error[256] = "";
	if (!CustomContentVerify_Files(track.lev, track.vrm, &report, error, sizeof error) || !report.loadable)
	{
		why = *error ? error : "its files failed the checks";
		return false;
	}
	const auto &m = report.measured;
	nlohmann::json files = nlohmann::json::array({
	    {{"role", "lev"}, {"sha256", report.levSha256}, {"bytes", report.levBytes}, {"format", "ctr-lev"}, {"format_version", 1}},
	    {{"role", "vrm"}, {"sha256", report.vrmSha256}, {"bytes", report.vrmBytes}, {"format", "ctr-vrm"}, {"format_version", 1}}});
	out.title = LibraryText(track.title);
	LibraryIdentity(report, out.title, out.key, out.revision, out.saphi);
	if (out.title.empty())
		out.title = out.key;
	const std::string author = LibraryText(track.author);
	pins = PinSignature(out.revision, files);
	const int laps = LibraryKeptLaps(out.key, out.revision, files);
	const bool relic = laps >= 1 && laps <= 7 && (track.modes & AP_SOLO_HOST_RELIC) &&
	                   report.fileAnalysis[CTR_CCV_RELIC_RACE].result == CTR_CCV_DETECTED &&
	                   track.relic[0] > track.relic[1] && track.relic[1] > track.relic[2] && track.relic[2] > 0;
	nlohmann::json caps = {
	    {"time_trial", CustomContentVerify_TimeTrialReason(&report, nullptr, 0) != 0},
	    {"arcade", (track.modes & AP_SOLO_HOST_ARCADE) && CustomContentVerify_ArcadeRaceReason(&report, nullptr, 0) != 0},
	    {"relic", relic},
	    {"ctr_tokens", (track.modes & AP_SOLO_HOST_LETTERS) && report.fileAnalysis[CTR_CCV_CTR_CHALLENGE].result == CTR_CCV_DETECTED},
	    {"wumpa", m.fruitCrates <= 1000000ul && m.looseWumpa <= 1000000ul && m.fruitCrates * 5 + m.looseWumpa >= 10},
	    {"super_turbo_pads", m.superTurboPads > 0}, {"weapon_crates", m.weaponCrates}, {"fruit_crates", m.fruitCrates},
	    {"loose_fruit", m.looseWumpa}, {"ai_nav", m.navPaths > 0}};
	if (m.checkpoints >= 1 && m.checkpoints <= 255)
		caps["checkpoints"] = m.checkpoints;
	// A stable identity from the files themselves: the same track installed on
	// another machine gets the same one.
	const std::string h = std::string(report.levSha256).substr(0, 16) + std::string(report.vrmSha256).substr(0, 16);
	const std::string uuid = h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" + h.substr(16, 4) + "-" + h.substr(20, 12);
	nlohmann::json d = {{"id", "package/" + out.key + "/" + out.revision}, {"content_id", out.key}, {"uuid", uuid},
	                    {"revision", out.revision}, {"display_name", out.title},
	                    {"author", author.empty() ? "Unknown" : author}, {"capabilities", caps}, {"files", files},
	                    {"evidence", nlohmann::json::array()}};
	if (laps >= 1 && laps <= 7)
		d["laps"] = laps;
	if (out.saphi) // a YAML for a hosted room may name it: others can download it
		d["evidence"].push_back({{"capability", "download"}, {"file_hashes", {report.levSha256, report.vrmSha256}},
		                         {"verifier", "projectsaphi"}, {"revision", 1}, {"level", "structural"}});
	if (relic)
		d["relic_targets"] = {{"sapphire", track.relic[0]}, {"gold", track.relic[1]}, {"platinum", track.relic[2]}};
	out.kind = d.contains("laps") ? 1 : 2;
	out.json = d.dump();
	return true;
}

LibraryScan ScanLibrary(const std::vector<APSoloHostTrack> &tracks, const std::string &assets)
{
	LibraryScan scan;
	const auto cache = (fs::u8path(assets) / "track-registry-cache.json").u8string();
	ap_track_registry_prepare_identity(cache.c_str(), [](const void *) -> int { return g_libraryCancel.load(); }, nullptr);
	std::set<std::string> seen;
	for (const auto &track : tracks)
	{
		if (g_libraryCancel.load())
			break;
		LibraryDescriptor row;
		std::string pins, why;
		bool described = false;
		try { described = DescribeLibraryTrack(track, row, pins, why); }
		catch (const std::exception &e) { why = e.what(); } // the other tracks go on
		if (!described)
			scan.notes.push_back(std::string(track.title) + " is not offered: " + why);
		else if (seen.insert(pins).second) // a second copy of the same files is the same track
		{
			scan.live.insert(pins);
			scan.rows.push_back(std::move(row));
		}
	}
	// A split track races one file and runs its Relic Race on another. The
	// race file carries the other one only while that is installed as well,
	// so a new room never asks for files this library does not have.
	const auto known = AP_SoloKnownModePairs();
	std::vector<APSoloModePair> pairs;
	const auto has = [&](const std::string &lev, const std::string &vrm) {
		return std::any_of(scan.live.begin(), scan.live.end(), [&](const std::string &pins) {
			return pins.find("lev:" + lev) != std::string::npos && pins.find("vrm:" + vrm) != std::string::npos;
		});
	};
	for (const auto &pair : known)
		if (has(pair.relicLev, pair.relicVrm))
			pairs.push_back(pair);
	// The room generator has its own row for these Cortex Vortex files.
	const bool cortex = has(CTR_CFG_CORTEX_LEV_SHA256, CTR_CFG_CORTEX_VRM_SHA256) && has(CTR_CFG_CORTEX_RELIC_LEV_SHA256, CTR_CFG_CORTEX_RELIC_VRM_SHA256);
	std::vector<LibraryDescriptor> kept;
	for (auto &row : scan.rows)
	{
		auto d = nlohmann::json::parse(row.json);
		scan.enabled.insert(d["files"][0]["sha256"].get<std::string>() + ":" + d["files"][1]["sha256"].get<std::string>());
		if (cortex && d["files"][0]["sha256"] == CTR_CFG_CORTEX_LEV_SHA256 && d["files"][1]["sha256"] == CTR_CFG_CORTEX_VRM_SHA256)
			continue;
		std::string note;
		const int paired = AP_SoloApplyModePair(d, pairs, note);
		if (paired == AP_SOLO_PAIR_RELIC_ONLY)
		{
			scan.notes.push_back("left " + row.title + " out: " + note);
			continue;
		}
		if (paired == AP_SOLO_PAIR_MERGED)
			row.json = d.dump();
		if (!note.empty())
			scan.notes.push_back(row.title + ": " + note);
		kept.push_back(std::move(row));
	}
	scan.rows = std::move(kept);
	return scan;
}

bool LibraryBusy() { return g_libraryScan.valid() || g_libraryWriting; }

bool StartLibraryJob(const std::vector<std::string> &args, JobKind kind)
{
	if (g_job.state == AP_SOLO_JOB_RUNNING || LibraryBusy() || !AP_Solo_RuntimePresent())
		return false;
	if (SoloRootIsLink())
		return JobStart(kind, args, kQuickLimitMs); // reports the link
	std::vector<APSoloHostTrack> tracks((size_t)std::max(0, AP_Solo_HostTracks(nullptr, 0)));
	if (!tracks.empty())
		tracks.resize((size_t)std::max(0, AP_Solo_HostTracks(tracks.data(), (int)tracks.size())));
	g_job.child.release();
	g_job.kind = kind;
	g_job.state = AP_SOLO_JOB_RUNNING;
	g_job.phase = "Checking installed tracks";
	g_job.errorText.clear();
	g_job.errorOption.clear();
	g_job.resultRoom.clear();
	g_job.result = nlohmann::json();
	g_libraryArgs = args;
	g_libraryCancel.store(false);
	try { g_libraryScan = std::async(std::launch::async, ScanLibrary, std::move(tracks), AssetsDir()); }
	catch (const std::exception &e) { JobFail("publish", e.what(), ""); }
	return true;
}

bool TickLibraryJob()
{
	if (g_libraryScan.valid())
	{
		if (g_libraryScan.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			return true;
		try { g_library = g_libraryScan.get(); }
		catch (const std::exception &e)
		{
			if (!g_libraryCancel.load())
				JobFail("publish", e.what(), "");
			return true;
		}
		if (g_libraryCancel.load())
		{
			g_library = LibraryScan();
			return true;
		}
		for (const std::string &note : g_library.notes)
			Log(note);
		g_libraryIndex = 0;
		g_libraryWriting = true;
	}
	if (!g_libraryWriting)
		return false;
	if (g_libraryIndex < g_library.rows.size())
	{
		const auto &row = g_library.rows[g_libraryIndex++];
		DescriptorScope scope;
		scope.live = &g_library.live;
		std::string why; // RecordDescriptor logs a refusal; the other tracks go on
		RecordDescriptor(row.kind, row.key.c_str(), row.revision.c_str(), row.json.c_str(), scope, why);
		return true;
	}
	g_libraryWriting = false;
	if (g_job.kind == JOB_TRACKS) { expandedLibraryEnabled = std::move(g_library.enabled); }
	if (g_job.kind == JOB_SAVE_ROOM_YAML && !g_libraryArgs.empty() && g_libraryArgs[0] == "export-ready-yaml")
	{
		// Pass file identities, never a large list on the Windows command line.
		auto sources = nlohmann::json::parse(ExportSources());
		sources["enabled"] = g_library.enabled;
		auto &pairs = sources["split"] = nlohmann::json::object();
		for (const auto &p : AP_SoloKnownModePairs())
		{
			pairs[p.raceLev + ":" + p.raceVrm] = p.relicLev + ":" + p.relicVrm;
		}
		if (g_libraryArgs.size() == 6 && g_libraryArgs[4] == "--collection")
		{
			sources["collection"] = nlohmann::json::parse(g_libraryArgs[5]);
			g_libraryArgs.resize(4);
		}
		if (!WriteJobSidecar(sources.dump(), "export-sources", g_optionOverridesFile))
		{
			g_library = LibraryScan();
			JobFail("export", "Could not save the export list. Check free space and permissions.", "");
			return true;
		}
		g_libraryArgs.insert(g_libraryArgs.begin() + 2, g_optionOverridesFile);
	}
	g_library = LibraryScan();
	g_job.state = AP_SOLO_JOB_IDLE;
	if (!JobStart(g_job.kind, g_libraryArgs, kQuickLimitMs))
	{
		ClearOptionOverrides();
		JobFail("start", "the runtime is missing", "");
	}
	return true;
}

void CancelLibraryJob()
{
	g_libraryCancel.store(true);
	g_libraryWriting = false;
	g_library = LibraryScan();
}

void FinishLibraryJob()
{
	CancelLibraryJob();
	if (g_libraryScan.valid())
	{
		try { g_libraryScan.get(); } catch (const std::exception &) {}
	}
}

// Which tracks of a solo room are installed, by their exact files.
APSoloPreview PreviewLibrary(const fs::path &room, const std::vector<APSoloHostTrack> &tracks)
{
	APSoloPreview result = {};
	const auto meta = nlohmann::json::parse(ReadSmallPlainFile(room / "room.json", 4u * 1024 * 1024), nullptr, false);
	const auto listed = meta.is_object() ? meta.find("custom_tracks") : meta.end();
	if (!meta.is_object() || listed == meta.end() || !listed->is_array() || listed->size() > AP_SOLO_PREVIEW_MAX)
	{
		result.count = -1;
		return result;
	}
	std::map<std::string, std::string> hashes; // path -> SHA-256, only for files of a wanted size
	const auto matches = [&](const char *path, const std::string &sha, uint64_t bytes) {
		std::error_code ec;
		const auto file = fs::u8path(path);
		if (fs::file_size(file, ec) != bytes || ec)
			return false;
		auto known = hashes.find(path);
		if (known == hashes.end())
			known = hashes.emplace(path, FileSha256(file)).first;
		return known->second == sha;
	};
	const auto installed = [&](const nlohmann::json &files) {
		std::string lev, vrm;
		uint64_t levBytes = 0, vrmBytes = 0;
		if (!AP_SoloDescriptorPins(nlohmann::json{{"files", files}}, lev, levBytes, vrm, vrmBytes))
			return false;
		return std::any_of(tracks.begin(), tracks.end(), [&](const APSoloHostTrack &t) {
			return matches(t.lev, lev, levBytes) && matches(t.vrm, vrm, vrmBytes);
		});
	};
	for (const auto &track : *listed)
	{
		auto &row = result.rows[result.count++];
		CopyText(row.name, sizeof row.name, track.is_object() ? AP_SoloJsonString(track, "display_name") : "Unreadable track");
		row.mainMissing = !track.is_object() || !installed(track.value("files", nlohmann::json()));
		row.relicMissing = track.is_object() && track.contains("relic_files") && !installed(track["relic_files"]);
		result.verified += !row.mainMissing && !row.relicMissing;
	}
	std::stable_partition(result.rows, result.rows + result.count,
	                      [](const APSoloPreviewRow &r) { return r.mainMissing || r.relicMissing; });
	return result;
}
} // namespace
