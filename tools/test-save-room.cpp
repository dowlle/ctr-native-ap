// g++ -std=c++17 -Iap/vendor/json/include tools/test-save-room.cpp ap/ap_save_room.cpp -o /tmp/test-save-room
#include "../ap/ap_save_room.h"
#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

// Run with a fresh temporary directory; the retail card remains untouched.
int main()
{
    char directoryName[] = "/tmp/ctr-save-room-test-XXXXXX";
    assert(mkdtemp(directoryName));
    const std::filesystem::path directory = directoryName;
    const auto settings = directory / "BASCUS-94426-SLOTS.ap.json";
    const char *id = "0123456789abcdef";
    const auto rooms = directory / "rooms";
    std::filesystem::create_directories(rooms / id);
    AP_SaveRoom_SetSoloRoot(rooms.c_str());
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
    APSaveRoom choice{};
    assert(AP_SaveRoom_Read(2, &choice));
    assert(!choice.startAtBeach);
    choice.startAtBeach = 1;
    assert(AP_SaveRoom_Write(2, &choice));
    assert(AP_SaveRoom_Init(directoryName, "different", "ignored", ""));
    assert(AP_SaveRoom_Read(2, &choice) && choice.startAtBeach);
    assert(AP_SaveRoom_Read(1, &room) && !room.startAtBeach);
    choice.startAtBeach = 0;
    assert(AP_SaveRoom_Write(2, &choice));
    assert(AP_SaveRoom_Init(directoryName, "different", "ignored", ""));
    assert(AP_SaveRoom_Read(2, &choice) && !choice.startAtBeach);
    assert(!AP_SaveRoom_CanCommitBinding(0, &choice));
    assert(!AP_SaveRoom_CommitBinding(0, &choice));
    assert(AP_SaveRoom_Read(0, &room) && std::string(room.password)=="secret");
    std::strcpy(choice.player,"New local");
    std::strcpy(choice.seed,"new seed");
    assert(AP_SaveRoom_CanCommitBinding(3,&choice) && AP_SaveRoom_CommitBinding(3,&choice));
    assert(AP_SaveRoom_Read(3,&room) && std::string(room.seed)=="new seed");
    assert(AP_SaveRoom_CanCommitBinding(3,&choice)); // Reusing the chosen row is valid.
    choice={};
    assert(AP_SaveRoom_CommitBinding(3,&choice));
    assert(!AP_SaveRoom_ShowAddress());
    room = {};
    assert(AP_SaveRoom_Write(1, &room) && AP_SaveRoom_CountSolo(id) == 1);
    assert(!AP_SaveRoom_DeleteUnlinkedSolo(id));
    assert(AP_SaveRoom_RequestPlay(2));
    assert(AP_SaveRoom_TakePlayRequest() == 2 && AP_SaveRoom_TakePlayRequest() < 0);
    char fingerprint[17];
    AP_SaveRoom_Fingerprint("a", 1, fingerprint);
    assert(std::string(fingerprint) == "af63dc4c8601ec8c");
    assert(AP_SaveRoom_Write(2, &room));

    // Another game binds this seed between the delete prompt and acceptance.
    pid_t child = fork();
    assert(child >= 0);
    if (child == 0) _exit(AP_SaveRoom_BindSolo(3, id, "Three") ? 0 : 1);
    int status;
    assert(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(!AP_SaveRoom_DeleteUnlinkedSolo(id) && std::filesystem::exists(rooms / id));
    assert(AP_SaveRoom_Init(directoryName, "", "", "") && AP_SaveRoom_CountSolo(id) == 1);
    assert(AP_SaveRoom_Write(3, &room));
    std::ofstream(rooms / id / "session.lock") << "running";
    assert(!AP_SaveRoom_DeleteUnlinkedSolo(id));
    std::filesystem::remove(rooms / id / "session.lock");
    assert(AP_SaveRoom_DeleteUnlinkedSolo(id) && !std::filesystem::exists(rooms / id));
    assert(!AP_SaveRoom_BindSolo(3, id, "Three"));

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
