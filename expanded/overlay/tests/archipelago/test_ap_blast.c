// Exercise both Expanded collision paths with Cortex Vortex restart points.
#include <shared/ctr_test.h>
#include <game/PROC.c>

static int hits;
static void CountHit(struct ScratchpadStruct *sps, void *target)
{
	(void)sps;
	(void)target;
	hits++;
}

static void CheckBlast(int x, int y, int z, int radiusSquared, int expected, const char *label)
{
	struct ScratchpadStruct query = {0};
	struct Instance kart = {0};
	struct Thread driver = {.inst = &kart};
	struct BSP boxes[2] = {0};
	struct BSP leaf = {0};
	query.Input1.pos.x = 5581;
	query.Input1.pos.y = 21;
	query.Input1.pos.z = 27287;
	query.Input1.hitRadiusSquared = radiusSquared;
	query.Union.ThBuckColl.funcCallback = CountHit;
	kart.matrix.t[0] = x;
	kart.matrix.t[1] = y;
	kart.matrix.t[2] = z;
	hits = 0;
	PROC_CollideHitboxWithBucket(&driver, &query, NULL);
	CTR_TEST_CHECK_EQ(hits, expected, label);

	leaf.data.leaf.bspHitboxArray = boxes;
	boxes[0].flag = BSP_HITBOX_COLLIDABLE;
	boxes[0].data.hitbox.center.x = x;
	boxes[0].data.hitbox.center.y = y;
	boxes[0].data.hitbox.center.z = z;
	hits = 0;
	PROC_PerBspLeaf_CheckInstances(&leaf, &query);
	CTR_TEST_CHECK_EQ(hits, expected, label);
}

int main(void)
{
	CheckBlast(-10773, 143, -26723, 0x19000, 0, "Cortex Vortex restart points 1 and 131");
	CheckBlast(5581, 21, -19054, 0x4000, 0, "first overflowing square");
	CheckBlast(5581, 21, 27287, 0x4000, 1, "same position");
	CheckBlast(5581, 21, 27414, 0x4000, 1, "just inside");
	CheckBlast(5581, 21, 27415, 0x4000, 0, "exact boundary");
	CheckBlast(5681, 121, 27387, 0x4000, 0, "combined distance");
	return CtrTest_Summary();
}
