#ifndef AP_LAP_UPLOAD_PACK_H
#define AP_LAP_UPLOAD_PACK_H

#include "ap_navrec_playback_logic.h"

#include <algorithm>
#include <cstring>
#include <array>
#include <string>
#include <vector>

namespace ap_lap_upload
{
inline constexpr size_t kMinLaps = 1;
inline constexpr size_t kMaxLaps = 7;
inline constexpr size_t kMaxRecordingBytes = AP_NAVREC_HEADER_BYTES_V3 + AP_NAVREC_TRAILER_BYTES +
	AP_NAVREC_MAX_LAPS * (AP_NAVREC_LAPDIR_BYTES + AP_NAVREC_MAX_NODES * (AP_NAVREC_NODE_BYTES + AP_NAVREC_STAMP_BYTES));

struct LapSet
{
	std::vector<unsigned char> body = {'C', 'T', 'L', '1', 0, 0, 0, 0};
	std::string driver;
	std::array<unsigned char, AP_NAVREC_TRACK_UUID_BYTES> track{};
	unsigned revision = 0;
	std::vector<std::vector<unsigned char>> payloads;

	std::string Confirmation(bool hideName) const
	{
		std::string text = "Send " + std::to_string(body[4]) + (body[4] == 1 ? " AI lap" : " AI laps");
		if (hideName)
			text += " to AP-Pie? The recording's driver name is hidden here, but it will be sent "
			        "and may become public. Cancel to review it with room details visible.";
		else
			text += " under the driver name \"" + driver + "\" to AP-Pie? "
			        "This name may become public. Use a nickname if you prefer.";
		return text + "\n\nOnly approved lap sets are public. On request we leave your laps out "
		              "of future sets. Published files stay in the history.";
	}

	const char *AddRecording(const std::vector<unsigned char> &recording, const char *credit = nullptr, int only = -1)
	{
		AP_NavRecFileInfo info;
		AP_NavRecNode nodes[AP_NAVREC_MAX_LAPS][AP_NAVREC_MAX_NODES];
		unsigned stamps[AP_NAVREC_MAX_LAPS][AP_NAVREC_MAX_NODES];
		if (recording.size() > kMaxRecordingBytes ||
		    AP_NavRecFormat_Read(recording.data(), recording.size(), &info, nodes, stamps) != AP_NAVREC_OK)
			return "Invalid AI lap recording.";
		if (info.identityKind != AP_NAVREC_IDENTITY_CUSTOM || !info.navRevision ||
		    std::all_of(std::begin(info.trackUuid), std::end(info.trackUuid), [](auto b) { return b == 0; }))
			return "Choose recordings from a custom track.";
		if (credit) {
			if (!*credit || std::strlen(credit) > AP_NAVREC_NAME_CHARS) return "Invalid credit.";
			std::strcpy(info.driverName, credit);
		}
		if (info.driverName[0] == '\0')
			return "Record with a driver name first.";
		if (info.shortcutTier > 3 || info.trackKind > AP_NAVREC_TRACK_NONAV)
			return "Invalid track or shortcut data.";
		if (body[4] == 0)
		{
			std::copy(std::begin(info.trackUuid), std::end(info.trackUuid), track.begin());
			revision = info.navRevision;
			driver = info.driverName;
		}
		else if (!std::equal(track.begin(), track.end(), info.trackUuid) || revision != info.navRevision ||
		         driver != info.driverName)
			return "Use one track revision and driver name.";
		if (body[4] + info.lapCount > kMaxLaps)
			return "Choose at most seven laps.";

		char version[AP_NAVREC_CLIENTVER_FIELD + 1] = {};
		for (size_t i = 0; i < sizeof version - 1 && info.clientVersion[i]; ++i)
		{
			const char c = info.clientVersion[i];
			if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
			      c == '.' || c == '-' || c == '+' || c == '_'))
				return "Invalid recording version.";
			version[i] = c;
		}
		AP_NavRecMeta meta{};
		meta.levelId = info.levelId;
		meta.clientVersion = version;
		meta.driverName = driver.c_str();
		meta.characterId = info.characterId;
		meta.difficultyPreset = info.difficultyPreset;
		meta.shortcutTier = info.shortcutTier;
		meta.trackKind = info.trackKind;
		meta.identityKind = info.identityKind;
		std::copy(track.begin(), track.end(), meta.trackUuid);
		meta.navRevision = revision;

		for (unsigned i = 0; i < info.lapCount; ++i)
		{
			AP_NavRecLapInfo &lap = info.laps[i];
			if (only >= 0 && static_cast<int>(i) != only) continue;
			if (lap.clean != 1 || lap.shortcut > AP_NAVREC_SHORTCUT_UNKNOWN ||
			    lap.shortcut == AP_NAVREC_SHORTCUT_YES || lap.lapFrames < 16 || lap.lapFrames > 9000 ||
			    lap.sampleCount != lap.lapFrames || stamps[i][lap.nodeCount - 1] >= lap.lapFrames ||
			    !AP_NavRecFormat_LapClosed(nodes[i], lap.nodeCount) ||
			    AP_NavRecSeam_Process(nodes[i], lap.nodeCount, 0, nullptr) != AP_NAVREC_SEAM_SMOOTH)
				return "A lap is dirty, incomplete or ineligible.";

			// Forward the known fields only. Discard original paths, reserved
			// bytes, padding and hidden bytes in the text fields.
			lap.laneHint = 0;
			const AP_NavRecNode *nodeData[] = {nodes[i]};
			const unsigned *stampData[] = {stamps[i]};
			std::vector<unsigned char> wire(AP_NavRecFormat_SizeForMeta(&meta, &lap, 1));
			if (AP_NavRecFormat_Write(wire.data(), wire.size(), &meta, &lap, 1, nodeData, stampData, nullptr) != AP_NAVREC_OK)
				return "Could not package the selected lap.";
			std::vector<unsigned char> payload(wire.begin() + AP_NAVREC_HEADER_BYTES_V3 + AP_NAVREC_LAPDIR_BYTES,
			                                   wire.end() - AP_NAVREC_TRAILER_BYTES);
			if (std::find(payloads.begin(), payloads.end(), payload) != payloads.end())
				return "Remove duplicate laps.";
			payloads.push_back(std::move(payload));
			const size_t offset = body.size();
			body.resize(offset + 4);
			AP_NavRecFormat_PutU32(body.data() + offset, wire.size());
			body.insert(body.end(), wire.begin(), wire.end());
			++body[4];
		}
		return nullptr;
	}
};
}

#endif
