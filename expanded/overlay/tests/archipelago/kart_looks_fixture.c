// The active racer has been limited to zero Boost and timed slides. Its
// skin uses another racer's model base and asks for a maxed engine.
#include <character_defaults.h>
#include <character_reference.h>

static void select_kart_look(int racer, int current, int next)
{
	s_driver.posCurr.x = 0x32100;
	s_driver.rotCurr.y = 73;
	pause_at(HUB_OPEN_RACER);
	REQUIRE(s_hubUI.page == HUB_RACER && s_hubUI.cursor == racer);
	tap(BTN_CROSS);
	REQUIRE(s_hubUI.page == HUB_LOOKS && s_hubUI.lookParent == racer && HubPage_Count() == 2);
	REQUIRE(s_hubUI.cursor == current);
	tap(next ? BTN_DOWN : BTN_UP);
	REQUIRE(s_hubUI.cursor == next && sdata->Loading.stage == LOAD_IDLE);
	tap(BTN_CROSS);
	REQUIRE(!(s_gt.gameMode1 & PAUSE_1) && sdata->Loading.stage == LOAD_REQUESTED &&
	        sdata->Loading.Lev_ID_To_Load == N_SANITY_BEACH);
	SVec3 position;
	s16 heading;
	REQUIRE(APHub_Spawn(NULL, N_SANITY_BEACH, &position, &heading) && position.x == 0x321 && heading == 73);
	pad_world_reset(N_SANITY_BEACH, 0);
	REQUIRE(ArchipelagoKart_Racer() == racer && ArchipelagoKart_LookIndex(racer) == next);
}

static void test_kart_looks(int racer, int other)
{
	const struct MetaDataCHAR savedParent = GAME_CHARACTER_METADATA[racer];
	const struct MetaDataCHAR savedBase = GAME_CHARACTER_METADATA[other];
	GAME_CHARACTER_METADATA[racer].name_Debug = "pilot";
	GAME_CHARACTER_METADATA[other].name_Debug = "donor";
	GAME_CHARACTER_METADATA[other].engineID = CUSTOM_MAX;
	s_apSkins[0] = (struct NativeCharacterMetadata){
		.identity = "blue", .name = "BLUE", .skinOf = "pilot", .base = "donor", .engine = "max",
		.active = true, .models = {"blue.ctr"}, .directory = "blue-audio", .iconPixels = "blue-icon",
	};
	s_apSkins[1] = (struct NativeCharacterMetadata){
		.identity = "guest", .name = "GUEST", .base = "pilot", .active = true,
	};
	s_apSkins[2] = (struct NativeCharacterMetadata){
		.identity = "guest-look", .base = "pilot", .skinOf = "guest", .active = true,
	};
	s_apSkins[3] = (struct NativeCharacterMetadata){
		.identity = "disabled", .base = "pilot", .skinOf = "pilot", .active = false,
	};
	s_apSkins[4] = (struct NativeCharacterMetadata){
		.identity = "orphan", .base = "pilot", .skinOf = "missing", .active = true,
	};
	s_apSkinCount = 5;
	REQUIRE(ArchipelagoKart_RosterCount() == 16);
	REQUIRE(ArchipelagoKart_LookCount(racer) == 2 && ArchipelagoKart_LookIndex(racer) == 0);
	REQUIRE(ArchipelagoKart_LookCount(other) == 1 && ArchipelagoKart_LookCount(-1) == 0);
	struct CharacterReference ref;
	REQUIRE(ArchipelagoKart_Look(racer, 0, &ref) && ref.baseID == racer && !ref.identity);
	const char *label = ArchipelagoKart_Look(racer, 1, &ref);
	REQUIRE(label && !strcmp(label, "BLUE") && ref.baseID == other && !strcmp(ref.identity, "blue"));
	REQUIRE(!ArchipelagoKart_Look(racer, 2, &ref) && !ref.identity);
	REQUIRE(!CustomCharacter_IsSelected(0));
	REQUIRE(ArchipelagoKart_ApplyLook(racer, 2) == AP_KART_BAD_RACER);
	sdata->queueReady = 0;
	REQUIRE(ArchipelagoKart_ApplyLook(racer, 1) == AP_KART_BUSY && !CustomCharacter_IsSelected(0));
	sdata->queueReady = 1;
	select_kart_look(racer, 0, 1);
	REQUIRE(ArchipelagoKart_Apply(racer) == AP_KART_UNCHANGED);
	REQUIRE(data.characterIDs[0] == other && sdata->advProgress.characterID == racer && CustomCharacter_IsSelected(0));
	REQUIRE(!strcmp(sdata->customCharacterAdventure.identity[0], "blue"));
	REQUIRE(!strcmp(sdata->customCharacters[0].modelPaths[0], "blue.ctr") &&
	        !strcmp(sdata->customCharacters[0].audioDirectory, "blue-audio") &&
	        !strcmp(sdata->customCharacters[0].iconPixels, "blue-icon"));
	REQUIRE(ArchipelagoKart_DriverClass(0) == ArchipelagoKart_Class(racer) &&
	        Character_DriverEngine(0) == ArchipelagoKart_Class(racer) && Character_DriverEngine(0) != CUSTOM_MAX);
	REQUIRE(ArchipelagoKart_Boost(0) == 0 && ArchipelagoKart_SlideTurbo(0) == 0);
	REQUIRE(ArchipelagoKart_Stat(0, 0) == 0);
	select_kart_look(racer, 1, 0);
	REQUIRE(!CustomCharacter_IsSelected(0) && data.characterIDs[0] == racer);
	REQUIRE(ArchipelagoKart_ApplyLook(racer, 1) == AP_KART_RELOAD);
	s_apSkins[0].active = false;
	REQUIRE(ArchipelagoKart_LookIndex(racer) == 0 && ArchipelagoKart_Apply(racer) == AP_KART_RELOAD);
	REQUIRE(!CustomCharacter_IsSelected(0) && data.characterIDs[0] == racer && !sdata->customCharacterAdventure.identity[0][0]);
	s_apSkinCount = 0;
	GAME_CHARACTER_METADATA[racer] = savedParent;
	GAME_CHARACTER_METADATA[other] = savedBase;
}
