// Included from ap_solo.cpp. Only the worker touches manifests and file data.
// The connected room's own preflight remains authoritative.
namespace {
std::future<APSoloPreview> s_previewFuture;
#ifdef CTR_CUSTOM_PACKAGES
APSoloPreview PreviewFiles(const fs::path &rooms, const std::string &id, const std::string &assets)
{
	APSoloPreview unknown = {};
	unknown.count = -1;
	const auto folder = rooms / id;
	std::error_code ec;
	if (!fs::is_directory(fs::symlink_status(rooms, ec)) ||
	    !fs::is_directory(fs::symlink_status(folder, ec))) return unknown;
	auto meta = nlohmann::json::parse(ReadSmallPlainFile(folder / "room.json", 4u*1024*1024), nullptr, false);
	if (!meta.is_object() || AP_SoloJsonString(meta,"room_id") != id || AP_SoloJsonString(meta,"origin") != "generated" ||
	    !meta.contains("custom_tracks") || !meta["custom_tracks"].is_array() ||
	    meta["custom_tracks"].size() > AP_SOLO_PREVIEW_MAX) return unknown;
	APSoloPreview result = {};
	struct Pairs {
		std::set<std::string> wanted, verified;
		static std::string key(const CustomPackageManifest &m) { return std::string(m.version)+"|"+PairPinsKey(m); }
	} pairs;
	std::vector<std::pair<std::string,std::string>> keys;
	for (const auto &t : meta["custom_tracks"])
	{
		if (!t.is_object()) return unknown;
		auto require = [&](const char *files, const char *version) -> std::string {
			std::string lev, vrm, rev = AP_SoloJsonString(t,version);
			uint64_t lb=0, vb=0;
			if (rev.empty() || !t.contains(files) ||
			    !AP_SoloDescriptorPins(nlohmann::json{{"files",t[files]}},lev,lb,vrm,vb)) return {};
			const std::string key = rev+"|"+lev+"|"+std::to_string(lb)+"|"+vrm+"|"+std::to_string(vb);
			pairs.wanted.insert(key);
			return key;
		};
		const auto main = require("files","revision");
		const auto relic = require("relic_files","relic_revision");
		if (main.empty() || (t.contains("relic_files") && relic.empty())) return unknown;
		keys.emplace_back(main,relic);
		auto name = AP_SoloJsonString(t,"display_name");
		if (name.empty()) name = AP_SoloJsonString(t,"content_id");
		for (char &c : name) if ((unsigned char)c < 32 || (unsigned char)c > 126) c = ' ';
		auto &row = result.rows[result.count++];
		std::snprintf(row.name,sizeof row.name,"%s",name.empty() ? "Custom track" : name.c_str());
	}
	const auto store = fs::u8path(assets) / "tracks/packages";
	char error[256] = {};
	if (!keys.empty() && (assets.empty() || !CustomPackage_ScanStoreMatching(store.u8string().c_str(),
	    [](const char *,const CustomPackageManifest *m,void *ctx)->int {
		    auto &p = *static_cast<Pairs *>(ctx);
		    return m && p.wanted.count(Pairs::key(*m));
	    },
	    [](const CustomPackageStoreEntry *entry,void *ctx) {
		    if (entry->verified) static_cast<Pairs *>(ctx)->verified.insert(Pairs::key(entry->manifest));
	    }, &pairs,error,sizeof error))) return unknown;
	for (int i=0;i<result.count;i++)
	{
		auto &row=result.rows[i];
		row.mainMissing=!pairs.verified.count(keys[i].first);
		row.relicMissing=!keys[i].second.empty() && !pairs.verified.count(keys[i].second);
		if (!row.mainMissing && !row.relicMissing) result.verified++;
	}
	std::stable_partition(result.rows,result.rows+result.count,
	    [](const APSoloPreviewRow &r){return r.mainMissing || r.relicMissing;});
	return result;
}
#endif
}
extern "C" int AP_Solo_PreviewStart(const char *roomId)
{
#ifdef CTR_CUSTOM_PACKAGES
	try {
		if (!roomId || !AP_SoloRoomIdValid(roomId) || SoloRootIsLink()) return 0;
		if (s_previewFuture.valid()) {
			if (s_previewFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return 0;
			s_previewFuture = {};
		}
		s_previewFuture = std::async(std::launch::async,PreviewFiles,fs::u8path(SoloPath("rooms")),std::string(roomId),AssetsDir());
		return 1;
	} catch (...) { return 0; }
#elif defined(CTR_EXPANDED_AP)
	try {
		if (!roomId || !AP_SoloRoomIdValid(roomId) || SoloRootIsLink()) return 0;
		if (s_previewFuture.valid() && s_previewFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return 0;
		std::vector<APSoloHostTrack> tracks((size_t)std::max(0, AP_Solo_HostTracks(nullptr, 0)));
		if (!tracks.empty()) tracks.resize((size_t)std::max(0, AP_Solo_HostTracks(tracks.data(), (int)tracks.size())));
		s_previewFuture = std::async(std::launch::async, PreviewLibrary, fs::u8path(SoloPath("rooms/" + std::string(roomId))), std::move(tracks));
		return 1;
	} catch (...) { return 0; }
#else
	(void)roomId;
	return 0;
#endif
}
extern "C" int AP_Solo_PreviewPoll(APSoloPreview *result)
{
	try {
		if (!result || !s_previewFuture.valid()) return -1;
		if (s_previewFuture.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return 0;
		*result = s_previewFuture.get();
		return result->count < 0 ? -1 : 1;
	} catch (...) { return -1; }
}
