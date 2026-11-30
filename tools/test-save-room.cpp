// g++ -std=c++17 -Iap/vendor/json/include tools/test-save-room.cpp ap/ap_save_room.cpp -o /tmp/test-save-room
#include "../ap/ap_save_room.h"
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

// Run with a fresh temporary directory; the retail card remains untouched.
int main()
{
    char directoryName[] = "/tmp/ctr-save-room-test-XXXXXX";
    assert(mkdtemp(directoryName));
    const std::filesystem::path directory = directoryName;
    const auto settings = directory / "BASCUS-94426-SLOTS.ap.json";
    const char *id = "0123456789abcdef";
    assert(!std::filesystem::exists(settings));
    assert(AP_SaveRoom_Init(directoryName, "host:123", "Alice", "secret"));
    APSaveRoom room{};
    assert(AP_SaveRoom_Read(0, &room) && room.kind == AP_SAVE_ROOM_HOSTED);
    assert(std::string(room.password) == "secret");
    for (int i = 1; i < 4; ++i)
        assert(AP_SaveRoom_Read(i, &room) && room.kind == AP_SAVE_ROOM_NONE);
    char label[256];
    AP_SaveRoom_Describe(0, label, sizeof label);
    assert(std::string(label) == "Online: Alice @ host:123");
    assert(AP_SaveRoom_SetShowAddress(0));
    AP_SaveRoom_Describe(0, label, sizeof label);
    assert(std::string(label) == "Online: Alice");

    const int rows[] = {1, 2};
    const int repeated[] = {1, 1};
    const char *players[] = {"One", "Two"};
    assert(!AP_SaveRoom_BindSoloMany(repeated, players, 2, id));
    assert(AP_SaveRoom_CountSolo(id) == 0);
    assert(AP_SaveRoom_BindSoloMany(rows, players, 2, id));
    assert(AP_SaveRoom_Init(directoryName, "different", "ignored", ""));
    assert(AP_SaveRoom_FindSolo(id, "Two") == 2 && AP_SaveRoom_CountSolo(id) == 2);
    assert(AP_SaveRoom_Read(0, &room) && std::string(room.server) == "host:123");
    assert(!AP_SaveRoom_ShowAddress());
    room = {};
    assert(AP_SaveRoom_Write(1, &room) && AP_SaveRoom_CountSolo(id) == 1);
    assert(AP_SaveRoom_RequestPlay(2));
    assert(AP_SaveRoom_TakePlayRequest() == 2 && AP_SaveRoom_TakePlayRequest() < 0);
    char fingerprint[17];
    AP_SaveRoom_Fingerprint("a", 1, fingerprint);
    assert(std::string(fingerprint) == "af63dc4c8601ec8c");

    // Reject stale writes from this client even if the other writer's changed
    // file is valid; preserve corrupt and unsupported files for recovery.
    std::ofstream(settings, std::ios::app) << "\n";
    assert(!AP_SaveRoom_Write(0, &room));
    assert(AP_SaveRoom_Init(directoryName, "", "", ""));
    std::ofstream(settings) << "{broken";
    assert(!AP_SaveRoom_Init(directoryName, "host", "Bob", ""));
    assert(!AP_SaveRoom_Read(0, &room));
    assert(!AP_SaveRoom_Write(0, &room));
    assert(AP_SaveRoom_CountSolo(id) == -1);
    assert(std::filesystem::file_size(settings) == 7);
    std::filesystem::remove_all(directory);
}
