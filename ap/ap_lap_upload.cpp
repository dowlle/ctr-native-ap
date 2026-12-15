#include "ap_lap_upload.h"
#include "ap_lap_upload_http.h"
#include "ap_lap_upload_pack.h"

#include <SDL3/SDL.h>
#include <openssl/rand.h>

#include <atomic>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>

namespace
{
using namespace ap_lap_upload;
constexpr Endpoint kEndpoint = {"ap-pie.com", "443"};

struct Upload
{
	std::mutex mutex;
	std::vector<std::string> files;
	std::string pickerDirectory;
	bool picking = false;
	bool abandoned = false;
	bool selected = false;
	std::atomic<bool> sending{false};
	std::atomic<const char *> status{"Select 1 to 7 clean custom-track laps."};
};

Upload &State()
{
	// The SDL dialog and network callbacks can still be returning at exit.
	static Upload *state = new Upload;
	return *state;
}

void SDLCALL Picked(void *, const char *const *files, int)
{
	Upload &state = State();
	std::lock_guard<std::mutex> lock(state.mutex);
	state.picking = false;
	if (state.abandoned)
	{
		state.abandoned = false;
		return;
	}
	if (!files || !files[0])
	{
		state.status = files ? "Selection canceled." : "Could not open the recording picker.";
		return;
	}
	try
	{
		for (; *files && state.files.size() <= kMaxLaps; ++files)
			state.files.emplace_back(*files);
		state.selected = true;
	}
	catch (const std::exception &)
	{
		state.files.clear();
		state.status = "Could not read the chosen files.";
	}
}

bool ReadRecording(const std::string &path, std::vector<unsigned char> &recording)
{
	SDL_PathInfo info;
	if (!SDL_GetPathInfo(path.c_str(), &info) || info.type != SDL_PATHTYPE_FILE ||
	    !info.size || info.size > kMaxRecordingBytes)
		return false;
	recording.resize(static_cast<size_t>(info.size));
	SDL_IOStream *file = SDL_IOFromFile(path.c_str(), "rb");
	if (!file)
		return false;
	unsigned char extra;
	const bool ok = SDL_ReadIO(file, recording.data(), recording.size()) == recording.size() &&
	                SDL_ReadIO(file, &extra, 1) == 0 && SDL_GetIOStatus(file) == SDL_IO_STATUS_EOF;
	SDL_CloseIO(file);
	return ok;
}

bool UploadKey(std::string &key)
{
	char saved[65];
	auto loaded = NativeLapUpload_Key(nullptr, saved);
	if (loaded == NATIVE_LAP_KEY_MISSING)
	{
		unsigned char random[32];
		if (RAND_bytes(random, sizeof random) != 1)
			return false;
		char encoded[65];
		constexpr char hex[] = "0123456789abcdef";
		for (size_t i = 0; i < sizeof random; ++i)
		{
			encoded[2 * i] = hex[random[i] >> 4];
			encoded[2 * i + 1] = hex[random[i] & 15];
		}
		encoded[64] = '\0';
		loaded = NativeLapUpload_Key(encoded, saved);
	}
	if (loaded != NATIVE_LAP_KEY_READY)
		return false;
	key = saved;
	return true;
}

bool Confirm(const LapSet &set)
{
	char message[512];
	std::snprintf(message, sizeof message,
		"Send %u AI laps under the driver name \"%s\" to AP-Pie? Use a nickname if you prefer.\n\n"
		"Only approved lap sets are public. The driver name is public if included. "
		"On request we leave your laps out of future sets. Published files stay in the history.",
		static_cast<unsigned>(set.body[4]), set.driver.c_str());
	const SDL_MessageBoxButtonData buttons[] = {
		{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Cancel"},
		{0, 1, "Upload"},
	};
	const SDL_MessageBoxData dialog = {SDL_MESSAGEBOX_INFORMATION, SDL_GetKeyboardFocus(), "Upload AI Laps",
		message, 2, buttons, nullptr};
	int choice = 0;
	return SDL_ShowMessageBox(&dialog, &choice) && choice == 1;
}

const char *StatusFor(int status)
{
	if (status == 200 || status == 201)
		return "Laps queued for review.";
	if (status == 429)
		return "Upload limit reached. Try again later.";
	if (status == 0 || status == 404 || status >= 500)
		return "AP-Pie unavailable. Try again later.";
	if (status == 409)
		return "AP-Pie refused duplicate laps.";
	return "AP-Pie refused the selected laps.";
}
}

bool AP_ContributionKey(std::string &key) { return UploadKey(key); }

void AP_LapUpload_Pick(void)
{
	Upload &state = State();
	{
		std::lock_guard<std::mutex> lock(state.mutex);
		if (state.picking || state.selected || state.sending)
			return;
		state.picking = true;
		state.status = "Choose AI lap recording files.";
	}
	static const SDL_DialogFileFilter filters[] = {{"AI lap recordings", "navlap"}};
	std::error_code error;
	const auto directory = std::filesystem::absolute("ap-navpaths", error);
	state.pickerDirectory = (directory / "").make_preferred().u8string();
	SDL_ShowOpenFileDialog(Picked, nullptr, SDL_GetKeyboardFocus(), filters, 1,
		error ? nullptr : state.pickerDirectory.c_str(), true);
}

void AP_LapUpload_AbandonSelection(void)
{
	Upload &state = State();
	std::lock_guard<std::mutex> lock(state.mutex);
	if (state.picking || state.selected)
		state.status = "Selection canceled.";
	state.abandoned = state.picking;
	state.selected = false;
	state.files.clear();
}

const char *AP_LapUpload_Status(void)
{
	return State().status.load();
}

bool AP_LapUpload_Frame(void)
{
	Upload &state = State();
	std::vector<std::string> files;
	{
		std::lock_guard<std::mutex> lock(state.mutex);
		if (!state.selected)
			return false;
		state.selected = false;
		files.swap(state.files);
	}
	if (files.size() > kMaxLaps)
	{
		state.status = "Choose at most seven recordings.";
		return true;
	}
	try
	{
		LapSet set;
		for (const auto &path : files)
		{
			std::vector<unsigned char> recording;
			auto error = ReadRecording(path, recording) ? set.AddRecording(recording) : "Could not read the recording.";
			if (error)
			{
				state.status = error;
				return true;
			}
		}
		if (set.body[4] < kMinLaps)
		{
			state.status = "Choose at least one lap.";
			return true;
		}
		if (!Confirm(set))
		{
			state.status = "Upload canceled.";
			return true;
		}
		std::string key;
		if (!UploadKey(key))
		{
			state.status = "Could not load or save the upload key.";
			return true;
		}
		state.status = "Uploading laps...";
		state.sending = true;
		std::thread([key = std::move(key), body = std::move(set.body)] {
			try
			{
				State().status = StatusFor(Post(kEndpoint, key, body));
			}
			catch (const std::exception &)
			{
				State().status = StatusFor(0);
			}
			State().sending = false;
		}).detach();
	}
	catch (const std::exception &)
	{
		state.status = "Could not prepare the upload.";
		state.sending = false;
	}
	return true;
}
