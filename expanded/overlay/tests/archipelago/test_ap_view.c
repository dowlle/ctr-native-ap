// Mirror Mode and Upside Down turn the player's world view, in both renderers,
// and leave the HUD and the facing of every surface alone.
#include <shared/ctr_test.h>
#include <common.h>
#include <math.h>

NativeConfig g_config;
struct sData sdata_static;
struct Data data;

#include "platform/native_pgxp.c"
#include "platform/native_gte_core.c"
#include "platform/native_inline_c.c"
#include "game/widescreen.c"
#include "game/MATH/MATH_7_MatrixStubs.c"
#include "game/CameraView.c"
#include "game/PushBuffer.c"
#include "game/RenderLevel/LevelMesh.h"

void AddPrim(void *ot, void *primitive) { (void)ot; (void)primitive; }
void SetDrawEnv(DR_ENV *primitive, DRAWENV *drawEnv) { (void)primitive; (void)drawEnv; }

static u8 scratchpad[CTR_SCRATCHPAD_SIZE];
u8 *gCTRNativeScratchpadBase;
static int mirror, upside;
int AP_TrapMirrorCullFlip(void) { return mirror; }
int AP_TrapUpsideDown(void) { return upside; }

static struct PushBuffer Build(int view, struct CameraProjection *projection)
{
	static struct PushBuffer pb;
	static u32 ot;
	memset(&pb, 0, sizeof(pb));
	pb.ptrOT = &ot;
	pb.rect.w = 0x200;
	pb.rect.h = 0xd8;
	pb.distanceToScreen_PREV = 0x100;
	pb.pos = (SVec3){300, -40, 900};
	pb.rot.y = 256;
	const struct CameraPose pose = CameraPose_FromVectors(&pb.pos, &pb.rot);
	PushBuffer_UpdateFrustum(&pb, view, &pose);
	*projection = worldProjections[view];
	CTR_TEST_CHECK_EQ(CameraView_Mirrored(&pb), view == 0 && mirror, "only a reflection asks for the culling fix");
	return pb;
}

static bool FrontFace(const struct CameraProjection *projection)
{
	struct LevVertex vertices[] = {{.pos = {-20, -10, 100}}, {.pos = {20, -10, 100}}, {.pos = {-20, 10, 100}}, {.pos = {20, 10, 100}}};
	const LevelBlockIndices indices = {0, 1, 2, 3};
	struct LevelSurface surface = {0};
	struct LevelSurfaceView view;
	float rows[3][4];
	const float lens[] = {256, 108, 256};
	LevelSurface_Build(&surface, vertices, indices);
	CameraProjection_Rows(rows, projection->rotation, projection->translation);
	LevelSurface_Begin(&view, rows, lens);
	LevelSurface_KeepFacing(&view, CameraView_Mirrored(NULL));
	return LevelSurface_Front(surface.normal[0], view.eye, &vertices[1].pos);
}

static void TestRenderer(int renderer)
{
	CTR_TEST_SECTION(renderer == RENDERER_NATIVE ? "native renderer" : renderer == RENDERER_PGXP ? "precise retail renderer" : "retail renderer");
	g_config.renderer = renderer;
	struct CameraProjection plain, turned;
	mirror = upside = 0;
	const struct PushBuffer before = Build(0, &plain);
	const bool front = renderer == RENDERER_NATIVE && FrontFace(&plain);
	for (int effect = 0; effect < 2; ++effect)
	{
		mirror = effect == 0;
		upside = effect == 1;
		const struct PushBuffer after = Build(0, &turned);
		const int sign[] = {-1, upside ? -1 : 1, 1};
		for (int row = 0; row < 3; ++row)
		{
			CTR_TEST_CHECK_EQ(after.matrix_ViewProj.t[row], sign[row] * before.matrix_ViewProj.t[row], "position on that axis");
			for (int col = 0; col < 3; ++col)
			{
				CTR_TEST_CHECK_EQ(after.matrix_ViewProj.m[row][col], sign[row] * before.matrix_ViewProj.m[row][col], "rotation on that axis");
				if (renderer != RENDERER_NATIVE) { continue; }
				CTR_TEST_CHECK(fabs(turned.rotation[row * 3 + col] - sign[row] * plain.rotation[row * 3 + col]) < 1e-9,
				               "the unrounded view agrees");
			}
		}
		CTR_TEST_CHECK(!memcmp(&after.matrix_Camera, &before.matrix_Camera, sizeof(MATRIX)), "the camera itself stays put");
		if (renderer == RENDERER_NATIVE) { CTR_TEST_CHECK_EQ(FrontFace(&turned), front, "a surface keeps the side it shows"); }

		struct PushBuffer hud = {.rect = {0, 0, 0x200, 0xd8}}, hudTurned = hud;
		PushBuffer_SetUIProjection(&hudTurned);
		CTR_TEST_CHECK(!CameraView_Mirrored(&hudTurned), "the HUD is not reflected");
		mirror = upside = 0;
		PushBuffer_SetUIProjection(&hud);
		CTR_TEST_CHECK(!memcmp(&hud.matrix_ViewProj, &hudTurned.matrix_ViewProj, sizeof(MATRIX)), "and keeps its picture");
	}
	mirror = 1;
	Build(1, &turned);
	mirror = 0;
	Build(0, &turned);
	CTR_TEST_CHECK(!CameraView_Mirrored(NULL), "the view is ordinary again when the trap ends");
}

int main(void)
{
	gCTRNativeScratchpadBase = scratchpad;
	for (int i = 0; i < ANG_HALF_PI; i++)
	{
		const double angle = i * 6.283185307179586 / ANG_TWO_PI;
		data.trigApprox[i].sin = (s16)lround(sin(angle) * FP_ONE);
		data.trigApprox[i].cos = (s16)lround(cos(angle) * FP_ONE);
	}
	TestRenderer(RENDERER_NATIVE);
	TestRenderer(RENDERER_CLASSIC);
	TestRenderer(RENDERER_PGXP);
	return CtrTest_Summary();
}
