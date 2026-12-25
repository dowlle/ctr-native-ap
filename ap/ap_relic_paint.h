#ifndef AP_RELIC_PAINT_H
#define AP_RELIC_PAINT_H

// The numbered time crate faces, -10 to 10, for either client. Only the type
// design is authored here. All surfaces, including grain, braces, the original
// 1/2/3 and the ink colours, come from the player's own disc. The includer
// fills retail, planks and edge, then calls AP_RelicPickColours.
#include <stdlib.h>
#include <string.h>

typedef struct { u8 r, g, b, a; } AP_RelicPixel;
static struct {
	AP_RelicPixel retail[3][64][64], planks[64][64], edge[16][16];
	AP_RelicPixel gold, orange, shadow;
	int ready;
} apRelicSource;

// Take the ink and wood colours from the retail one-second face.
static void AP_RelicPickColours(void)
{
	apRelicSource.shadow = apRelicSource.retail[0][0][0];
	for (int y = 0; y < 64; ++y)
		for (int x = 0; x < 64; ++x)
		{
			AP_RelicPixel p = apRelicSource.retail[0][y][x];
			if (!p.a) continue;
			if (p.g > apRelicSource.gold.g) apRelicSource.gold = p;
			if (p.r - p.g > apRelicSource.orange.r - apRelicSource.orange.g) apRelicSource.orange = p;
			if (p.r + p.g < apRelicSource.shadow.r + apRelicSource.shadow.g) apRelicSource.shadow = p;
		}
	apRelicSource.ready = apRelicSource.gold.g && apRelicSource.orange.r;
}

// Original numeral outlines in a 44 x 56 grid. A negative x closes a
// contour. The even/odd rule leaves holes in the 0, 4, 6, 8 and 9.
typedef struct { signed char x, y; } AP_RelicPoint;
static const AP_RelicPoint apRelicDigits[10][32] = {
	// 0
	{{1,29},{4,14},{10,5},{21,0},{33,1},{41,9},{44,26},{41,43},{34,52},{23,56},{10,54},{4,47},
	 {-1,-1},{15,31},{17,17},{22,12},{27,15},{29,26},{27,39},{23,44},{18,42},{-1,-1},{-1,-1}},
	// 1
	{{3,12},{26,1},{34,0},{32,44},{43,54},{0,56},{13,45},{16,18},{5,22},{-1,-1},{-1,-1}},
	// 2
	{{0,17},{4,7},{15,1},{29,0},{39,5},{43,14},{40,24},{31,32},{17,40},{35,38},{44,33},{41,55},{2,55},{1,44},{9,33},{26,21},{28,15},{23,11},{17,13},{14,21},{-1,-1},{-1,-1}},
	// 3
	{{1,11},{11,3},{25,0},{38,4},{43,11},{41,20},{34,26},{42,31},{44,40},{39,50},{30,55},{15,56},{5,51},{0,41},{14,36},{18,43},{25,44},{30,39},{28,34},{16,31},{18,22},{27,20},{29,15},{24,11},{17,13},{14,18},{-1,-1},{-1,-1}},
	// 4
	{{20,2},{38,0},{37,32},{44,30},{43,43},{36,44},{37,55},{22,56},{23,44},{0,46},{1,32},
	 {-1,-1},{12,33},{24,32},{25,14},{-1,-1},{-1,-1}},
	// 5
	{{5,3},{44,0},{40,14},{15,15},{14,23},{24,18},{36,19},{43,26},{44,37},{38,48},{29,54},{17,56},{6,52},{0,43},{13,36},{17,43},{24,44},{30,38},{29,32},{24,29},{16,30},{10,35},{2,31},{-1,-1},{-1,-1}},
	// 6
	{{40,2},{34,13},{23,15},{15,23},{25,20},{36,22},{43,30},{44,41},{37,52},{25,56},{12,54},{3,46},{0,33},{3,20},{11,9},{23,2},
	 {-1,-1},{15,34},{16,41},{22,45},{29,42},{30,35},{25,31},{19,31},{-1,-1},{-1,-1}},
	// 7
	{{0,2},{44,0},{43,12},{34,26},{27,42},{26,55},{8,56},{12,41},{22,25},{30,14},{11,15},{3,23},{-1,-1},{-1,-1}},
	// 8
	{{2,13},{9,4},{22,0},{36,3},{42,11},{41,20},{35,26},{43,33},{44,43},{37,52},{24,56},{9,54},{1,46},{0,36},{8,28},{2,22},
	 {-1,-1},{15,15},{19,21},{25,21},{29,15},{25,10},{19,10},
	 {-1,-1},{14,38},{18,45},{26,45},{30,39},{26,33},{19,33},{-1,-1},{-1,-1}},
	// 9
	{{2,54},{7,43},{19,41},{28,32},{17,35},{7,32},{0,24},{0,13},{7,4},{20,0},{33,2},{41,10},{44,23},{40,39},{30,50},{17,55},
	 {-1,-1},{14,14},{14,21},{20,24},{27,22},{29,16},{25,11},{19,10},{-1,-1},{-1,-1}},
};

static int AP_RelicDigit(int digit, int x, int y, int w, int h, int lean)
{
	if (y < 0 || y >= h || x < -lean || x >= w + lean)
		return 0;
	// Map pixel centres back into the slanted outline.
	const float v = (y + 0.5f) * 56 / h;
	const float u = (x + 0.5f + lean * (v / 56 - 0.5f)) * 44 / w;
	const AP_RelicPoint *p = apRelicDigits[digit];
	int inside = 0;
	for (int i = 0; i < 32 && p[i].x >= 0; )
	{
		const int start = i;
		while (i < 32 && p[i].x >= 0) ++i;
		for (int j = start, k = i - 1; j < i; k = j++)
			if ((p[j].y > v) != (p[k].y > v) &&
			    u < (p[k].x - p[j].x) * (v - p[j].y) / (p[k].y - p[j].y) + p[j].x)
				inside ^= 1;
		++i;
	}
	return inside;
}

static int AP_RelicInk(int value, int x, int y)
{
	if (value < 0)
	{
		int dx = abs(x - (value == -10 ? 9 : 13)), dy = abs(y - 32);
		if (dx <= (value == -10 ? 7 : 10) && dy <= (value == -10 ? 7 : 10) &&
		    (dx < (value == -10 ? 3 : 4) || dy < (value == -10 ? 3 : 4)))
			return 1;
		if (value == -10)
			return AP_RelicDigit(1,x-18,y-11,17,42,3) || AP_RelicDigit(0,x-37,y-11,23,42,4);
		return AP_RelicDigit(-value,x-26,y-7,33,50,6);
	}
	if (value == 10)
		return AP_RelicDigit(1,x-6,y-7,21,50,5) || AP_RelicDigit(0,x-29,y-7,28,50,6);
	return AP_RelicDigit(value,x-10,y-5,44,54,10);
}

static AP_RelicPixel AP_RelicScale(AP_RelicPixel p, unsigned light)
{
	p.r = p.r * light / 255;
	p.g = p.g * light / 255;
	p.b = p.b * light / 255;
	p.a = 255;
	return p;
}

static AP_RelicPixel AP_RelicBrighten(AP_RelicPixel p)
{
	p.r = 255 - (255 - p.r) / 4;
	p.g = 255 - (255 - p.g) / 4;
	p.b = 255 - (255 - p.b) / 4;
	return p;
}

static AP_RelicPixel AP_RelicWood(int value, int light)
{
	if (value == 0)
		return (AP_RelicPixel){light,light,light,255};
	return AP_RelicScale(value < 0 ? apRelicSource.orange : apRelicSource.gold, light);
}

// One 64x64 near face. Retail 1, 2 and 3 are the disc's own.
static void AP_RelicPaintFace(AP_RelicPixel *face, int stride, int value)
{
	u8 mask[68][68] = {{0}};
	const int retail = value >= 1 && value <= 3;
	if (!retail)
		for (int y = 0; y < 64; ++y)
			for (int x = 0; x < 64; ++x)
				mask[y+2][x+2] = AP_RelicInk(value, x, y);

	AP_RelicPixel ink = value == 0 ? apRelicSource.shadow :
	                    value < 0 ? AP_RelicBrighten(apRelicSource.gold) : apRelicSource.orange;
	AP_RelicPixel outline = value == 0 ? AP_RelicBrighten(apRelicSource.gold) : apRelicSource.shadow;
	for (int y = 0; y < 64; ++y)
		for (int x = 0; x < 64; ++x)
		{
			AP_RelicPixel *out = face + y * stride + x;
			if (retail)
				*out = apRelicSource.retail[value-1][y][x];
			else if (mask[y+2][x+2])
				*out = AP_RelicScale(ink, mask[y+4][x+4] ? 255 : 195);
			else
			{
				int a = abs(x-y), b = abs(x+y-63);
				int light = 80 + apRelicSource.planks[y][x].r * 2 / 3;
				if (a < 9 || b < 9)
					light = 135 + apRelicSource.edge[(x+y)%16][(a<b?a:b)].r / 2;
				else if (a < 11 || b < 11)
					light /= 2;
				*out = AP_RelicWood(value, light);
				for (int k = 0; k < 5; ++k)
					if (memchr(&mask[y+k][x], 1, 5))
					{
						*out = outline;
						break;
					}
			}
		}
}

#endif
