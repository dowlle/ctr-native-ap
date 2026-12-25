// Included from ap_solo.cpp. Only explicit user actions touch the filesystem.
// Keep the original LEV/VRM identities, including the second build for split
// tracks. The export worker re-verifies them before any YAML can be written.
struct CollectionChoice {
	AP_CollectionRow row{};
	std::string files;
};
namespace {
using CollectionJson = nlohmann::json;
constexpr size_t kCollectionLimit = 16, kCollectionTracks = 132;
constexpr size_t kCollectionBytes = 3 * 1024 * 1024;
static CollectionJson collectionList;
static std::string collectionLoaded, collectionError, draftName;
static int draftIndex;
static std::vector<CollectionChoice> draftTracks;
static std::string reviewName;
static std::vector<CollectionChoice> reviewTracks;
static bool collectionOpen;
static std::vector<std::string> collectionFiles;

static int CollectionFail(const char *text)
{
	collectionError = text;
	return -1;
}

static bool CollectionKeyValid(const std::string &key)
{
	if (key.size() != 129 && key.size() != 259) return false;
	for (size_t i = 0; i < key.size(); ++i)
		if (i % 65 == 64 ? key[i] != ':' : !std::strchr("0123456789abcdef", key[i]) || !key[i]) return false;
	return true;
}

static bool CollectionText(const std::string &s, size_t max)
{
	return !s.empty() && s.size() <= max && s.find_first_not_of(' ') != std::string::npos &&
	       std::none_of(s.begin(), s.end(), [](unsigned char ch) { return ch < 32 || ch == 127; });
}

static bool CollectionGroupValid(const CollectionJson &group, bool portable)
{
	const auto &tracks = group.at("tracks");
	if (!CollectionText(group.at("name").get<std::string>(), 24) || !tracks.is_array() ||
	    tracks.size() > kCollectionTracks || (portable && tracks.empty())) return false;
	std::set<std::string> seen;
	for (const auto &track : tracks)
	{
		const auto files = track.at("files").get<std::string>();
		if ((portable && track.size() != 3) || !CollectionKeyValid(files) || !seen.insert(files).second ||
		    !CollectionText(track.at("title").get<std::string>(), 640) ||
		    !CollectionText(track.at("revision").get<std::string>(), 64)) return false;
	}
	return true;
}

static bool CollectionRead(std::string &out)
{
	if (SoloRootIsLink()) return false;
	const auto path = fs::u8path(SoloPath("collections.json"));
	std::error_code ec;
	const auto status = fs::symlink_status(path, ec);
	if (status.type() == fs::file_type::not_found)
	{
		out.clear();
		return true;
	}
	if (ec || !fs::is_regular_file(status)) return false;
	out = ReadSmallPlainFile(path, kCollectionBytes);
	return !out.empty();
}
}

extern "C" int AP_CollectionOpen()
{
	AP_CollectionCancel();
	collectionFiles.clear();
	collectionOpen = false;
	draftName.clear();
	draftTracks.clear();
	collectionList = CollectionJson::array();
	const char *bad = "Cannot read collections.json. Original file kept.";
	try
	{
		if (!CollectionRead(collectionLoaded)) return CollectionFail(bad);
		if (collectionLoaded.empty()) { collectionOpen = true; return 0; }
		const auto doc = CollectionJson::parse(collectionLoaded);
		const auto &list = doc.at("collections");
		if (doc.at("version") != 1 || !list.is_array() || list.size() > kCollectionLimit) return CollectionFail(bad);
		std::set<std::string> names;
		for (const auto &group : list)
		{
			if (!CollectionGroupValid(group, false) || !names.insert(group.at("name").get<std::string>()).second)
				return CollectionFail(bad);
		}
		collectionList = list;
		collectionOpen = true;
		return (int)list.size();
	}
	catch (const std::exception &) { return CollectionFail(bad); }
}

extern "C" const char *AP_CollectionError() { return collectionError.c_str(); }
extern "C" const char *AP_CollectionName(int index)
{
	return index >= 0 && (size_t)index < collectionList.size()
		? collectionList[index]["name"].get_ref<const std::string&>().c_str() : nullptr;
}
extern "C" int AP_CollectionSize(int index)
{
	return AP_CollectionName(index) ? (int)collectionList[index]["tracks"].size() : 0;
}

#ifdef CTR_EXPANDED_AP
// Expanded's snapshot has no borrowed game pointers and no dependency on
// the native package store. Exact pairs come from the runtime's verified rows.
struct CustomTrackLibrary { std::vector<CollectionChoice> rows; };
static CustomTrackLibrary expandedLibrary;
// The runtime can still see loose files disabled in Manage Tracks. Limit
// choices to the host's enabled pairs from this same scan.
static std::set<std::string> expandedLibraryEnabled;

extern "C" const CustomTrackLibrary *AP_CollectionSnapshot()
{
	expandedLibrary.rows.clear();
	if (g_job.kind != JOB_TRACKS || g_job.state != AP_SOLO_JOB_DONE || !g_job.result.contains("tracks"))
	{
		return nullptr;
	}
	std::set<std::string> seen;
	const auto pairs = AP_SoloKnownModePairs();
	for (const auto &t : g_job.result.at("tracks"))
	{
		CollectionChoice c{};
		std::string title = AP_SoloJsonString(t, "display_name");
		std::string version = AP_SoloJsonString(t, "revision");
		c.files = AP_SoloJsonString(t, "collection_files");
		if (AP_SoloJsonString(t, "id") == "cortex-vortex")
		{
			c.files = std::string(CTR_CFG_CORTEX_LEV_SHA256) + ":" + CTR_CFG_CORTEX_VRM_SHA256 + ":" +
			          CTR_CFG_CORTEX_RELIC_LEV_SHA256 + ":" + CTR_CFG_CORTEX_RELIC_VRM_SHA256;
			version = "1.1.5";
		}
		if (!CollectionKeyValid(c.files) || !CollectionText(title, 640) || !CollectionText(version, 64)) { continue; }
		if (!expandedLibraryEnabled.count(c.files.substr(0, 129))) { continue; }
		if (c.files.size() == 259 && !expandedLibraryEnabled.count(c.files.substr(130)))
		{
			c.row.missingRelic = 1;
		}
		for (const auto &p : pairs)
		{
			if (c.files == p.raceLev + ":" + p.raceVrm)
			{
				c.files += ":" + p.relicLev + ":" + p.relicVrm;
				c.row.missingRelic = 1;
				break;
			}
		}
		if (!seen.insert(c.files + ":" + version).second) { continue; }
		CopyText(c.row.title, sizeof c.row.title, title);
		CopyText(c.row.revision, sizeof c.row.revision, version);
		expandedLibrary.rows.push_back(std::move(c));
	}
	return &expandedLibrary;
}

extern "C" void AP_CollectionClose()
{
	expandedLibraryEnabled.clear();
	expandedLibrary.rows.clear();
	draftTracks.clear();
	AP_CollectionCancel();
}

extern "C" const AP_CollectionRow *AP_CollectionAvailable(int row)
{
	return row >= 0 && (size_t)row < expandedLibrary.rows.size() ? &expandedLibrary.rows[row].row : nullptr;
}

extern "C" int AP_CollectionExportOne(int row, int solo)
{
	const auto *track = AP_CollectionAvailable(row);
	if (!track || track->missingRelic) { return 0; }
	const CollectionJson item = {{"title", track->title}, {"revision", track->revision}, {"files", expandedLibrary.rows[row].files}};
	const CollectionJson request = {{"name", "track"}, {"tracks", CollectionJson::array({item})}, {"solo", solo != 0}};
	const auto targets = CollectionJson(AP_CORTEX_RELIC_TARGETS.time);
	return StartTrackPublication({"export-ready-yaml", targets.dump(), "--assets", AssetsDir(),
	                              "--collection", request.dump()}, JOB_SAVE_ROOM_YAML) ? 1 : 0;
}

static const std::vector<CollectionChoice> &CollectionInventory(const CustomTrackLibrary *library)
{
	return library->rows;
}
#else
static std::vector<CollectionChoice> CollectionInventory(const CustomTrackLibrary *library)
{
	std::vector<CollectionChoice> choices;
	const auto pairs = AP_SoloKnownModePairs();
	std::set<std::string> seen;
	std::set<std::string> installed;
	for (size_t i = 0; i < library->count; ++i)
	{
		const auto &e = library->entries[i];
		if (e.installed && !e.scanFailed)
			installed.insert(std::string(e.local.levSha256) + ":" + e.local.vrmSha256);
	}
	for (size_t i = 0; i < library->count; ++i)
	{
		const auto &e = library->entries[i];
		if (!e.installed || e.scanFailed || !e.local.laps) continue;
		std::string files = std::string(e.local.levSha256) + ":" + e.local.vrmSha256;
		bool companion = false;
		for (const auto &p : pairs)
		{
			if (p.relicLev == e.local.levSha256 && p.relicVrm == e.local.vrmSha256) { companion = true; break; }
			if (p.raceLev == e.local.levSha256 && p.raceVrm == e.local.vrmSha256)
			{
				files += ":" + p.relicLev + ":" + p.relicVrm;
				break;
			}
		}
		if (companion || !CollectionKeyValid(files) || !CollectionText(e.title, 640) ||
		    !CollectionText(e.version, 64) || !seen.insert(files + ":" + e.version).second) continue;
		CollectionChoice c{};
		c.files = files;
		c.row.missingRelic = files.size() == 259 && !installed.count(files.substr(130));
		CopyText(c.row.title, sizeof c.row.title, e.title);
		CopyText(c.row.revision, sizeof c.row.revision, e.version);
		CopyText(c.row.pin, sizeof c.row.pin, e.manifestSha256);
		choices.push_back(c);
	}
	return choices;
}
#endif

extern "C" int AP_CollectionEdit(int index, const char *name, const CustomTrackLibrary *library)
{
	draftTracks.clear();
	draftName.clear();
	if (!collectionOpen) return CollectionFail("Reopen Collections.");
	draftIndex = index;
	if (!library) return CollectionFail("Open the Library first.");
	if (index < 0)
	{
		if (collectionList.size() >= kCollectionLimit) return CollectionFail("16 collections saved. Edit an existing one.");
		if (!name || !CollectionText(name, 24)) return CollectionFail("Enter a collection name.");
		for (const auto &group : collectionList)
			if (group["name"] == name) return CollectionFail("That name is in use.");
		draftName = name;
	}
	else
	{
		if (!AP_CollectionName(index)) return CollectionFail("Reopen Collections.");
		draftName = AP_CollectionName(index);
	}
	draftTracks = CollectionInventory(library);
	if (index >= 0)
		for (const auto &track : collectionList[index]["tracks"])
		{
			const auto files = track["files"].get<std::string>();
			const auto version = track["revision"].get<std::string>();
			auto found = std::find_if(draftTracks.begin(), draftTracks.end(), [&](const auto &choice) {
				return choice.files == files && choice.row.revision == version;
			});
			if (found != draftTracks.end()) { found->row.picked = 1; continue; }
			CollectionChoice c{};
			c.files = files;
			c.row.missing = c.row.picked = 1;
			CopyText(c.row.title, sizeof c.row.title, track["title"].get<std::string>());
			CopyText(c.row.revision, sizeof c.row.revision, version);
			draftTracks.push_back(c);
		}
	std::sort(draftTracks.begin(), draftTracks.end(), [](const auto &a, const auto &b) {
		if (a.row.missing != b.row.missing) return a.row.missing > b.row.missing;
		const int order = std::strcmp(a.row.title, b.row.title);
		return order ? order < 0 : std::strcmp(a.row.revision, b.row.revision) < 0;
	});
	return (int)draftTracks.size();
}

extern "C" const AP_CollectionRow *AP_CollectionTrack(int row)
{
	return row >= 0 && (size_t)row < draftTracks.size() ? &draftTracks[row].row : nullptr;
}
extern "C" int AP_CollectionToggle(int row)
{
	if (!AP_CollectionTrack(row)) return -1;
	auto &r = draftTracks[row].row;
	r.picked = !r.picked;
	return r.picked;
}

static int CollectionCommit(int index, const std::string &name, const std::vector<CollectionChoice> &tracks)
{
	try
	{
		if (!collectionOpen || name.empty()) return CollectionFail("Reopen Collections.");
		if (index < 0)
		{
			if (collectionList.size() >= kCollectionLimit) return CollectionFail("16 collections saved.");
			for (const auto &group : collectionList)
				if (group["name"] == name) return CollectionFail("That name is in use.");
		}
		auto next = collectionList;
		auto selected = CollectionJson::array();
		std::set<std::string> seen;
		for (const auto &c : tracks)
		{
			if (!c.row.picked) continue;
			if (!seen.insert(c.files).second) return CollectionFail("Choose one version per track.");
			selected.push_back({{"title", c.row.title}, {"revision", c.row.revision}, {"files", c.files}});
		}
		if (selected.size() > kCollectionTracks) return CollectionFail("Choose up to 132 tracks.");
		const int dest = index < 0 ? (int)next.size() : index;
		next[dest] = {{"name", name}, {"tracks", selected}};
		auto data = CollectionJson({{"version", 1}, {"collections", next}}).dump();
		if (data.size() > kCollectionBytes) return CollectionFail("Collections file too large.");
		std::string before;
		if (!CollectionRead(before) || before != collectionLoaded)
			return CollectionFail("File changed. Reopen Collections.");
		std::error_code ec;
		fs::create_directories(fs::u8path(SoloPath("")), ec);
		const auto temp = fs::u8path(SoloPath("collections-" + std::to_string(AP_SOLO_GETPID()) + ".tmp"));
		const auto destPath = fs::u8path(SoloPath("collections.json"));
		const int write = ec ? 0 : WriteNewFile(temp, data);
		if (write > 0) fs::rename(temp, destPath, ec);
		if (write <= 0 || ec)
		{
			if (write != 0) fs::remove(temp, ec);
			return CollectionFail("Save failed. Check free space and permissions.");
		}
		collectionList.swap(next);
		collectionLoaded.swap(data);
		AP_CollectionCancel();
		return dest;
	}
	catch (const std::exception &) { return CollectionFail("Could not save this collection."); }
}

extern "C" int AP_CollectionSave()
{
	const int saved = CollectionCommit(draftIndex, draftName, draftTracks);
	if (saved >= 0) draftIndex = saved;
	return saved;
}

extern "C" int AP_CollectionShare(int index, char *out, size_t capacity)
{
	try
	{
		if (!AP_CollectionSize(index)) return CollectionFail("Select a nonempty collection.");
		const auto &group = collectionList[index];
		if (!CollectionGroupValid(group, true)) return CollectionFail("Invalid collection.");
		const auto data = CollectionJson({{"version", 1}, {"name", group.at("name")},
		                                  {"tracks", group.at("tracks")}}).dump();
		if (data.size() > AP_COLLECTION_SHARE_MAX || (out && data.size() > capacity))
			return CollectionFail("Collection does not fit.");
		if (out) std::memcpy(out, data.data(), data.size());
		return (int)data.size();
	}
	catch (const std::exception &) { return CollectionFail("Could not share this collection."); }
}

extern "C" void AP_CollectionCancel()
{
	reviewName.clear();
	reviewTracks.clear();
}

extern "C" const char *AP_CollectionReviewName()
{
	return reviewTracks.empty() ? nullptr : reviewName.c_str();
}

extern "C" const AP_CollectionRow *AP_CollectionReviewTrack(int row)
{
	return row >= 0 && (size_t)row < reviewTracks.size() ? &reviewTracks[row].row : nullptr;
}

extern "C" const char *AP_CollectionReviewFiles(int row)
{
	return AP_CollectionReviewTrack(row) ? reviewTracks[row].files.c_str() : nullptr;
}

extern "C" int AP_CollectionReview(const char *data, size_t length, const CustomTrackLibrary *library)
{
	AP_CollectionCancel();
	const char *bad = "Expected one version 1 collection with exact track references.";
	if (!collectionOpen || !library) return CollectionFail("Open Collections first.");
	if (collectionList.size() >= kCollectionLimit) return CollectionFail("16 collections saved.");
	if (!data || !length || length > AP_COLLECTION_SHARE_MAX || std::memchr(data, 0, length))
		return CollectionFail(bad);
	try
	{
		// Reject duplicate keys before the JSON library can collapse them.
		// Only the envelope, its tracks array and flat track objects are legal.
		std::set<std::string> keys[3];
		using Event = CollectionJson::parse_event_t;
		auto check = [&](int depth, Event event, CollectionJson &value) {
			if (event == Event::object_start && (depth == 0 || depth == 2)) keys[depth].clear();
			else if (event == Event::object_start || (event == Event::array_start && depth != 1) ||
			         (event == Event::key && !keys[depth - 1].insert(value.get<std::string>()).second))
				throw std::invalid_argument(bad);
			return true;
		};
		const auto doc = CollectionJson::parse(data, data + length, check);
		if (doc.size() != 3 || !doc.at("version").is_number_integer() || doc.at("version") != 1 ||
		    !CollectionGroupValid(doc, true)) return CollectionFail(bad);
		for (const auto &group : collectionList)
			if (group["name"] == doc["name"]) return CollectionFail("That name is in use.");

		// Keep the incoming order and labels. Compare only exact files and
		// revision, so a similarly named installation cannot silently replace it.
		const auto inventory = CollectionInventory(library);
		for (const auto &track : doc["tracks"])
		{
			CollectionChoice c{};
			c.files = track["files"].get<std::string>();
			CopyText(c.row.title, sizeof c.row.title, track["title"].get<std::string>());
			CopyText(c.row.revision, sizeof c.row.revision, track["revision"].get<std::string>());
			c.row.picked = c.row.missing = 1;
			for (const auto &local : inventory)
				if (local.files == c.files && !std::strcmp(local.row.revision, c.row.revision))
				{
					c.row.missing = 0;
					c.row.missingRelic = local.row.missingRelic;
					break;
				}
			reviewTracks.push_back(c);
		}
		reviewName = doc["name"].get<std::string>();
		return (int)reviewTracks.size();
	}
	catch (const std::exception &) { AP_CollectionCancel(); return CollectionFail(bad); }
}

extern "C" int AP_CollectionAccept()
{
	if (reviewTracks.empty()) return CollectionFail("Review a collection first.");
	return CollectionCommit(-1, reviewName, reviewTracks);
}

// Keep exchange files separate from the local collections.json store.
// Never use a collection name, title or revision as a path component.
static bool CollectionPlain(const fs::path &path, bool directory)
{
#ifdef _WIN32
	const auto attributes = GetFileAttributesW(path.c_str());
	if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
#endif
	std::error_code ec;
	const auto status = fs::symlink_status(path, ec);
	return !ec && (directory ? fs::is_directory(status) : fs::is_regular_file(status));
}

static bool CollectionFolder(fs::path &dir, bool create)
{
	if (!collectionOpen || SoloRootIsLink()) return false;
	dir = fs::u8path(SoloPath("collections"));
	for (const auto &path : {dir.parent_path(), dir})
	{
		std::error_code ec;
		if (create) fs::create_directory(path, ec);
		if (ec || !CollectionPlain(path, true)) return false;
	}
	return true;
}

extern "C" int AP_CollectionFiles()
{
	AP_CollectionCancel();
	collectionFiles.clear();
	const char *bad = "Cannot open solo/collections. Check folder permissions.";
	try
	{
		fs::path dir;
		if (!CollectionFolder(dir, true)) return CollectionFail(bad);
		std::vector<std::string> names;
		std::error_code ec;
		int visited = 0;
		for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
		{
			if (++visited > 512) return CollectionFail("Keep at most 512 files in solo/collections.");
			const auto &path = it->path();
			const auto name = path.filename().u8string();
			if (name.size() <= 5 || name[0] == '.' || name.find_first_of("\\/:") != std::string::npos ||
			    !CollectionText(name, 255) || !CollectionPlain(path, false)) continue;
			const auto suffix = name.substr(name.size()-5);
			if (suffix == ".json" || suffix == ".JSON") names.push_back(name);
		}
		if (ec) return CollectionFail(bad);
		std::sort(names.begin(), names.end());
		collectionFiles.swap(names);
		return (int)collectionFiles.size();
	}
	catch (const std::exception &) { return CollectionFail(bad); }
}

extern "C" const char *AP_CollectionFileName(int file)
{
	return file >= 0 && (size_t)file < collectionFiles.size() ? collectionFiles[file].c_str() : nullptr;
}

extern "C" int AP_CollectionReviewFile(int file, const CustomTrackLibrary *library)
{
	AP_CollectionCancel();
	const char *bad = "Choose a regular JSON file up to 256 KB in solo/collections.";
	try
	{
		fs::path dir;
		const char *name = AP_CollectionFileName(file);
		if (!name || !CollectionFolder(dir, false)) return CollectionFail(bad);
		const auto path = dir / fs::u8path(name);
		if (!CollectionPlain(path, false)) return CollectionFail(bad);
		const auto data = ReadSmallPlainFile(path, AP_COLLECTION_SHARE_MAX);
		if (data.empty()) return CollectionFail(bad);
		return AP_CollectionReview(data.data(), data.size(), library);
	}
	catch (const std::exception &) { return CollectionFail(bad); }
}

extern "C" int AP_CollectionShareFile(int index, char *out, size_t capacity)
{
	const char *bad = "Cannot export. Check solo/collections and free space.";
	try
	{
		const int length = AP_CollectionShare(index, nullptr, 0);
		if (length < 0) return -1;
		std::string data((size_t)length, '\0');
		if (AP_CollectionShare(index, data.data(), data.size()) != length) return -1;
		fs::path dir;
		if (!out || !CollectionFolder(dir, true)) return CollectionFail(bad);
		for (int i = 1; i <= 512; ++i)
		{
			char name[40];
			std::snprintf(name, sizeof name, "list-%03d.json", i);
			const std::string relative = std::string("solo/collections/") + name;
			if (relative.size() >= capacity) return CollectionFail(bad);
			const auto path = dir / name;
			std::error_code ec;
			if (fs::exists(fs::symlink_status(path, ec))) continue;
			const int wrote = WriteNewFile(path, data);
			if (wrote < 0) fs::remove(path, ec);
			if (wrote != 1) return CollectionFail(bad);
			CopyText(out, capacity, relative);
			return 1;
		}
		return CollectionFail("Move older exports out of solo/collections.");
	}
	catch (const std::exception &) { return CollectionFail(bad); }
}

extern "C" int AP_CollectionExport(int index, int solo)
{
	if (!AP_CollectionSize(index)) return 0;
	auto request = collectionList[index];
	request["solo"] = solo != 0;
	const auto targets = CollectionJson(AP_CORTEX_RELIC_TARGETS.time);
	return StartTrackPublication({"export-ready-yaml", targets.dump(), "--assets", AssetsDir(),
	                              "--collection", request.dump()}, JOB_SAVE_ROOM_YAML) ? 1 : 0;
}
