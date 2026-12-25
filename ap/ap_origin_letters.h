#ifndef AP_ORIGIN_LETTERS_H
#define AP_ORIGIN_LETTERS_H
/* The C, N and K of tracks from CTR Nitro Kart, as models in the slots of C, T
 * and R. For the native client and the Expanded host. Include after the engine
 * headers. */

/* Original block glyphs extruded from three convex strokes. Vertices in
 * each stroke run around its face in model X/Z order. */
static const u8 s_originStrokes[3][3][4][2] = {
    {{{25, 35}, {70, 35}, {70, 215}, {25, 215}},
     {{70, 35}, {225, 35}, {225, 80}, {70, 80}},
     {{70, 170}, {225, 170}, {225, 215}, {70, 215}}},
    {{{25, 35}, {70, 35}, {70, 215}, {25, 215}},
     {{70, 155}, {185, 35}, {185, 95}, {70, 215}},
     {{185, 35}, {230, 35}, {230, 215}, {185, 215}}},
    {{{25, 35}, {70, 35}, {70, 215}, {25, 215}},
     {{70, 100}, {177, 35}, {235, 35}, {70, 132}},
     {{70, 132}, {235, 215}, {174, 215}, {70, 164}}}
};

#define AP_GLYPH_VERTICES (3 * 6 * 2 * 3)
static struct {
    struct Model model;
    struct ModelHeader header;
    struct {
        struct ModelFrame header;
        u8 vertices[AP_GLYPH_VERTICES][3];
    } frame;
    u32 commands[AP_GLYPH_VERTICES + 2];
} s_originModels[3];

/* Builds them for the retail letters `retail`, whose size, place and one plain
 * texture they take. Free to call again: the sources may have been reloaded. */
static void AP_OriginLetters_Build(struct Model *const retail[3])
{
    static const u8 faces[6][4] = {
        {0, 1, 2, 3}, {7, 6, 5, 4}, {0, 4, 5, 1},
        {1, 5, 6, 2}, {2, 6, 7, 3}, {3, 7, 4, 0}
    };
    static const u8 triangles[] = {0, 1, 2, 0, 2, 3};
    static const char glyphs[] = "CNK";
    static u32 colors[] = {0x00808080, 0x00585858};
    static struct TextureLayout *texture[1];
    texture[0] = retail[0]->headers[0].ptrTexLayout[0];
    for (int glyph = 0; glyph < 3; ++glyph) {
        struct Model *model = &s_originModels[glyph].model;
        struct ModelHeader *header = &s_originModels[glyph].header;
        struct ModelFrame *frame = &s_originModels[glyph].frame.header;
        unsigned cursor = 0;
        model->name[0] = glyphs[glyph];
        model->id = STATIC_C + glyph;
        model->numHeaders = 1;
        model->headers = header;
        header->name[0] = glyphs[glyph];
        header->maxDistanceLOD = 0x7fff;
        header->scale = retail[glyph]->headers[0].scale;
        header->ptrCommandList = (u32)(uintptr_t)s_originModels[glyph].commands;
        header->ptrFrameData = frame;
        header->ptrTexLayout = texture;
        header->ptrColors = colors;
        frame->pos = retail[0]->headers[0].ptrFrameData->pos;
        frame->vertexOffset = sizeof *frame;
        s_originModels[glyph].commands[0] = 2;
        for (int stroke = 0; stroke < 3; ++stroke) {
            for (int face = 0; face < 6; ++face) {
                for (int j = 0; j < 6; ++j) {
                    unsigned corner = faces[face][triangles[j]];
                    const u8 *point = s_originStrokes[glyph][stroke][corner % 4];
                    u8 *vertex = s_originModels[glyph].frame.vertices[cursor];
                    vertex[0] = point[0];
                    vertex[1] = corner < 4 ? 20 : 58;
                    vertex[2] = point[1] - (point[0] >= 128);
                    s_originModels[glyph].commands[++cursor] =
                        (j % 3 == 0 ? 0x80000000u : 0) | ((j % 3 + 1u) << 16) |
                        (face < 2 ? 0 : 1u << 9) | 1u;
                }
            }
        }
        s_originModels[glyph].commands[cursor + 1] = 0xffffffffu;
    }
}

static struct Model *AP_OriginLetters_Model(int slot) { return &s_originModels[slot].model; }
#endif
