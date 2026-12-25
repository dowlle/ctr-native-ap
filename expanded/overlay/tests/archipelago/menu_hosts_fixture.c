// Doubles for Play Solo: one preset, one room with a player "Solo", and jobs
// that finish on the next frame.
#include <ap_solo.h>
#include <ap_net.h>
#include <platform/archipelago_solo.h>
#include "kart_library_fixture.c"

static struct
{
	int job, rooms, generated, started, left, deleted, slot, unreadable;
	bool noRuntime, blocked;
	int racers, skins, pickedRacers, pickedSkins, shortage, minTracks, tracks;
	char name[64], room[20];
	enum ArchipelagoSoloState host;
} solo = {.slot = -1};

static int SoloJob(void) { solo.job = AP_SOLO_JOB_DONE; return 1; }
int AP_Solo_OfferCharacter(const char *id, const char *name, int base, int engine, const char *parent)
{
	if (base != NITROS_OXIDE || engine != SPEED) { return 0; }
	if (parent && !strcmp(parent, "custom") && !strcmp(id, "gold")) { ++solo.skins; }
	if (!parent && !strcmp(id, "custom") && !strcmp(name, "Pilot")) { ++solo.racers; }
	return 1;
}
int AP_Solo_OptionItemOnCount(int index) { return index == 0 ? solo.pickedRacers : index == 1 ? solo.pickedSkins : 0; }
int AP_Solo_PoolShortfall(int player, int count) { (void)player; (void)count; return solo.shortage; }
int ap_net_dial_blocked(void) { return 0; }
const char *AP_Solo_RuntimeProblem(void) { return solo.noRuntime ? "NO RUNTIME" : NULL; }
int AP_Solo_JobState(void) { return solo.job; }
const char *AP_Solo_JobPhase(void) { return ""; }
const char *AP_Solo_JobErrorText(void) { return ""; }
const char *AP_Solo_JobErrorOption(void) { return ""; }
const char *AP_Solo_JobResultRoom(void) { return "room1"; }
const char *AP_Solo_JobResultYaml(void) { return ""; }
void AP_Solo_JobCancel(void) { solo.job = AP_SOLO_JOB_IDLE; }
void AP_Solo_JobClear(void) { solo.job = AP_SOLO_JOB_IDLE; }
int AP_Solo_ListStart(void) { return SoloJob(); }
int AP_Solo_DescribeStart(const char *yaml) { (void)yaml; return SoloJob(); }
int AP_Solo_TracksStart(const char *yaml) { (void)yaml; return SoloJob(); }
int AP_Solo_ImportRoomStart(const char *path) { (void)path; return SoloJob(); }
int AP_Solo_ImportYamlStart(const char *path) { (void)path; return SoloJob(); }
int AP_Solo_RegenerateStart(const char *room) { (void)room; return SoloJob(); }
int AP_Solo_SaveRoomYamlStart(const char *yaml, const char *name, const char *preset, int options)
{
	(void)yaml; (void)name; (void)preset; (void)options;
	return SoloJob();
}
int AP_Solo_GenerateStart(const char *yaml, const char *name, const char *preset, int options)
{
	CTR_TEST_CHECK(!strcmp(yaml, "quick.yaml") && !strcmp(preset, "quick") && options, "generate the chosen preset with its options");
	snprintf(solo.name, sizeof(solo.name), "%s", name);
	solo.generated++;
	solo.rooms = 1;
	return SoloJob();
}
int AP_Solo_PlayersStart(int save, const char *const *yamls, const char *const *names, int count, int options)
{
	(void)save; (void)yamls; (void)names; (void)count; (void)options;
	return SoloJob();
}
int AP_Solo_PadPreviewStart(const char *const *yamls, const char *const *names, int count, const char *preset, int options)
{
	(void)yamls; (void)names; (void)count; (void)preset; (void)options;
	return SoloJob();
}
void AP_Solo_PadPreviewResult(int player, int count, char *out, size_t size) { (void)player; (void)count; snprintf(out, size, "PAD 1: CRASH COVE"); }
int AP_Solo_PoolPreviewStart(const char *const *yamls, const char *const *names, int count, const char *preset, int options)
{
	CTR_TEST_CHECK(options && !strcmp(yamls[0], "quick.yaml") && !strcmp(names[0], "Example"), "counts use the reviewed settings");
	CTR_TEST_CHECK(count == 1 ? !strcmp(preset, "quick") : (count == 2 && !strcmp(names[1], "Second")), "count for the selected players");
	return SoloJob();
}
void AP_Solo_PoolPreviewResult(int player, int count, char *out, size_t size)
{
	CTR_TEST_CHECK(player >= 0 && player < count, "count page is in range");
	snprintf(out, size, "Items %d", player ? 20 : 10);
}
int AP_Solo_RoomCount(void) { return solo.rooms; }
int AP_Solo_RoomGet(int index, struct APSoloRoomInfo *out)
{
	if (index < 0 || index >= solo.rooms) { return 0; }
	*out = (struct APSoloRoomInfo){.roomId = "room1", .slot = "Solo", .checksTotal = 10, .versionMatches = 1};
	return 1;
}
int AP_Solo_RoomDelete(const char *room) { (void)room; solo.deleted++; solo.rooms = 0; return 1; }
int AP_Solo_PreviewStart(const char *room) { (void)room; return 1; }
int AP_Solo_PreviewPoll(struct APSoloPreview *result) { memset(result, 0, sizeof(*result)); return 1; }
int AP_Solo_StartCount(void) { return 1; }
int AP_Solo_StartGet(int index, struct APSoloStartInfo *out)
{
	if (index) { return 0; }
	*out = (struct APSoloStartInfo){.label = "Quick", .path = "quick.yaml", .isPreset = 1, .presetId = "quick",
	                              .category = "Core", .length = "Short", .difficulty = "Easy", .detail = "Beat Oxide."};
	return 1;
}
int AP_Solo_OptionCount(void) { return solo.pickedSkins ? 2 : 1; }
int AP_Solo_OptionGet(int index, struct APSoloOptionInfo *out)
{
	if (index == 1 && solo.pickedSkins)
	{
		*out = (struct APSoloOptionInfo){.name = "skin_unlocks", .label = "Skins", .group = "Goal", .visible = 1};
		return 1;
	}
	if (index) { return 0; }
	*out = (struct APSoloOptionInfo){.name = "goal", .label = "Goal", .group = "Goal", .visible = 1, .blocked = solo.blocked};
	return 1;
}
void AP_Solo_OptionStep(int index, int direction) { (void)index; (void)direction; solo.blocked = false; }
const char *AP_Solo_OptionHelp(int index) { (void)index; return ""; }
int AP_Solo_OptionIndex(const char *name)
{
	if (solo.pickedSkins && !strcmp(name, "skin_unlocks")) { return 1; }
	return (solo.pickedRacers || solo.pickedSkins) && !strcmp(name, "custom_racers") ? 0 : -1;
}
int AP_Solo_OptionItemCount(int index) { (void)index; return 0; }
int AP_Solo_OptionItemGet(int index, int item, struct APSoloItemInfo *out) { (void)index; (void)item; (void)out; return 0; }
void AP_Solo_OptionItemToggle(int index, int item) { (void)index; (void)item; }
void AP_Solo_OptionItemStep(int index, int item, int direction) { (void)index; (void)item; (void)direction; }
void AP_Solo_OptionItemReset(int index, int item) { (void)index; (void)item; }
int AP_Solo_OptionsBlocked(void) { return solo.blocked ? 0 : -1; }
int AP_Solo_TrackCount(void) { return solo.tracks; }
int AP_Solo_TracksPicked(void) { return 0; }
int AP_Solo_TrackMinimum(void) { return solo.minTracks; }
int AP_Solo_TrackEligible(void) { return solo.tracks; }
int AP_Solo_TrackGet(int index, struct APSoloTrackInfo *out) { (void)index; (void)out; return 0; }
void AP_Solo_TrackCycle(int index) { (void)index; }
void AP_Solo_TracksClear(void) {}
void AP_Solo_TrackStepLaps(int index, int direction) { (void)index; (void)direction; }
int AP_Solo_TrackKeepLaps(int index) { (void)index; return 0; }
int AP_Solo_PickStart(int room) { (void)room; return 0; }
static int pickerResult;
int AP_Solo_PickTake(char *out, int size) { (void)out; (void)size; return pickerResult; }

bool ArchipelagoSolo_IsRoom(const char *address) { return !strncmp(address, "solo:", 5); }
void ArchipelagoSolo_Address(char address[AP_CARD_ADDRESS], const char *room) { snprintf(address, AP_CARD_ADDRESS, "solo:%s", room); }
int ArchipelagoSolo_UnreadableSlot(void) { return solo.unreadable ? 0 : -1; }
int ArchipelagoSolo_FindSlot(const char *room, const char *player) { (void)room; (void)player; return solo.slot; }
enum ArchipelagoSoloState ArchipelagoSolo_Start(const struct APProfile *profile, const char *password, struct ArchipelagoSoloEndpoint *endpoint)
{
	(void)password;
	snprintf(solo.room, sizeof(solo.room), "%s", profile->address + 5);
	solo.started++;
	*endpoint = (struct ArchipelagoSoloEndpoint){.uri = "ws://127.0.0.1:5000", .player = "Solo"};
	return solo.host;
}
const char *ArchipelagoSolo_Error(void) { return "SOLO FAILED"; }
void ArchipelagoSolo_Leave(void) { solo.left++; }

// Doubles for room links.
#include <platform/archipelago_link.h>
static char linkAddress[AP_CARD_ADDRESS], linkPlayer[AP_CARD_PLAYER];
bool ArchipelagoLink_Waiting(void) { return *linkAddress != 0; }
bool ArchipelagoLink_Take(char address[AP_CARD_ADDRESS], char player[AP_CARD_PLAYER])
{
	strcpy(address, linkAddress);
	strcpy(player, linkPlayer);
	*linkAddress = 0;
	return true;
}
bool ArchipelagoLink_SameServer(const char *a, const char *b) { return !strcmp(a, b); }
bool ArchipelagoLink_SameHost(const char *a, const char *b) { return strcspn(a, ":") == strcspn(b, ":") && !strncmp(a, b, strcspn(a, ":")); }
void ArchipelagoLink_NoteRoom(const char *address, const char *player) { (void)address; (void)player; }
