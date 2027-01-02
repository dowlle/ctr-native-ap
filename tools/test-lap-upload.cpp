#include "ap_lap_upload_http.h"
#include "ap_lap_upload_pack.h"

#include <cassert>
#include <fstream>
#include <iostream>

using namespace ap_lap_upload;

static std::vector<unsigned char> Recording(unsigned first, unsigned count = 1, unsigned revision = 1,
                                           unsigned clean = 1, const char *driver = "Test Driver",
                                           unsigned trackKind = AP_NAVREC_TRACK_NONAV, unsigned shortcutTier = 0)
{
	AP_NavRecMeta meta{};
	meta.clientVersion = "v0.3.0-test";
	meta.driverName = driver;
	meta.trackKind = trackKind;
	meta.shortcutTier = shortcutTier;
	meta.identityKind = AP_NAVREC_IDENTITY_CUSTOM;
	meta.trackUuid[0] = 0x12;
	meta.navRevision = revision;
	AP_NavRecLapInfo laps[3]{};
	AP_NavRecNode nodes[3][40]{};
	unsigned stamps[3][40]{};
	const AP_NavRecNode *nodePtrs[] = {nodes[0], nodes[1], nodes[2]};
	const unsigned *stampPtrs[] = {stamps[0], stamps[1], stamps[2]};
	for (unsigned i = 0; i < count; ++i)
	{
		laps[i] = {40, 400, 400, static_cast<unsigned char>(clean), AP_NAVREC_SHORTCUT_UNKNOWN, 0, 0, 0};
		for (unsigned n = 0; n < 40; ++n)
		{
			double angle = n * 6.283185307179586 / 40;
			double radius = 800 + 5 * (first + i);
			nodes[i][n].posX = std::lround(std::cos(angle) * radius);
			nodes[i][n].posZ = std::lround(std::sin(angle) * radius);
			nodes[i][n].pathChangeOpcode = AP_NAVREC_NO_LANE_CHANGE;
			nodes[i][n].goBackCount = n / 10;
			stamps[i][n] = n * 10;
		}
	}
	std::vector<unsigned char> wire(AP_NavRecFormat_SizeForMeta(&meta, laps, count));
	assert(AP_NavRecFormat_Write(wire.data(), wire.size(), &meta, laps, count, nodePtrs, stampPtrs, nullptr) == AP_NAVREC_OK);
	return wire;
}

int main(int argc, char **argv)
{
	LapSet pack;
	assert(!pack.AddRecording(Recording(0, 3)));
	assert(pack.body[4] == 3 && pack.driver == "Test Driver");
	assert(pack.Confirmation(false).find("Test Driver") != std::string::npos);
	assert(pack.Confirmation(true).find("Test Driver") == std::string::npos);
	assert(pack.Confirmation(true).find("will be sent") != std::string::npos);
	assert(pack.Confirmation(true).find("may become public") != std::string::npos);
	if (argc == 4)
	{
		const auto timeout = std::string(argv[3]) == "short" ? std::chrono::milliseconds(350) : std::chrono::seconds(15);
		const std::string mode(argv[3]);
		std::cout << Post({argv[1], argv[2], mode == "relic", mode == "logic"}, std::string(64, 'a'), pack.body, timeout) << '\n';
		return 0;
	}
	if (argc == 2)
	{
		std::ofstream file(argv[1], std::ios::binary);
		file.write(reinterpret_cast<const char *>(pack.body.data()), pack.body.size());
		assert(file);
	}
	assert(!pack.AddRecording(Recording(3, 3)));
	assert(!pack.AddRecording(Recording(6)));
	assert(pack.body[4] == 7 && pack.AddRecording(Recording(7)));
	LapSet suspect;
	assert(!suspect.AddRecording(Recording(0)));
	assert(suspect.AddRecording(Recording(0)));
	assert(suspect.AddRecording(Recording(1, 1, 2)));
	assert(suspect.AddRecording(Recording(1, 1, 1, 0)));
	assert(suspect.AddRecording(Recording(1, 1, 1, 1, "Other Driver")));
	assert(suspect.AddRecording(Recording(1, 1, 1, 1, "Test Driver", 2)));
	assert(suspect.AddRecording(Recording(1, 1, 1, 1, "Test Driver", 1, 4)));
	auto corrupted = Recording(1);
	corrupted.back() ^= 1;
	assert(suspect.AddRecording(corrupted));
	assert(suspect.body[4] == 1);
	std::cout << "10 lap package cases passed\n";
	return 0;
}
