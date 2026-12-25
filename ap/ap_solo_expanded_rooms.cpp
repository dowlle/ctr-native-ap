// Deleting a solo room on an Expanded host. Its save slots are Expanded's own,
// so the only question here is whether one of them still plays the room.
#include "ap_save_room.h"
#include "ap_solo_logic.hpp"
#include <filesystem>
#include <string>

namespace fs = std::filesystem;
static fs::path s_rooms;

extern "C" void AP_SaveRoom_SetSoloRoot(const char *roomsDirectory)
{
	s_rooms = fs::u8path(roomsDirectory ? roomsDirectory : "");
}

extern "C" int AP_SaveRoom_DeleteUnlinkedSolo(const char *roomId)
{
	if (s_rooms.empty() || !roomId || !AP_SoloRoomIdValid(roomId) || AP_SaveRoom_FindSolo(roomId, nullptr) >= 0)
		return 0;
	try
	{
		const auto folder = s_rooms / roomId;
		// The lock is there while a server runs this room, also one of another game window.
		if (!fs::is_directory(fs::symlink_status(folder)) || fs::exists(folder / "session.lock"))
			return 0;
		// Out of the list first, so a room half removed is never offered.
		auto removed = folder;
		removed += ".deleting";
		if (fs::exists(removed))
			return 0;
		fs::rename(folder, removed);
		fs::remove_all(removed);
		return 1;
	}
	catch (const std::exception &)
	{
		return 0;
	}
}
