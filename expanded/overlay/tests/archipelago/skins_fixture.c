// Two skins of the room and a free one, all for the starting racer. A listed skin
// joins the looks when its item arrives, in library order.
static int s_skinRacer;

static void skins_look(const char *moment)
{
	struct CharacterReference ref;
	printf("%s", moment);
	const int count = ArchipelagoKart_LookCount(s_skinRacer);
	for (int i = 1; i < count; ++i)
	{
		const char *name = ArchipelagoKart_Look(s_skinRacer, i, &ref);
		REQUIRE(name && ref.identity);
		printf(" %s", ref.identity);
	}
	REQUIRE(!ArchipelagoKart_Look(s_skinRacer, count, &ref) && ArchipelagoKart_ApplyLook(s_skinRacer, count) == AP_KART_BAD_RACER);
	puts("");
}

static void run_skins(char **args, unsigned long long room)
{
	static const char *const ids[] = {"author:tuxedo-crash", "free", "author:gold"};
	wait_live();
	s_skinRacer = ArchipelagoKart_Racer();
	GAME_CHARACTER_METADATA[s_skinRacer].name_Debug = "pilot";
	for (int i = 0; i < 3; ++i)
	{
		s_apSkins[i] = (struct NativeCharacterMetadata){.name = "SKIN", .base = "pilot", .skinOf = "pilot", .active = true, .models = {"skin.ctr"}};
		strcpy(s_apSkins[i].identity, ids[i]);
	}
	s_apSkinCount = 3;
	sdata->queueReady = 1;
	skins_look("locked");
	for (int i = 0; i < 2500 && ArchipelagoKart_LookCount(s_skinRacer) < 3; ++i) { poll(); }
	skins_look("one");
	REQUIRE(ArchipelagoKart_ApplyLook(s_skinRacer, 2) == AP_KART_RELOAD && ArchipelagoKart_LookIndex(s_skinRacer) == 2);
	REQUIRE(!strcmp(sdata->customCharacterAdventure.identity[0], "author:gold"));
	for (int i = 0; i < 2500 && ArchipelagoKart_LookCount(s_skinRacer) < 4; ++i) { poll(); }
	skins_look("both");
	REQUIRE(ArchipelagoKart_LookIndex(s_skinRacer) == 3);

	ArchipelagoSession_Close();
	REQUIRE(!ArchipelagoSession_Connect("ap-custom-proof", args[1], "AppieCTR", "", args[2]));
	ArchipelagoSession_ExpectRoom(room);
	wait_live();
	for (int i = 0; i < 100; ++i) { poll(); }
	skins_look("again");
}
