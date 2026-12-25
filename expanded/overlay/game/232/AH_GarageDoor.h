#pragma once

#include <character_icon.h>
#include <game/adventure-rules/AdventureSession.h>

// Which door a hosted garage shows. The level loader hangs the doors of moved original bosses.
// Their pictures are painted polygons, so any other racer gets a door of its own: a plain
// shutter, with their portrait in a frame when the host may name them.

enum
{
	AH_GARAGE_SLATS = 12,
	AH_GARAGE_PICTURE_FIRST_SLAT = 3,
	AH_GARAGE_PICTURE_SLATS = 8,
	AH_GARAGE_QUADS = 40,
	AH_GARAGE_QUAD_VERTICES = 4,
	AH_GARAGE_VERTEX_BYTES = 3,
	// One light and one dark tone for the shutter and the frame, and the portrait's own.
	AH_GARAGE_COLORS = 5,
	AH_GARAGE_COORDINATE_MAX = 255,
	AH_GARAGE_FRAME = 10,
	// The size, reach and flatness of the retail doors.
	AH_GARAGE_SCALE = 12336,
	AH_GARAGE_SCALE_DEPTH = 16,
	AH_GARAGE_ORIGIN = -127,
	AH_GARAGE_DISTANCE = 20000,
};

struct AHGarageShutter
{
	struct Model model;
	struct ModelHeader header;
	struct
	{
		struct ModelFrame frame;
		u8 vertices[AH_GARAGE_QUADS * AH_GARAGE_QUAD_VERTICES * AH_GARAGE_VERTEX_BYTES + 4];
	} mesh;
	u32 commands[AH_GARAGE_QUADS * AH_GARAGE_QUAD_VERTICES + 2];
	u32 colors[AH_GARAGE_COLORS];
	struct TextureLayout portrait[2];
	struct TextureLayout *textures[2];
	int quads;
	bool built;
	struct TextureLayout icon; // what the portrait was made of; empty for none
};

static inline int AH_GarageDoor_Model(const struct AdventureBoss *boss)
{
	switch (AdventureRules_OriginalBoss(boss))
	{
	case ADV_BOSS_NITROS_OXIDE: return STATIC_OXIDEGARAGE;
	case ADV_BOSS_RIPPER_ROO: return STATIC_ROOGARAGE;
	case ADV_BOSS_PAPU_PAPU: return STATIC_PAPUGARAGE;
	case ADV_BOSS_KOMODO_JOE: return STATIC_JOEGARAGE;
	case ADV_BOSS_PINSTRIPE: return STATIC_PINGARAGE;
	default: return NOFUNC;
	}
}

// Two triangles over the corners bottom left, top left, bottom right and top right.
static inline void AH_GarageShutter_Quad(struct AHGarageShutter *shutter, int left, int bottom, int right, int top, int lowColor, int highColor, bool textured)
{
	// New strip, then two more corners, then one with its winding turned around.
	static const u32 flags[AH_GARAGE_QUAD_VERTICES] = {0x98570000, 0x18570000, 0x18570000, 0x38570000};
	const int first = shutter->quads * AH_GARAGE_QUAD_VERTICES;
	u8 *vertex = &shutter->mesh.vertices[first * AH_GARAGE_VERTEX_BYTES];
	if (shutter->quads == AH_GARAGE_QUADS) { return; }
	for (int i = 0; i < AH_GARAGE_QUAD_VERTICES; i++, vertex += AH_GARAGE_VERTEX_BYTES)
	{
		const bool high = i & 1;
		vertex[0] = (u8)(i & 2 ? right : left);
		vertex[1] = 0;
		vertex[2] = (u8)(high ? top : bottom);
		// Textures count from 1; the last triangle has a layout of its own.
		shutter->commands[1 + first + i] = flags[i] | (u32)(high ? highColor : lowColor) << 9 | (textured ? (i == 3 ? 2 : 1) : 0);
	}
	shutter->quads++;
}

static inline struct Model *AH_GarageDoor_Shutter(struct AHGarageShutter *shutter, const struct Icon *icon)
{
	enum { SLAT_LOW, SLAT_HIGH, FRAME_LOW, FRAME_HIGH, PICTURE };
	const int edge = AH_GARAGE_COORDINATE_MAX;
	const int bottom = AH_GARAGE_PICTURE_FIRST_SLAT * edge / AH_GARAGE_SLATS;
	const int top = (AH_GARAGE_PICTURE_FIRST_SLAT + AH_GARAGE_PICTURE_SLATS) * edge / AH_GARAGE_SLATS;
	const int left = (edge - (top - bottom)) / 2;
	const int right = left + top - bottom;

	const struct TextureLayout wanted = icon != NULL ? icon->texLayout : (struct TextureLayout){0};
	if (shutter->built && memcmp(&shutter->icon, &wanted, sizeof(wanted)) == 0) { return &shutter->model; }
	memset(shutter, 0, sizeof(*shutter));
	shutter->built = true;
	shutter->icon = wanted;
	shutter->colors[SLAT_LOW] = 0x828282;
	shutter->colors[SLAT_HIGH] = 0xd8d8d8;
	shutter->colors[FRAME_LOW] = 0x105890;
	shutter->colors[FRAME_HIGH] = 0x30c8f0;
	shutter->colors[PICTURE] = 0x808080;
	// Nothing overlaps: every part of a flat door sorts at the same depth.
	for (int slat = 0; slat < AH_GARAGE_SLATS; slat++)
	{
		const int low = slat * edge / AH_GARAGE_SLATS;
		const int high = (slat + 1) * edge / AH_GARAGE_SLATS;
		if (icon != NULL && low >= bottom && high <= top)
		{
			AH_GarageShutter_Quad(shutter, 0, low, left, high, SLAT_LOW, SLAT_HIGH, false);
			AH_GarageShutter_Quad(shutter, right, low, edge, high, SLAT_LOW, SLAT_HIGH, false);
		}
		else
		{
			AH_GarageShutter_Quad(shutter, 0, low, edge, high, SLAT_LOW, SLAT_HIGH, false);
		}
	}
	if (icon != NULL)
	{
		const int frame = AH_GARAGE_FRAME;
		const struct TextureLayout *picture = &icon->texLayout;
		AH_GarageShutter_Quad(shutter, left, bottom, right, bottom + frame, FRAME_LOW, FRAME_HIGH, false);
		AH_GarageShutter_Quad(shutter, left, top - frame, right, top, FRAME_LOW, FRAME_HIGH, false);
		AH_GarageShutter_Quad(shutter, left, bottom + frame, left + frame, top - frame, FRAME_HIGH, FRAME_LOW, false);
		AH_GarageShutter_Quad(shutter, right - frame, bottom + frame, right, top - frame, FRAME_HIGH, FRAME_LOW, false);
		AH_GarageShutter_Quad(shutter, left + frame, bottom + frame, right - frame, top - frame, PICTURE, PICTURE, true);
		// An icon counts its corners from the top left, by rows.
		shutter->portrait[0] = shutter->portrait[1] = *picture;
		shutter->portrait[0].u0 = picture->u2; shutter->portrait[0].v0 = picture->v2;
		shutter->portrait[0].u1 = picture->u0; shutter->portrait[0].v1 = picture->v0;
		shutter->portrait[0].u2 = picture->u3; shutter->portrait[0].v2 = picture->v3;
		shutter->portrait[0].u3 = picture->u3; shutter->portrait[0].v3 = picture->v3;
		shutter->portrait[1].u0 = picture->u0; shutter->portrait[1].v0 = picture->v0;
		shutter->portrait[1].u1 = picture->u3; shutter->portrait[1].v1 = picture->v3;
		shutter->portrait[1].u2 = picture->u1; shutter->portrait[1].v2 = picture->v1;
		shutter->portrait[1].u3 = picture->u1; shutter->portrait[1].v3 = picture->v1;
	}
	shutter->textures[0] = &shutter->portrait[0];
	shutter->textures[1] = &shutter->portrait[1];
	shutter->commands[0] = AH_GARAGE_COLORS;
	shutter->commands[1 + shutter->quads * AH_GARAGE_QUAD_VERTICES] = 0xffffffff;
	shutter->mesh.frame.pos = (SVec3){AH_GARAGE_ORIGIN, 0, 0};
	shutter->mesh.frame.vertexOffset = sizeof(struct ModelFrame);
	shutter->header = (struct ModelHeader){
		.name = "shutter", .maxDistanceLOD = AH_GARAGE_DISTANCE,
		.scale = {AH_GARAGE_SCALE, AH_GARAGE_SCALE, AH_GARAGE_SCALE_DEPTH},
		.ptrCommandList = (u32)(uintptr_t)shutter->commands, .ptrFrameData = &shutter->mesh.frame,
		.ptrTexLayout = shutter->textures, .ptrColors = shutter->colors,
	};
	// N. Oxide's door has a sound of its own, which a shutter must not make.
	shutter->model = (struct Model){.name = "shutter", .id = STATIC_PINGARAGE, .numHeaders = 1, .headers = &shutter->header};
	return &shutter->model;
}

// `boss` is NULL while the host names nobody. Asked every frame: the answer can come after the
// hub has loaded.
static inline struct Model *AH_GarageDoor_Choose(struct AHGarageShutter *shutter, struct Model *door, const struct AdventureBoss *boss)
{
	if (boss != NULL && AH_GarageDoor_Model(boss) == door->id) { return door; }
	const struct Icon *icon = NULL;
	if (boss != NULL)
	{
		icon = LOAD_GetCharacterIcon((struct CharacterReference){.baseID = boss->character, .identity = boss->custom[0] != '\0' ? boss->custom : NULL});
	}
	return AH_GarageDoor_Shutter(shutter, icon);
}
