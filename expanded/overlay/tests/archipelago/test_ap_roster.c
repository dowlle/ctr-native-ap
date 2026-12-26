// Standalone host test. Mock the prepared library, no game state or assets.
#include <shared/ctr_test.h>
#include <game/adventure-rules/ArchipelagoRoster.h>

static struct NativeCharacterMetadata library[] = {
	{.identity = "second", .base = "base0", .active = true},
	{.identity = "first", .base = "base0", .active = true},
	{.identity = "first-look", .base = "base1", .skinOf = "first", .active = true},
	{.identity = "retail-look", .base = "base1", .skinOf = "base0", .active = true},
	{.identity = "orphan", .base = "base0", .skinOf = "missing", .active = true},
};

static int Base(const char *name)
{
	return !strcmp(name, "base0") ? 0 : !strcmp(name, "base1") ? 1 : -1;
}

const struct NativeCharacterMetadata *NativeCharacterLibrary_Find(const char *identity)
{
	for (size_t i = 0; i < sizeof(library) / sizeof(*library); ++i)
	{
		if (!strcmp(identity, library[i].identity)) { return &library[i]; }
	}
	return NULL;
}

bool NativeCharacterLibrary_SkinParent(const struct NativeCharacterMetadata *entry, int *retail,
                                       const struct NativeCharacterMetadata **custom)
{
	*custom = NativeCharacterLibrary_Find(entry->skinOf);
	*retail = *custom ? -1 : Base(entry->skinOf);
	return *custom ? (*custom)->active && !(*custom)->skinOf[0] : *retail >= 0;
}

static void Check(const struct APRoster *roster, int racer, const char *skin,
                  enum APRosterArt art, int base, const char *identity)
{
	struct APRosterChoice choice;
	CTR_TEST_CHECK(APRoster_Resolve(roster, racer, skin, &choice), "valid AP row resolves");
	CTR_TEST_CHECK(choice.racer == racer, "gameplay keeps the room key");
	CTR_TEST_CHECK(choice.art == art, "presentation source");
	struct CharacterReference reference = APRoster_Reference(&choice);
	CTR_TEST_CHECK(reference.baseID == base, "Expanded receives a retail base");
	CTR_TEST_CHECK(identity ? reference.identity && !strcmp(identity, reference.identity) : !reference.identity,
	               "matching installed identity or retail fallback");
}

static void TestRoster(void)
{
	struct APRoster roster;
	struct APRosterChoice saved;
	CTR_TEST_CHECK(APRoster_Bind(&roster, NULL, 0, Base) && roster.count == 16, "legacy room");
	Check(&roster, 0, NULL, AP_ROSTER_RETAIL_ART, 0, NULL);
	Check(&roster, 0, "retail-look", AP_ROSTER_SKIN, 1, "retail-look");
	Check(&roster, 1, "retail-look", AP_ROSTER_RETAIL_ART, 1, NULL);
	CTR_TEST_CHECK(!APRoster_Resolve(&roster, 16, NULL, &saved), "local additions grant no racer");

	struct APRosterParent parents[49] = {{"first", 0}, {"second", 0}, {"orphan", 0}};
	for (int i = 3; i < 49; ++i) { snprintf(parents[i].identity, sizeof(parents[i].identity), "missing-%d", i); }
	CTR_TEST_CHECK(APRoster_Bind(&roster, parents, 49, Base) && roster.count == 65, "65 room racers");
	Check(&roster, 16, "first-look", AP_ROSTER_SKIN, 1, "first-look");
	Check(&roster, 16, "retail-look", AP_ROSTER_CUSTOM, 0, "first");
	Check(&roster, 17, "first-look", AP_ROSTER_CUSTOM, 0, "second");
	Check(&roster, 18, NULL, AP_ROSTER_FALLBACK, 0, NULL);
	Check(&roster, 64, "retail-look", AP_ROSTER_FALLBACK, 0, NULL);
	CTR_TEST_CHECK(!APRoster_Resolve(&roster, 65, NULL, &saved) && saved.racer == -1, "bounds");
	CTR_TEST_CHECK(APRoster_Resolve(&roster, 16, NULL, &saved), "save detached reference");
	struct NativeCharacterMetadata swap = library[0];
	library[0] = library[1];
	library[1] = swap;
	CTR_TEST_CHECK(!strcmp(saved.identity, "first"), "old choice survives library reordering");
	Check(&roster, 16, "first-look", AP_ROSTER_SKIN, 1, "first-look");
	library[2].active = false;
	Check(&roster, 16, "first-look", AP_ROSTER_CUSTOM, 0, "first");
	library[2].active = true;
	library[0].active = false;
	Check(&roster, 16, "first-look", AP_ROSTER_FALLBACK, 0, NULL);
	library[0].active = true;
	strcpy(library[0].base, "base1");
	Check(&roster, 16, NULL, AP_ROSTER_FALLBACK, 0, NULL);
	Check(&roster, 17, NULL, AP_ROSTER_CUSTOM, 0, "second");

	parents[48] = parents[0];
	CTR_TEST_CHECK(!APRoster_Bind(&roster, parents, 49, Base) && !roster.count, "duplicate resets old binding");
	CTR_TEST_CHECK(!APRoster_Resolve(&roster, 0, NULL, &saved), "refused room exposes no rows");
	parents[0].fallback = 16;
	CTR_TEST_CHECK(!APRoster_Bind(&roster, parents, 1, Base), "fallback must be retail");
	parents[0].fallback = 0;
	strcpy(parents[0].identity, "base0");
	CTR_TEST_CHECK(!APRoster_Bind(&roster, parents, 1, Base), "ambiguous retail name");
	memset(parents[0].identity, 'x', sizeof(parents[0].identity));
	CTR_TEST_CHECK(!APRoster_Bind(&roster, parents, 1, Base), "unterminated ID");
	parents[0].identity[0] = 0;
	CTR_TEST_CHECK(!APRoster_Bind(&roster, parents, 1, Base), "empty ID");
	CTR_TEST_CHECK(!APRoster_Bind(&roster, parents, SIZE_MAX, Base), "oversized count");
}

int main(void)
{
	TestRoster();
	return CtrTest_Summary();
}
