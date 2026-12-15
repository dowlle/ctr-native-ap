// cc -m32 -std=gnu99 -O2 -DCTR_NATIVE -DCTR_AP -DBUILD=926 -I include -I .
// -ffunction-sections -fdata-sections -Wl,--gc-sections
// tools/test-terrain-projection.c platform/native_inline_c.c -lm -o /tmp/test-terrain-projection
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <common.h>
#include "../platform/native_gte_core.c"

int AP_TrapMirrorCullFlip(void) { return 0; }

static unsigned seed = 0x85811540u;
static unsigned sample(void)
{
	seed = 1664525u * seed + 1013904223u;
	return seed;
}

static int cases;
static void check(u16 i, u16 j, u16 k, SVec3 a, SVec3 b, SVec3 c)
{
	CTR_GteLoadSVec3V3(&a, &b, &c);
	GTERegisters before = gteRegs;
	gte_rtpt();
	GTERegisters expected = gteRegs;
	s64 mac0 = m_mac0, mac3 = m_mac3;
	gteRegs = before;
	m_sf = 0;
	m_mac0 = m_mac3 = -1;
	NativeGte_TerrainRTPT(i, j, k);
	if (memcmp(&expected, &gteRegs, sizeof gteRegs) || m_mac0 != mac0 || m_mac3 != mac3 || m_sf != 1)
	{
		fprintf(stderr, "terrain RTPT mismatch at %d\n", cases);
		exit(1);
	}
	++cases;
}

static SVec3 point(s16 x, s16 y, s16 z)
{
	SVec3 p;
	p.x = x;
	p.y = y;
	p.z = z;
	return p;
}

int main(void)
{
	SVec3 a = point(-32768, 32767, -32768), b = point(-1, -1, -1);
	SVec3 c = point(0, 0, 0), d = point(500, 300, 2048);
	C2_R11 = C2_R22 = C2_R33 = 4096;
	C2_H = 256;
	for (int view = 0; view < 1024; ++view)
	{
		if (view > 0)
		{
			for (int r = 0; r < 32; ++r)
			{
				gteRegs.CP2D.p[r].d = sample();
				gteRegs.CP2C.p[r].d = sample();
			}
		}
		NativeGte_BeginTerrainView();
		// First draw on a new camera, including the all-ones key and
		// vertices repeated across first, second and final slots.
		check(0, 65535, 1, a, b, d);
		check(1, 0, 65535, d, a, b);
		check(65535, 1, 0, b, d, a);
		check(65535, 65535, 65535, b, b, b);
		// Direct map collisions and animated coordinates at a fixed index.
		check(511, 1023, 1535, a, c, d);
		check(1535, 1023, 511, d, c, a);
		check(0, 65535, 1, c, d, b);
		for (int i = 0; i < 32; ++i)
		{
			unsigned x = sample(), y = sample(), z = sample();
			SVec3 p = point(x >> 16, y >> 16, z >> 16);
			u16 key = (u16)sample();
			check(key, 0, 65535, p, a, d);
			check(65535, key, 0, d, p, c);
			check(0, key, 65535, c, p, a);
		}
		check(0, 65535, 1, a, b, d);
	}
	printf("PASS %d terrain RTPT, FIFO, flags and full register comparisons\n", cases);
	return 0;
}
