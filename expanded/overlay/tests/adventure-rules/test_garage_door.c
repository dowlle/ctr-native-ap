#include <common.h>
#include <shared/ctr_test.h>
#include <string.h>
#include "retail_fixture.h"

struct sData sdata_static;
struct Data data;
struct OverlayDATA_232 D232;

#include <game/adventure-rules/AdventureRules.c>
#include <game/232/AH_GarageDoor.h>

// The portraits this test can hand out, and who was asked for.
static struct Icon s_icons[GAME_CHARACTER_COUNT];
static struct Icon s_customIcon;
static int s_asked;

struct Icon *LOAD_GetCharacterIcon(struct CharacterReference character)
{
	s_asked++;
	return character.identity != NULL && character.identity[0] != '\0' ? &s_customIcon : &s_icons[character.baseID];
}

static bool Has(const struct AHGarageShutter *shutter, int u, int v)
{
	return shutter->portrait[0].u1 == u && shutter->portrait[0].v1 == v;
}

int main(void)
{
	struct ModelHeader header = {0};
	struct Model door = {.id = STATIC_PINGARAGE, .numHeaders = 1, .headers = &header};
	static struct AHGarageShutter shutter;
	const struct AdventureBoss pinstripe = {.character = PINSTRIPE, .weapons = ADV_BOSS_RIPPER_ROO};
	const struct AdventureBoss roo = {.character = RIPPER_ROO};
	const struct AdventureBoss crash = {.character = CRASH_BANDICOOT};
	struct AdventureBoss custom = pinstripe;
	custom.custom[0] = 'x';
	s_icons[CRASH_BANDICOOT].texLayout = (struct TextureLayout){.u0 = 10, .v0 = 20, .u1 = 53, .v1 = 20, .u2 = 10, .v2 = 45, .u3 = 53, .v3 = 45, .clut = 7, .tpage = 9};
	s_icons[RIPPER_ROO].texLayout.u0 = 60;
	s_customIcon.texLayout.u0 = 90;

	CTR_TEST_SECTION("Hosted garage portraits");
	CTR_TEST_CHECK(AH_GarageDoor_Choose(&shutter, &door, &pinstripe) == &door, "the named boss keeps their own door, whoever's weapons they use");
	for (int boss = 0; boss < LOAD_ADV_HUB_COUNT; boss++)
	{
		const struct AdventureBoss original = {.character = (uint8_t)AdventureRules_BossCharacter(boss)};
		struct Model own = {.id = (s16)AH_GarageDoor_Model(&original), .numHeaders = 1, .headers = &header};
		CTR_TEST_CHECK(own.id != NOFUNC && AH_GarageDoor_Choose(&shutter, &own, &original) == &own, "every original boss has a door");
	}
	CTR_TEST_CHECK(s_asked == 0, "a painted door needs no portrait");
	CTR_TEST_CHECK(AH_GarageDoor_Choose(&shutter, &door, &crash) == &shutter.model && Has(&shutter, 10, 20), "a racer without a door hangs their portrait");
	const int framed = shutter.quads;
	CTR_TEST_CHECK(AH_GarageDoor_Choose(&shutter, &door, &roo) == &shutter.model && Has(&shutter, 60, 0), "so does a boss whose door could not be borrowed");
	CTR_TEST_CHECK(AH_GarageDoor_Choose(&shutter, &door, &custom) == &shutter.model && Has(&shutter, 90, 0), "a custom racer does not borrow their base's portrait or door");
	s_asked = 0;
	CTR_TEST_CHECK(AH_GarageDoor_Choose(&shutter, &door, NULL) == &shutter.model && s_asked == 0 && shutter.quads == AH_GARAGE_SLATS,
	               "a boss nobody named gets a bare shutter");

	CTR_TEST_SECTION("Shutters");
	for (int picture = 0; picture < 2; picture++)
	{
		AH_GarageDoor_Choose(&shutter, &door, picture ? &crash : NULL);
		const struct ModelHeader *made = shutter.model.headers;
		const u32 *commands = (const u32 *)(uintptr_t)made->ptrCommandList;
		const int vertices = shutter.quads * AH_GARAGE_QUAD_VERTICES;
		int area = 0, textured = 0, colors = 0, high = 0;
		for (int i = 0; i < vertices; i++)
		{
			textured += (commands[1 + i] & 0x1ff) != 0;
			colors = (int)(commands[1 + i] >> 9 & 0x7f) > colors ? (int)(commands[1 + i] >> 9 & 0x7f) : colors;
		}
		for (int quad = 0; quad < shutter.quads; quad++)
		{
			const u8 *corner = &shutter.mesh.vertices[quad * AH_GARAGE_QUAD_VERTICES * AH_GARAGE_VERTEX_BYTES];
			area += (corner[6] - corner[0]) * (corner[5] - corner[2]);
			high = corner[5] > high ? corner[5] : high;
		}
		CTR_TEST_CHECK(area == 255 * 255 && high == 255, "the parts cover the opening once, without overlap");
		CTR_TEST_CHECK(commands[0] == AH_GARAGE_COLORS && colors < AH_GARAGE_COLORS && commands[1 + vertices] == 0xffffffff, "the command list is closed and names its own colors");
		CTR_TEST_CHECK(textured == (picture ? AH_GARAGE_QUAD_VERTICES : 0), "only the portrait has a texture");
		CTR_TEST_CHECK(made->ptrFrameData == &shutter.mesh.frame && shutter.mesh.frame.vertexOffset == (int)((char *)shutter.mesh.vertices - (char *)&shutter.mesh.frame), "the shape is its own");
	}
	const struct TextureLayout *low = shutter.model.headers->ptrTexLayout[0], *upper = shutter.model.headers->ptrTexLayout[1];
	CTR_TEST_CHECK(low->u0 == 10 && low->v0 == 45 && low->u1 == 10 && low->v1 == 20 && low->u2 == 53 && low->v2 == 45, "the first triangle runs from the bottom left");
	CTR_TEST_CHECK(upper->u0 == 10 && upper->v0 == 20 && upper->u1 == 53 && upper->v1 == 45 && upper->u2 == 53 && upper->v2 == 20, "the second ends at the top right");
	CTR_TEST_CHECK(low->clut == 7 && upper->clut == 7 && low->tpage == 9 && upper->tpage == 9, "both keep the portrait's palette and page");
	CTR_TEST_CHECK(framed == shutter.quads && framed <= AH_GARAGE_QUADS, "the parts fit");
	CTR_TEST_CHECK(shutter.model.id != STATIC_OXIDEGARAGE, "a shutter does not sound like N. Oxide's door");
	return CtrTest_Summary();
}
