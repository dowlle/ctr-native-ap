#ifndef AP_TRIAL_LETTER_ANCHORS_H
#define AP_TRIAL_LETTER_ANCHORS_H
// Where the C, T and R of Slide Coliseum and Turbo Track stand, and the retail
// pickup test. Include after the engine's SVec3 and struct BoundingBox.

// Confirmed editor anchors, ctr-world-s16, C/T/R order. No FP8
// conversion, terrain projection or AP-box ground offset belongs here.
static const short AP_TRIAL_LETTER_POS[2][3][3] = {
    {{-5948,178,-5331}, {-7941,214,3053}, {-4507,1,8477}},
    {{-2319,1,-1555}, {-10955,1,-10325}, {-2420,1,7794}}
};
static const short AP_TRIAL_LETTER_YAW[2][3] = {
    {2662,1853,2133}, {4031,3658,1509}
};

// Retail C/T/R letters are class-4 TOUCH hitboxes. The engine first intersects
// the kart's swept 25-unit AABB with the authored BSP box, then dispatches the
// retail pickup callback. Reuse that exact predicate with the donor box moved
// to the authored trial-track position.
static int AP_TrialLetterHit(const SVec3 *prev, const SVec3 *curr,
                             const struct BoundingBox *box)
{
    const int radius=0x19;
    int minX=(prev->x<curr->x?prev->x:curr->x)-radius;
    int minY=(prev->y<curr->y?prev->y:curr->y)-radius;
    int minZ=(prev->z<curr->z?prev->z:curr->z)-radius;
    int maxX=(prev->x>curr->x?prev->x:curr->x)+radius;
    int maxY=(prev->y>curr->y?prev->y:curr->y)+radius;
    int maxZ=(prev->z>curr->z?prev->z:curr->z)+radius;
    return minX<=box->max.x && box->min.x<=maxX &&
           minY<=box->max.y && box->min.y<=maxY &&
           minZ<=box->max.z && box->min.z<=maxZ;
}
#endif
