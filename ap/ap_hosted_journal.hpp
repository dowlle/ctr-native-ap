#ifndef CTR_AP_HOSTED_JOURNAL_HPP
#define CTR_AP_HOSTED_JOURNAL_HPP

#include "../include/platform/native_sha256.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>
#include <vector>

// An empty marker per outstanding location allows independent writes and
// acknowledgements without a read/modify/write race on a shared JSON file.
class APHostedJournal
{
public:
	void setCardDirectory(const char *directory)
	{
		clearBinding();
		cardDirectory_ = std::filesystem::u8path(directory);
	}
	void bind(const std::string &seed, const std::string &slot, int team, int player)
	{
		clearBinding();
		if (seed.empty() || slot.empty() || player <= 0)
			return;
		const std::string identity = std::to_string(seed.size()) + ":" + seed +
		    std::to_string(slot.size()) + ":" + slot + ":" + std::to_string(team) + ":" + std::to_string(player);
		NativeSha256Ctx hash;
		unsigned char digest[32];
		char hex[65];
		NativeSha256_Init(&hash);
		NativeSha256_Update(&hash, reinterpret_cast<const unsigned char *>(identity.data()), identity.size());
		NativeSha256_Final(&hash, digest);
		NativeSha256_ToHex(digest, hex);
		dir_ = cardDirectory_ / "ap-pending-checks" / hex;
	}

	void clearBinding()
	{
		dir_.clear();
		known_.clear();
		scanned_ = false;
	}
	bool active() const { return !dir_.empty(); }

	bool record(int64_t code)
	{
		if (!active())
			return true;
		// Track even a failed attempt. A failed close can still leave a marker.
		if (scanned_) known_.insert(code);
		// Keep the write-before-send contract. In the steady state the
		// directory exists, so avoid a separate filesystem probe per check.
		const auto path = dir_ / std::to_string(code);
		const auto mode = std::ios::app | std::ios::binary;
		std::ofstream marker(path, mode);
		if (!marker.is_open())
		{
			std::error_code error;
			std::filesystem::create_directories(dir_, error);
			if (error)
				return false;
			marker.open(path, mode);
		}
		marker.close();
		return marker.good();
	}

	bool acknowledge(int64_t code)
	{
		// A release or collect may acknowledge thousands of locations that
		// this client never sent. Only skip lookups after a complete scan.
		if (!active() || (scanned_ && !known_.count(code)))
			return true;
		std::error_code error;
		std::filesystem::remove(dir_ / std::to_string(code), error);
		if (!error) known_.erase(code);
		return !error;
	}

	bool outstanding(std::vector<int64_t> &codes)
	{
		if (!active())
			return true;
		known_.clear();
		scanned_ = false;
		std::error_code error;
		std::filesystem::directory_iterator it(dir_, error), end;
		if (error == std::errc::no_such_file_or_directory)
		{
			scanned_ = true;
			return true;
		}
		while (!error && it != end)
		{
			const std::string name = it->path().filename().u8string();
			int64_t code = 0;
			const char *last = name.data() + name.size();
			const auto parsed = std::from_chars(name.data(), last, code);
			if (parsed.ec == std::errc{} && parsed.ptr == last && code > 0)
			{
				codes.push_back(code);
				known_.insert(code);
			}
			it.increment(error);
		}
		scanned_ = !error;
		return !error;
	}

private:
	std::set<int64_t> known_;
	bool scanned_ = false;
	std::filesystem::path cardDirectory_ = std::filesystem::path("memcards") / "slot0";
	std::filesystem::path dir_;
};

#endif
