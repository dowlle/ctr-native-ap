#pragma once

#include <macros.h>

// Draws a model's triangles in one hue and keeps their light and dark, like the
// native Archipelago client's recoloured crates. Bits 12 to 14 of a texture page
// are unused by the game and carry the tint to the shader. A face without a
// texture has no page word, so its corner colours are tinted instead.
enum NativeTint
{
	NATIVE_TINT_NONE,
	NATIVE_TINT_GREEN,
	NATIVE_TINT_RED,
	// Archipelago's item colours.
	NATIVE_TINT_PROGRESSION,
	NATIVE_TINT_USEFUL,
	NATIVE_TINT_FILLER,
	NATIVE_TINT_TRAP,
	NATIVE_TINT_COUNT,
	// The native client's tag numbers for the same looks.
	NATIVE_TINT_GREEN_TAG = 2,
	NATIVE_TINT_RED_TAG = 5,
	NATIVE_TINT_PAGE_SHIFT = 12,
	NATIVE_TINT_PAGE_MASK = 7 << NATIVE_TINT_PAGE_SHIFT,
	NATIVE_TINT_STRENGTH = 85, // percent
	NATIVE_TINT_LIGHT = 164,
};

static inline u32 NativeTint_Page(u32 page, int tint) { return (page & ~(u32)NATIVE_TINT_PAGE_MASK) | (u32)tint << NATIVE_TINT_PAGE_SHIFT; }

static inline int NativeTint_FromPage(u32 page)
{
	const int tint = (page & NATIVE_TINT_PAGE_MASK) >> NATIVE_TINT_PAGE_SHIFT;
	return tint < NATIVE_TINT_COUNT ? tint : NATIVE_TINT_NONE;
}

static inline u32 NativeTint_Color(u32 color, int tint)
{
	// The shader below has the same table.
	static const u8 hues[NATIVE_TINT_COUNT][3] = {
		[NATIVE_TINT_GREEN] = {112, 232, 96}, [NATIVE_TINT_RED] = {184, 86, 72}, [NATIVE_TINT_PROGRESSION] = {175, 153, 239},
		[NATIVE_TINT_USEFUL] = {109, 139, 232}, [NATIVE_TINT_FILLER] = {0, 238, 238}, [NATIVE_TINT_TRAP] = {250, 128, 114},
	};
	if (tint <= NATIVE_TINT_NONE || tint >= NATIVE_TINT_COUNT) { return color; }
	const u32 light = (299 * (color & 0xff) + 587 * (color >> 8 & 0xff) + 114 * (color >> 16 & 0xff)) / 1000;
	u32 result = color & 0xff000000u;
	for (int i = 0; i < 3; i++)
	{
		const u32 from = color >> (i * 8) & 0xff;
		const u32 to = (from * (100 - NATIVE_TINT_STRENGTH) + light * hues[tint][i] * NATIVE_TINT_STRENGTH / NATIVE_TINT_LIGHT) / 100;
		result |= (to > 0xff ? 0xff : to) << (i * 8);
	}
	return result;
}

#define NATIVE_TINT_GLSL \
	"	vec4 tintColor(vec4 color, int tint) {\n" \
	"		if (tint == 0) return color;\n" \
	"		vec3 hue = tint == 1 ? vec3(112.0, 232.0, 96.0) : tint == 2 ? vec3(184.0, 86.0, 72.0) :\n" \
	"			tint == 3 ? vec3(175.0, 153.0, 239.0) : tint == 4 ? vec3(109.0, 139.0, 232.0) :\n" \
	"			tint == 5 ? vec3(0.0, 238.0, 238.0) : vec3(250.0, 128.0, 114.0);\n" \
	"		float light = dot(color.rgb, vec3(0.299, 0.587, 0.114));\n" \
	"		return vec4(mix(color.rgb, light * hue / 164.0, 0.85), color.a);\n" \
	"	}\n"
