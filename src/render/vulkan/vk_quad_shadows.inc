/* The sun's shadows of quads and riders on a map of our own, included by vk_scenery.inc.
 *
 * The game shadows a quad by drawing the track's own surfaces again with a picture of the
 * quad laid over them. It knows no surfaces on such a map, so nothing would be shadowed.
 * Here the light is followed as it falls. Whatever the game draws of a quad or its rider
 * into a view is drawn again as the sun sees it, into a square of its own of one depth
 * picture (the cast); a point is in shadow if the cast has something nearer the sun there.
 *
 * Where a part is needs no guessing. The game draws it with the camera's matrix times its
 * own place; the camera's is known (scenery.h), so the place is one divided by the other.
 * The parts are those of the picture being drawn, so limbs, wheels and lean are always
 * right, and pictures between two of the game's (smooth.c) need nothing of their own.
 *
 * Two things ask the cast. Our own ground does as it is shaded (scenery_pixels), taking
 * away the sun's part of the light only. What the game drew itself (the ground of a small
 * map, ramps, buildings) is shaded afterwards, by the point each pixel's depth puts it at.
 * The quads and riders are left out of that: they are drawn once more into a depth picture
 * from the camera (`own`), and a pixel that shows what is there shows one of them.
 *
 * A frame's draws are looked through before the first is made (shadow_look), as the game
 * may draw the quads before or after the moment ours go in. */

#define CAST_SIDE    1024               /* the cast, before scaling: 4 x 4 squares */
#define CAST_SQUARE  256
#define CAST_REACH   24.0f              /* metres down the sun's rays that a shadow is followed */
#define CASTERS_MOST 4096               /* parts in one view: eight whole riders at the start line are over a thousand draws */
#define FRAME_DRAWS  16384
#define SLOT_CAST    (SLOT_TEXTURES + 25)   /* as SHADE_STRUCTS has them: clear of the ground's pictures */
#define SLOT_NEARER  (SLOT_SAMPLERS + 22)

static QuadPlace frame_quads[GAME_QUADS];           /* this frame's: shadow_look */
static int frame_quad_count;
static QuadPlace frame_lit[GAME_QUADS];             /* the same on any track, for their headlights (vk_beams.inc) */
static int frame_lit_count;
static const CaptureDraw *solid_draws[FRAME_DRAWS]; /* and what may be part of one */
static const float *solid_views[FRAME_DRAWS];        /* for those in the picture of a rider: its camera's rows, else NULL */
static int solid_draw_count;

/* Towards the sun. The game's lit draws and its own shadow pictures have the same on every
 * track looked at; the baked shadows (ground_mesh.c, the Studio) use it too. */
static const float sun_way[3] = { -0.17509f, 0.82666f, -0.53477f };

/* A pass over the colour alone, its depth being read: the shadows on the game's own
 * surfaces, and the lamps. */
static struct {
    VkRenderPass pass;
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline darken, haze;
    VkSampler compare;
    Target *cast;
    int cast_readable;                  /* its layout: to be read, or to be drawn into */
    int failed;
} under;

/* As the shaders have it. Places are from the eye: a large map is 8 km wide, and floats
 * that far out are too coarse for a shadow's edge. */
typedef struct {
    float rows[16], view[4], eye[4];
    float across[4], along[4], sun[4];  /* the cast's axes; sun[3]: how many squares */
    float fog[4], fog_colour[4], ambient[4], light[4];
    float at[GAME_QUADS][4];            /* a square's middle, and half its width in metres */
    float square[GAME_QUADS][4];        /* its corner and width in the cast; metres its depth spans */
} ShadeRoom;

#define SHADE_STRUCTS \
    "cbuffer Shade : register(b1) { float4 eye_row0; float4 eye_row1; float4 eye_row2; float4 eye_row3; float4 view; float4 eye;\n" \
    "    float4 across; float4 along; float4 to_sun; float4 haze; float4 haze_colour; float4 dim; float4 bright;\n" \
    "    float4 middle[16]; float4 square[16]; };\n" \
    "Texture2D<float> cast : register(t25);\n" \
    "SamplerComparisonState nearer : register(s22);\n"

/* How much of the sun a quad takes from `p`, 0 to 1. The edge is soft, and softer the
 * farther the shadow has fallen. */
#define SHADE_CODE \
    "float taken(float3 p) {\n" \
    "  float most = 0;\n" \
    "  for (int i = 0; i < (int)to_sun.w; i++) {\n" \
    "    float3 d = p - middle[i].xyz;\n" \
    "    float down = -dot(d, to_sun.xyz), span = square[i].w;\n" \
    "    if (down < -span * 0.5 || down > 24.0) continue;\n" \
    "    float2 q = float2(dot(d, across.xyz), -dot(d, along.xyz)) / middle[i].w;\n" \
    "    if (max(abs(q.x), abs(q.y)) >= 1) continue;\n" \
    "    float wide = square[i].z, texel = 1 / dim.w;\n" \
    "    float2 at = square[i].xy + (q * 0.5 + 0.5) * wide;\n" \
    "    float2 low = square[i].xy + texel, high = square[i].xy + wide - texel;\n" \
    "    float soft = max((0.012 + 0.014 * max(down, 0)) / middle[i].w * 0.5 * wide, 1.2 * texel);\n" \
    "    float here = min(0.5 + (down - 0.02) / span, 1);\n" \
    "    float lit = 0;\n" \
    "    for (int k = 0; k < 16; k++) {\n"      /* spread evenly over a disc */ \
    "      float turn = k * 2.399963, out_to = sqrt((k + 0.5) / 16) * soft;\n" \
    "      lit += cast.SampleCmpLevelZero(nearer, clamp(at + float2(cos(turn), sin(turn)) * out_to, low, high), here);\n" \
    "    }\n" \
    "    most = max(most, (1 - lit / 16) * saturate((24.0 - down) / 8));\n"     /* a high jump's fades, not pops */ \
    "  }\n" \
    "  return most;\n" \
    "}\n"

static const char under_vertex[] =
"float4 main(uint id : SV_VertexID) : SV_Position {\n"     /* the whole view; the scissor is what is reached */
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * 2 - 1, 0, 1);\n"
"}\n";

/* `HAZE` 0: what is there times this. 1: the fog in front of it, which the shadow does not darken. */
#define UNDER_PIXELS(HAZE) \
SHADE_STRUCTS \
"Texture2D<float> depth : register(t0);\n" \
"Texture2D<float> own : register(t1);\n" \
SHADE_CODE \
"float4 main(float4 pixel : SV_Position) : SV_Target {\n" \
"  float d = depth.Load(int3(pixel.xy, 0)), mine = own.Load(int3(pixel.xy, 0));\n" \
"  if (d >= 1) discard;\n"                                      /* sky */ \
/* the point this pixel shows: where the three planes of its place and depth meet */ \
"  float2 n = (pixel.xy - view.xy) / view.zw * 2 - 1;\n" \
"  float4 a = eye_row0 - n.x * eye_row3, b = eye_row1 - n.y * eye_row3, c = eye_row2 - d * eye_row3;\n" \
"  float3 p = -(a.w * cross(b.xyz, c.xyz) + b.w * cross(c.xyz, a.xyz) + c.w * cross(a.xyz, b.xyz))\n" \
"             / dot(a.xyz, cross(b.xyz, c.xyz));\n" \
"  float w = dot(eye_row3, float4(p, 1));\n" \
"  if (mine < 1) {\n"                                           /* a quad or its rider, not something before it */ \
"    float slope = dot(eye_row2.xyz, eye_row3.xyz) / dot(eye_row3.xyz, eye_row3.xyz), base = eye_row2.w - slope * eye_row3.w;\n" \
"    if (abs(base / (mine - slope) - w) < 0.003 + 0.000002 * w * w) discard;\n" \
"  }\n" \
"  float dark = taken(p);\n" \
"  if (dark < 0.004) discard;\n" \
"  float3 left = lerp(1, dim.rgb / max(dim.rgb + bright.rgb * to_sun.y, 0.001), dark);\n"     /* the light of the sky alone */ \
"  float clear = saturate(w * haze.x + haze.y);\n" \
"  return float4(" #HAZE " ? haze_colour.rgb * (1 - clear) * (1 - left) : left, 1);\n" \
"}\n"
static const char under_pixels[] = UNDER_PIXELS(0);
static const char haze_pixels[] = UNDER_PIXELS(1);

/* ---- which draws are parts of quads -------------------------------------- */

/* What is remembered of a piece of model data: its size, and whether it has been seen
 * standing still somewhere (an object of the track's: its shadow is a baked one). */
typedef struct {
    float low[3], high[3];
    float place[3];
    uint32_t at, stride;                /* what this was worked out for */
    unsigned seen_there;                /* the last frame it was at `place` */
    short still;                        /* frames */
    char measured;                      /* 1 yes, 2 far larger than any quad, 3 its points cannot be read */
    char part;                          /* the game has drawn it in a quad's shadow picture */
    short rides, stands;                /* how often it was seen going along with a quad, or staying as one went by */
    struct { float at[3], quad[3]; uint32_t body; unsigned frame; } beside[6];      /* where it was beside which quad */
} Piece;
static Piece pieces[BLOB_IDS];

static void forget_pieces(void)
{
    memset(pieces, 0, sizeof pieces);
}

/* The points must be plain floats at the start of each vertex, as the game's models have them. */
static int plain_points(const Shader *vs)
{
    unsigned i;

    for (i = 0; i < vs->length && vs->declaration[i] != 0xFFFFFFFFu; i++)
        if (vs->declaration[i] >> 29 == 2)
            return !(vs->declaration[i] & 0x10000000u) && ((vs->declaration[i] >> 16) & 255) == 0x32;
        else if (vs->declaration[i] >> 29 == 1 && (vs->declaration[i] & 15))
            return 0;
    return 0;
}

static void measure(Piece *p, const Shader *vs, const Blob *b, uint32_t stride, uint32_t vertices)
{
    const uint8_t *data;
    uint32_t v;
    int k;

    if (p->measured && p->at == b->at && p->stride == stride)
        return;
    p->at = b->at;
    p->stride = stride;
    p->measured = 3;
    if (!plain_points(vs) || stride < 12 || !vertices || (uint64_t)vertices * stride > b->bytes)
        return;
    /* what lasts one frame is still in the frame: reading it back from the card's memory is very slow */
    data = p >= pieces && p < pieces + BLOB_IDS ? vertex_buffer.at + b->at : b->data;
    memcpy(p->low, data, 12);
    memcpy(p->high, data, 12);
    p->measured = 1;
    for (v = 1; v < vertices; v++) {
        float at[3];
        memcpy(at, data + (size_t)v * stride, 12);
        for (k = 0; k < 3; k++) {
            if (at[k] < p->low[k]) p->low[k] = at[k];
            if (at[k] > p->high[k]) p->high[k] = at[k];
            if (!(p->high[k] - p->low[k] < 400.0f)) {
                p->measured = 2;
                return;
            }
        }
    }
}

/* From a model's own points to the world: three rows, or 0 if the matrix is no such thing. */
static int place_of(const double camera[16], const float (*rows)[4], double out[12])
{
    static const int use[3] = { 0, 1, 3 };      /* across, up and along the view: the depth row adds nothing */
    double a[9], b[9], det;
    int i, j, k;

    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++)
            a[i * 3 + j] = camera[use[i] * 4 + j];
    for (i = 0; i < 3; i++)
        for (j = 0; j < 3; j++) {
            int r = (j + 1) % 3, s = (j + 2) % 3, c = (i + 1) % 3, e = (i + 2) % 3;
            b[i * 3 + j] = a[r * 3 + c] * a[s * 3 + e] - a[r * 3 + e] * a[s * 3 + c];
        }
    det = a[0] * b[0] + a[1] * b[3] + a[2] * b[6];
    if (!(fabs(det) > 1e-9))
        return 0;
    for (i = 0; i < 3; i++)
        for (k = 0; k < 4; k++) {
            double sum = 0;
            for (j = 0; j < 3; j++)
                sum += b[i * 3 + j] * (rows[96 + use[j]][k] - (k == 3 ? camera[use[j] * 4 + 3] : 0.0));
            out[i * 4 + k] = sum / det;
            if (!isfinite(out[i * 4 + k]))
                return 0;
        }
    return 1;
}

static int is_picture_draw(const CaptureDraw *d)
{
    return d->target.width == 256 && d->target.height == 256 && d->viewport[0] == 1 && d->viewport[1] == 1
           && d->viewport[2] == 254 && d->viewport[3] == 254;
}

/* The sign with a rider's number over the others' heads: a card the game makes anew each frame, up to 3 m
 * wide, turned to the camera. It is drawn as solid as the quads are, so it had a shadow like theirs: a long
 * one, that came and went with the sign. Sparks and dust are such cards too.
 * So is a whole rider, when the game shows a picture of them and their quad instead (an impostor: docs\scene-drawing.md): one
 * who has just been put back on the track is see-through that way. That card is drawn solid, without blending, and as it faces
 * the camera and not the sun, its shadow was a long smear. The parts in the picture have the right one (`view` below). */
static int is_card(const CaptureDraw *d)
{
    return d->stream_blob[0] & BLOB_PASSING && d->vertices <= 6;
}

/* The draws of a frame that may be parts of quads: solid, on the screen, placed by a matrix. A quad just put
 * back on the track may be see-through for a while: what is known to be a part of one is taken all the same.
 * `view`: the camera of the picture of a rider being drawn, all 0 or NULL if none is. */
static void shadow_look(const CaptureDraw *d, const float *view)
{
    uint32_t blob = d->stream_blob[0];
    int known = blob && !(blob & BLOB_PASSING) && blob < BLOB_IDS && pieces[blob].rides > pieces[blob].stands + 3;

    if (view && CAPTURE_IS_SEEN(view)) {
        if ((d->depth_write || known) && !is_card(d) && blob && d->vertices && solid_draw_count < FRAME_DRAWS) {
            solid_views[solid_draw_count] = view;
            solid_draws[solid_draw_count++] = d;
        }
    } else if (is_picture_draw(d)) {
        if (blob && !(blob & BLOB_PASSING) && blob < BLOB_IDS)
            pieces[blob].part = 1;
    } else if (d->target.width == 640 && d->target.height == 480 && d->depth_test && (d->depth_write || known)
               && !(is_card(d) && d->blend) && blob && d->vertices && solid_draw_count < FRAME_DRAWS) {
        solid_views[solid_draw_count] = NULL;
        solid_draws[solid_draw_count++] = d;
    }
}

typedef struct {
    const CaptureDraw *d;
    const float (*constants)[4];
    double place[12];                   /* its points to metres from the eye */
    float at[3], radius;                /* the ball it is in, from the eye */
    int quad;
    enum { PART, CARD, PICTURED } kind; /* a card casts nothing; what is in a picture is not seen in the view */
} Caster;
static Caster casters[CASTERS_MOST];
static int caster_count;

static int nearest_quad(const float at[3], const double eye[3], float *how_far)
{
    int i, k, best = -1;

    *how_far = 1e30f;                   /* metres, squared */
    for (i = 0; i < frame_quad_count; i++) {
        float gone = 0;
        for (k = 0; k < 3; k++) {
            float gap = (float)(at[k] + eye[k] - frame_quads[i].at[k]);
            gone += gap * gap;
        }
        if (gone < *how_far) {
            *how_far = gone;
            best = i;
        }
    }
    return best;
}

/* A shader that bends its model takes each bone's place from the constants too, and the
 * model's own matrix may then be the camera's alone. So: a bone (three rows of a turn and a
 * place) that is on a quad. */
static int bones_on_a_quad(const float (*constants)[4], const double eye[3], Caster *out)
{
    int i, j, k, quad;
    float gone;

    for (i = 0; i + 2 < 96; i++) {
        float at[3];
        for (j = 0; j < 3; j++) {
            const float *r = constants[i + j], *next = constants[i + (j + 1) % 3];
            if (fabsf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] - 1) > 0.02f
                || fabsf(r[0] * next[0] + r[1] * next[1] + r[2] * next[2]) > 0.02f)
                break;
        }
        if (j < 3)
            continue;
        for (j = 0; j < 3; j++) {
            const double *m = out->place + 4 * j;
            at[j] = (float)m[3];
            for (k = 0; k < 3; k++)
                at[j] += (float)m[k] * constants[i + k][3];
        }
        quad = nearest_quad(at, eye, &gone);
        if (quad >= 0 && gone < 9) {
            memcpy(out->at, at, sizeof at);
            out->radius = 1.3f;
            return quad;
        }
    }
    return -1;
}

/* Whether a piece within reach of a quad is one of its parts, or something of the track's that the quad goes by.
 * Each time the quad has gone a metre from where the two were seen together, the piece has either come along or
 * stayed. Many things of the track look alike (a row of posts), and so do a quad's tyres: one may be just where
 * another was. What could be either then says nothing. */
static int comes_along(Piece *p, const float at[3], const QuadPlace *quad)
{
    int i, k, along = -1, stayed = -1, known = 0, spare = 0;

    if (abs(p->rides - p->stands) >= 20)
        return p->rides > p->stands;
    for (i = 0; i < 6; i++) {
        float gone = 0, moved = 0, off = 0;

        if (p->beside[i].body != quad->body || s_frame - p->beside[i].frame > 240) {
            p->beside[i].body = 0;
            spare = i;
            continue;
        }
        for (k = 0; k < 3; k++) {
            float q = quad->at[k] - p->beside[i].quad[k], m = at[k] - p->beside[i].at[k];
            gone += q * q;
            moved += m * m;
            off += (m - q) * (m - q);
        }
        if (gone < 1) {
            known |= off < 0.1f * 0.1f || moved < 0.1f * 0.1f;
        } else if (gone < 4 * 4) {
            if (off < 0.45f * 0.45f)
                along = i;
            if (moved < 0.1f * 0.1f)
                stayed = i;
        } else {
            p->beside[i].body = 0;
            spare = i;
        }
    }
    if (along >= 0 && stayed < 0)
        p->rides++;
    if (stayed >= 0 && along < 0)
        p->stands++;
    if (along >= 0 || stayed >= 0)
        spare = along >= 0 ? along : stayed;
    else if (known)
        spare = -1;
    if (spare >= 0) {
        memcpy(p->beside[spare].at, at, sizeof p->beside[spare].at);
        memcpy(p->beside[spare].quad, quad->at, sizeof quad->at);
        p->beside[spare].body = quad->body;
        p->beside[spare].frame = s_frame;
    }
    return p->rides >= p->stands;
}

/* The quad this draw belongs to, or -1. */
static int belongs(const CaptureDraw *d, const Shader *vs, const float (*constants)[4], const double camera[16],
                   const double eye[3], Caster *out)
{
    const Blob *b = blob_of(d->stream_blob[0]);
    int kept_piece = !(d->stream_blob[0] & BLOB_PASSING), best, i, k;
    Piece passing_piece, *p = &passing_piece;
    float nearest, middle[3], half[3];
    double origin[3];

    if (!b->placed)
        return -1;
    if (kept_piece)
        p = &pieces[d->stream_blob[0]];
    else
        memset(p, 0, sizeof *p);
    measure(p, vs, b, d->stream_stride[0], d->vertices);
    if (p->measured == 2 || !place_of(camera, constants, out->place))
        return -1;
    for (k = 0; k < 3; k++) {
        middle[k] = p->measured == 1 ? 0.5f * (p->low[k] + p->high[k]) : 0;
        half[k] = p->measured == 1 ? 0.5f * (p->high[k] - p->low[k]) : 0.8f;
    }
    out->radius = 0;
    for (i = 0; i < 3; i++) {
        const double *m = out->place + 4 * i;
        double size = 0;
        origin[i] = m[3] + eye[i];
        out->at[i] = (float)(m[0] * middle[0] + m[1] * middle[1] + m[2] * middle[2] + m[3]);
        for (k = 0; k < 3; k++)
            size += fabs(m[k]) * half[k];
        out->radius += (float)(size * size);
    }
    out->radius = sqrtf(out->radius);
    if (!(out->radius < 3.0f))
        return -1;
    best = nearest_quad(out->at, eye, &nearest);
    if (vs->bends) {
        out->radius += 0.4f;            /* its limbs reach out of the pose it was measured in */
        return nearest < 16 ? best : bones_on_a_quad(constants, eye, out);
    }
    if (out->kind == PICTURED)          /* nothing else is in the picture */
        return nearest < 16 ? best : -1;
    if (kept_piece) {
        float moved = 0;
        for (k = 0; k < 3; k++)
            moved += (float)((origin[k] - p->place[k]) * (origin[k] - p->place[k]));
        if (p->seen_there && moved < 0.03f * 0.03f) {
            if (p->seen_there != s_frame && nearest > 25 && p->still < 100)
                p->still++;
            p->seen_there = s_frame;
        } else if (nearest > 25 && s_frame - p->seen_there > 2) {
            for (k = 0; k < 3; k++)
                p->place[k] = (float)origin[k];
            p->seen_there = s_frame;
            p->still = 0;
        }
        if (!p->part && p->rides <= p->stands && p->still >= 20 && s_frame - p->seen_there <= 2)
            return -1;                  /* it stands on the track */
        if (!p->part && nearest < 16) {
            float world[3];
            for (k = 0; k < 3; k++)
                world[k] = (float)(out->at[k] + eye[k]);
            if (!comes_along(p, world, &frame_quads[best]))
                return -1;
        }
    }
    return nearest < 16 ? best : -1;
}

/* ---- the pass over the colour --------------------------------------------- */

static void make_under_pass(void)
{
    VkAttachmentDescription colour = { 0 };
    VkAttachmentReference used = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription subpass = { 0 };
    VkRenderPassCreateInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };

    if (under.pass)
        return;
    colour.format = VK_FORMAT_R8G8B8A8_UNORM;
    colour.samples = VK_SAMPLE_COUNT_1_BIT;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colour.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    colour.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    colour.initialLayout = colour.finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &used;
    pass.attachmentCount = 1;
    pass.pAttachments = &colour;
    pass.subpassCount = 1;
    pass.pSubpasses = &subpass;
    CHECK(vkCreateRenderPass(device, &pass, NULL, &under.pass));
}

/* One triangle over the view, its colour put on what is there: `from` times it, plus what is there times `to`. */
static VkPipeline over_pipeline(VkPipelineLayout layout, VkShaderModule vs, VkShaderModule ps, VkBlendFactor from, VkBlendFactor to)
{
    VkPipelineShaderStageCreateInfo stages[2];
    VkPipelineVertexInputStateCreateInfo input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo samples = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState blend = { 0 };
    VkPipelineColorBlendStateCreateInfo blending = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState moving[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkPipeline out = VK_NULL_HANDLE;
    int i;

    make_under_pass();                  /* lamps and the track's light come here with no quad in sight */
    memset(stages, 0, sizeof stages);
    for (i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = i ? ps : vs;
        stages[i].pName = "main";
    }
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    blend.blendEnable = VK_TRUE;
    blend.srcColorBlendFactor = from;
    blend.dstColorBlendFactor = to;
    blend.colorBlendOp = VK_BLEND_OP_ADD;
    blend.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    blend.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blend.alphaBlendOp = VK_BLEND_OP_ADD;
    blend.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    blending.attachmentCount = 1;
    blending.pAttachments = &blend;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = moving;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pColorBlendState = &blending;
    info.pDynamicState = &dynamic;
    info.layout = layout;
    info.renderPass = under.pass;
    CHECK(vkCreateGraphicsPipelines(device, pipeline_cache, 1, &info, NULL, &out));
    return out;
}

/* The bindings of SHADE_STRUCTS, for whoever's layout has them too. */
static void shade_bindings(VkDescriptorSetLayoutBinding out[3])
{
    memset(out, 0, 3 * sizeof *out);
    out[0].binding = SLOT_DRAW;
    out[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    out[1].binding = SLOT_CAST;
    out[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    out[2].binding = SLOT_NEARER;
    out[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    out[2].pImmutableSamplers = &under.compare;
    for (int i = 0; i < 3; i++) {
        out[i].descriptorCount = 1;
        out[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
}

/* Points `set` at `slot`'s room for a ShadeRoom, and at the cast. */
static void write_shade(VkDescriptorSet set, int slot)
{
    VkDescriptorBufferInfo room = { frames[slot].uniforms.buffer, 0, sizeof(ShadeRoom) };
    VkDescriptorImageInfo image = { VK_NULL_HANDLE, under.cast->depth.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet write[2] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET } };

    write[0].dstSet = write[1].dstSet = set;
    write[0].descriptorCount = write[1].descriptorCount = 1;
    write[0].dstBinding = SLOT_DRAW;
    write[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    write[0].pBufferInfo = &room;
    write[1].dstBinding = SLOT_CAST;
    write[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write[1].pImageInfo = &image;
    vkUpdateDescriptorSets(device, 2, write, 0, NULL);
}

static const CaptureTarget cast_target = { CAST_BIT | 0x100, CAST_BIT | 0x200, CAST_SIDE, CAST_SIDE };
static const CaptureTarget own_target = { CAST_BIT | 0x300, CAST_BIT | 0x400, 640, 480 };

static void make_under(void)
{
    VkDescriptorSetLayoutBinding binding[5];
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkSamplerCreateInfo sampling = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkFormatProperties can;
    VkShaderModule vs, dark, haze;
    int i;

    if (under.pass)
        return;
    make_under_pass();
    vkGetPhysicalDeviceFormatProperties(physical, VK_FORMAT_D32_SFLOAT, &can);
    sampling.magFilter = sampling.minFilter =
        can.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    sampling.addressModeU = sampling.addressModeV = sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    sampling.compareEnable = VK_TRUE;
    sampling.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    CHECK(vkCreateSampler(device, &sampling, NULL, &under.compare));
    under.cast = target_of(&cast_target);
    shade_bindings(binding);
    memset(binding + 3, 0, 2 * sizeof *binding);
    for (i = 3; i < 5; i++) {                       /* the view's depth, and that of the quads alone */
        binding[i].binding = SLOT_TEXTURES + i - 3;
        binding[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        binding[i].descriptorCount = 1;
        binding[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    slots.bindingCount = 5;
    slots.pBindings = binding;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &under.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &under.slots;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &under.layout));
    vs = make_module(under_vertex, 0);
    dark = make_module(under_pixels, 1);
    haze = make_module(haze_pixels, 1);
    if (!vs || !dark || !haze) {
        fprintf(stderr, "[QUADSHADOW] a shader would not build: quads have no shadows on what the game draws\n");
        under.failed = 1;
        return;
    }
    under.darken = over_pipeline(under.layout, vs, dark, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_SRC_COLOR);
    under.haze = over_pipeline(under.layout, vs, haze, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);
}

/* A descriptor set for this frame only. */
static VkDescriptorSet passing_set(VkDescriptorSetLayout slots)
{
    VkDescriptorSetAllocateInfo info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorSet set = VK_NULL_HANDLE;

    info.descriptorPool = now->descriptors;
    info.descriptorSetCount = 1;
    info.pSetLayouts = &slots;
    return vkAllocateDescriptorSets(device, &info, &set) == VK_SUCCESS ? set : VK_NULL_HANDLE;
}

static void show_depth(VkDescriptorSet set, int binding, VkImageView view)
{
    VkDescriptorImageInfo image = { VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
}

static void depth_readable(Target *t, int readable)
{
    change_layout(t->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  readable ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                  readable ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
}

/* Starts drawing over `t`'s colour, its depth to be read. */
static void begin_over(Target *t, const VkViewport *vp, const VkRect2D *inside)
{
    VkRenderPassBeginInfo begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };

    end_pass();
    if (!t->colour_only) {
        VkFramebufferCreateInfo frame = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
        frame.renderPass = under.pass;
        frame.attachmentCount = 1;
        frame.pAttachments = &t->color.view;
        frame.width = t->width;
        frame.height = t->height;
        frame.layers = 1;
        CHECK(vkCreateFramebuffer(device, &frame, NULL, &t->colour_only));
    }
    depth_readable(t, 1);
    begin.renderPass = under.pass;
    begin.framebuffer = t->colour_only;
    begin.renderArea.extent.width = t->width;
    begin.renderArea.extent.height = t->height;
    vkCmdBeginRenderPass(now->cb, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(now->cb, 0, 1, vp);
    vkCmdSetScissor(now->cb, 0, 1, inside);
}

static void end_over(Target *t)
{
    vkCmdEndRenderPass(now->cb);
    wait_for_earlier();
    depth_readable(t, 0);
}

/* ---- the cast --------------------------------------------------------------- */

static int build_vertex_shader(Shader *vs);
static int find_shader(uint32_t handle);
static void draw_one(const CaptureDraw *d, const float (*over)[4]);

static void clear_depth(Target *t)
{
    VkClearAttachment what = { VK_IMAGE_ASPECT_DEPTH_BIT };
    VkClearRect where = { { { 0, 0 }, { t->width, t->height } }, 0, 1 };

    what.clearValue.depthStencil.depth = 1;
    begin_pass(t);
    vkCmdClearAttachments(now->cb, 1, &what, 1, &where);
}

/* The parts of quads the game draws in the view `area` of this frame, and in the pictures of riders it shows there on
 * cards. Those are not drawn in every frame, nor again for a picture between two: their parts are where the quad was as the
 * game drew them, and go where it is now. */
/* The game draws many parts more than once: the paint, then the mud and the shine over it. One of them is enough. */
static uint16_t caster_at[8192];        /* 1 + which; found by what it is */

static int cast_already(const Caster *c, int bends, uint32_t *free_at)
{
    const CaptureDraw *d = c->d;
    uint32_t h = d->stream_blob[0] * 2654435761u ^ d->index_blob * 40503u ^ d->count, k;
    const uint32_t *place = (const uint32_t *)c->constants[96];

    for (k = 0; k < 16; k++)
        h = (h ^ place[k]) * 16777619u;
    for (h ^= h >> 15; caster_at[h &= 8191]; h++) {
        const Caster *o = &casters[caster_at[h] - 1];

        if (o->d->stream_blob[0] == d->stream_blob[0] && o->d->index_blob == d->index_blob && o->d->count == d->count
            && o->d->alpha_test == d->alpha_test && o->d->cull == d->cull && !memcmp(o->constants[96], place, 64)
            && (!bends || !memcmp(o->constants, c->constants, 96 * 16)))
            return 1;
    }
    *free_at = h;
    return 0;
}

static void from_eye(const float rows[16], const double eye[3], double *out)
{
    int i, k;

    for (i = 0; i < 16; i++)
        out[i] = rows[i];
    for (i = 0; i < 4; i++)
        for (k = 0; k < 3; k++)
            out[i * 4 + 3] += out[i * 4 + k] * eye[k];
}

static void find_casters(const float rows[16], const double eye[3], const uint32_t area[4])
{
    double camera[16], small[16];       /* from the eye */
    const float *view = NULL;
    int whole[GAME_QUADS] = { 0 }, pictured[GAME_QUADS] = { 0 }, i, j, k;
    uint32_t slot = 0;

    from_eye(rows, eye, camera);
    caster_count = 0;
    memset(caster_at, 0, sizeof caster_at);
    for (i = 0; i < solid_draw_count && caster_count < CASTERS_MOST; i++) {
        const CaptureDraw *d = solid_draws[i];
        const Blob *constants = blob_of(d->constants_blob);
        Caster *c = &casters[caster_count];
        uint32_t mine[4];
        int vs;

        Draw_Area(&d->target, d->viewport, mine);
        if ((!solid_views[i] && memcmp(mine, area, sizeof mine)) || !constants->data || constants->bytes < CAPTURE_CONSTANTS)
            continue;
        /* The sheet laid over the screen in a boost is drawn as solid as a quad is. Taken for a part of one, two metres
         * wide and right at the camera, it cast a square shadow at the bottom of the screen. */
        if (!solid_views[i] && is_flat(d, (const float (*)[4])constants->data))
            continue;
        vs = find_shader(d->vertex_shader);
        if (vs < 0 || !build_vertex_shader(&shaders[vs]) || !shaders[vs].world)
            continue;
        c->d = d;
        c->constants = (const float (*)[4])constants->data;
        if (cast_already(c, shaders[vs].bends, &slot))
            continue;
        c->kind = solid_views[i] ? PICTURED : is_card(d) ? CARD : PART;
        if (solid_views[i] && solid_views[i] != view)
            from_eye(view = solid_views[i], eye, small);
        c->quad = belongs(d, &shaders[vs], c->constants, solid_views[i] ? small : camera, eye, c);
        if (c->quad < 0)
            continue;
        for (k = 0; k < 3 && c->kind == PICTURED; k++) {
            float gone = frame_quads[c->quad].at[k] - frame_quads[c->quad].drawn[k];

            c->at[k] += gone;
            c->place[k * 4 + 3] += gone;
        }
        whole[c->quad] += c->kind == PART;
        pictured[c->quad] += c->kind == PICTURED;
        caster_at[slot] = (uint16_t)(1 + caster_count);
        caster_count++;
    }
    for (i = j = 0; i < caster_count; i++)      /* a quad that is there as it is needs no picture */
        if (casters[i].kind != PICTURED || whole[casters[i].quad] < pictured[casters[i].quad])
            casters[j++] = casters[i];
    caster_count = j;
}

/* A quad keeps its square in the cast. Put back on the track, it blinks: the game leaves it out of some frames,
 * or half of it. Its shadow would blink too, and not in step; so the square is left as it was for a while when
 * the quad is there but was not drawn, or not whole, and goes where the quad goes. */
#define HELD_MS 600.0
static struct {
    uint32_t body, area[4];
    double when;                        /* its parts were last drawn, by clock_ms */
    int parts;
    float half, deep;
} squares_of[16];

static int room_squares;                /* in the view last drawn: for the tests */

static int square_for(uint32_t body, const uint32_t area[4], double when)
{
    int i, best = 0;

    for (i = 0; i < 16; i++) {
        if (squares_of[i].body == body && !memcmp(squares_of[i].area, area, sizeof squares_of[i].area))
            return i;
        if (squares_of[i].when < squares_of[best].when)
            best = i;
    }
    memset(&squares_of[best], 0, sizeof squares_of[best]);
    squares_of[best].body = body;
    memcpy(squares_of[best].area, area, sizeof squares_of[best].area);
    squares_of[best].when = when - 2 * HELD_MS;
    return best;
}

static void clear_square(Target *t, int square)
{
    int side = CAST_SQUARE * (int)t->width / CAST_SIDE;
    VkClearAttachment what = { VK_IMAGE_ASPECT_DEPTH_BIT };
    VkClearRect where = { { { square % 4 * side, square / 4 * side }, { (uint32_t)side, (uint32_t)side } }, 0, 1 };

    what.clearValue.depthStencil.depth = 1;
    begin_pass(t);
    vkCmdClearAttachments(now->cb, 1, &what, 1, &where);
}

/* Draws the quads of this view into the cast and `own`, and fills in where each is. */
static void make_cast(const float rows[16], const double eye[3], const uint32_t area[4], ShadeRoom *room, int *shown)
{
    static float turned[CAPTURE_CONSTANTS / 16][4];
    float reach[GAME_QUADS] = { 0 }, deep[GAME_QUADS] = { 0 };
    int square_of[GAME_QUADS], fresh[GAME_QUADS] = { 0 }, parts[GAME_QUADS] = { 0 }, cards[GAME_QUADS] = { 0 }, squares = 0, i, j, k, tests = test_open;
    double when = clock_ms();
    float *x = room->across, *y = room->along;
    Target *t, *own;

    memcpy(room->sun, sun_way, sizeof sun_way);
    x[0] = sun_way[2]; x[1] = 0; x[2] = -sun_way[0];
    {
        float length = sqrtf(x[0] * x[0] + x[2] * x[2]);
        x[0] /= length;
        x[2] /= length;
    }
    y[0] = sun_way[1] * x[2] - sun_way[2] * x[1];
    y[1] = sun_way[2] * x[0] - sun_way[0] * x[2];
    y[2] = sun_way[0] * x[1] - sun_way[1] * x[0];
    *shown = room_squares = 0;
    find_casters(rows, eye, area);
    if (now->uniform_used + (size_t)caster_count * 2 * (CAPTURE_CONSTANTS + 512) + (4u << 20) > UNIFORM_ROOM)
        return;                         /* the frame's own draws first */

    /* each quad's square is as wide as its parts need: a rider thrown off is still on it */
    for (i = 0; i < caster_count; i++) {
        const Caster *c = &casters[i];
        float d[3], u = 0, v = 0, w = 0;

        if (c->kind == CARD) {
            cards[c->quad]++;
            continue;
        }
        for (k = 0; k < 3; k++) {
            d[k] = (float)(c->at[k] + eye[k] - frame_quads[c->quad].at[k]);
            u += d[k] * x[k];
            v += d[k] * y[k];
            w += d[k] * sun_way[k];
        }
        reach[c->quad] = fmaxf(reach[c->quad], fmaxf(fabsf(u), fabsf(v)) + c->radius);
        deep[c->quad] = fmaxf(deep[c->quad], fabsf(w) + c->radius);
        parts[c->quad]++;
    }
    for (i = 0; i < frame_quad_count; i++) {
        float half = reach[i] + 0.15f;
        int s = square_of[i] = square_for(frame_quads[i].body, area, when);
        int held = when - squares_of[s].when < HELD_MS && when >= squares_of[s].when;

        if (!parts[i] && !held && !(cards[i] && squares_of[s].parts))
            continue;       /* shown on a card, it keeps the last one until its picture is drawn again */
        fresh[i] = parts[i] && !(held && parts[i] * 5 < squares_of[s].parts * 3);
        if (fresh[i]) {
            squares_of[s].half = half < 1.5f ? 1.5f : ceilf(half * 2) / 2;      /* in steps, so that its grain does not crawl */
            squares_of[s].deep = 2 * (ceilf(deep[i]) + 0.5f);
            squares_of[s].parts = parts[i];
            squares_of[s].when = when;
        }
        j = squares++;
        for (k = 0; k < 3; k++)
            room->at[j][k] = (float)(frame_quads[i].at[k] - eye[k]);
        room->at[j][3] = squares_of[s].half;
        room->square[j][0] = (float)(s % 4) / 4;
        room->square[j][1] = (float)(s / 4) / 4;
        room->square[j][2] = 0.25f;
        room->square[j][3] = squares_of[s].deep;
    }
    if (!squares)
        return;
    room->sun[3] = (float)squares;
    *shown = squares;
    room_squares = squares;

    test_open = 0;                      /* these are not the draws the game is counting */
    end_pass();
    if (under.cast_readable)
        depth_readable(under.cast, 0);
    under.cast_readable = 0;
    t = use_target(&cast_target);
    for (i = 0; i < frame_quad_count; i++)
        if (fresh[i])
            clear_square(t, square_of[i]);
    for (i = 0; i < caster_count; i++) {
        const Caster *c = &casters[i];
        CaptureDraw copy = *c->d;
        float at[4], deep_to = squares_of[square_of[c->quad]].deep;

        if (!fresh[c->quad] || c->kind == CARD)
            continue;
        for (k = 0; k < 3; k++)
            at[k] = (float)(frame_quads[c->quad].at[k] - eye[k]);
        at[3] = squares_of[square_of[c->quad]].half;

        memcpy(turned, c->constants, CAPTURE_CONSTANTS);
        for (j = 0; j < 3; j++) {       /* across, up, and down the sun's rays, from the quad's middle */
            const float *axis = j == 0 ? x : j == 1 ? y : sun_way;
            double scale_by = j == 2 ? -1.0 / deep_to : 1.0 / at[3];
            for (k = 0; k < 4; k++) {
                double sum = 0;
                for (int m = 0; m < 3; m++)
                    sum += axis[m] * (c->place[m * 4 + k] - (k == 3 ? at[m] : 0));
                turned[96 + j][k] = (float)(sum * scale_by + (j == 2 && k == 3 ? 0.5 : 0));
            }
        }
        turned[99][0] = turned[99][1] = turned[99][2] = 0;
        turned[99][3] = 1;
        copy.target = cast_target;
        copy.viewport[0] = (uint32_t)(square_of[c->quad] % 4) * CAST_SQUARE;
        copy.viewport[1] = (uint32_t)(square_of[c->quad] / 4) * CAST_SQUARE;
        copy.viewport[2] = copy.viewport[3] = CAST_SQUARE;
        copy.depth_func = 0x203;
        copy.depth_write = 1;           /* one that is see-through for now has one too */
        copy.cull = 0;                  /* what is thin has a shadow whichever way it faces */
        copy.blend = 0;
        copy.color_write = 0;
        draw_one(&copy, (const float (*)[4])turned);
    }
    end_pass();
    depth_readable(t, 1);
    under.cast_readable = 1;

    own = use_target(&own_target);
    clear_depth(own);
    for (i = 0; i < caster_count; i++) {
        CaptureDraw copy = *casters[i].d;

        if (casters[i].kind == PICTURED)
            continue;
        copy.target = own_target;
        copy.depth_func = 0x203;
        copy.blend = 0;
        copy.color_write = 0;
        draw_one(&copy, casters[i].constants);
    }
    end_pass();
    test_open = tests;
}

static int lamp_reach(const float rows[16], const VkViewport *vp, const VkRect2D *inside, const float *lamp, VkRect2D *out);

/* The shadows on what the game has drawn itself in this view of `t`. */
static void shade_the_games(Target *t, const float rows[16], const double eye[3], const ShadeRoom *room, uint32_t offset,
                            const VkViewport *vp, const VkRect2D *inside)
{
    VkDescriptorSet set;
    Target *own = target_of(&own_target);
    int i, k, any = 0, left = 0, top = 0, right = 0, bottom = 0;
    VkRect2D part;

    for (i = 0; i < (int)room->sun[3]; i++) {       /* where on the screen a shadow can be */
        float ball[4];
        for (k = 0; k < 3; k++)
            ball[k] = (float)(room->at[i][k] + eye[k] - sun_way[k] * CAST_REACH / 2);
        ball[3] = CAST_REACH / 2 + room->at[i][3];
        if (rows[12] * ball[0] + rows[13] * ball[1] + rows[14] * ball[2] + rows[15] < -1.8f * ball[3]
            || !lamp_reach(rows, vp, inside, ball, &part))
            continue;
        if (!any || part.offset.x < left) left = part.offset.x;
        if (!any || part.offset.y < top) top = part.offset.y;
        if (!any || part.offset.x + (int)part.extent.width > right) right = part.offset.x + (int)part.extent.width;
        if (!any || part.offset.y + (int)part.extent.height > bottom) bottom = part.offset.y + (int)part.extent.height;
        any = 1;
    }
    if (!any || under.failed || !(set = passing_set(under.slots)))
        return;
    part.offset.x = left;
    part.offset.y = top;
    part.extent.width = (uint32_t)(right - left);
    part.extent.height = (uint32_t)(bottom - top);
    write_shade(set, (int)(now - frames));
    show_depth(set, SLOT_TEXTURES, t->depth.view);
    show_depth(set, SLOT_TEXTURES + 1, own->depth.view);
    end_pass();
    depth_readable(own, 1);
    begin_over(t, vp, &part);
    vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.layout, 0, 1, &set, 1, &offset);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.darken);
    vkCmdDraw(now->cb, 3, 1, 0, 0);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.haze);
    vkCmdDraw(now->cb, 3, 1, 0, 0);
    end_over(t);
    depth_readable(own, 0);
}

/* Everything about light and shadow in this view: the quads' cast, the shadows on what the
 * game drew, and what our ground needs to be shaded, whose place in this frame's constants
 * is returned. */
static uint32_t light_view(Target *t, const SceneryCamera *camera, const uint32_t area[4], const VkViewport *vp, const VkRect2D *inside)
{
    ShadeRoom room;
    double eye[3];
    uint32_t offset;
    int i, k, shown = 0;
    static unsigned views;

    make_under();
    memset(&room, 0, sizeof room);
    GroundCamera_Eye(camera->rows, eye);
    if (frame_quad_count)
        make_cast(camera->rows, eye, area, &room, &shown);
    memcpy(room.rows, camera->rows, sizeof room.rows);
    for (i = 0; i < 4; i++) {
        double sum = camera->rows[i * 4 + 3];
        for (k = 0; k < 3; k++)
            sum += camera->rows[i * 4 + k] * eye[k];
        room.rows[i * 4 + 3] = (float)sum;
    }
    room.view[0] = vp->x;
    room.view[1] = vp->y;
    room.view[2] = vp->width;
    room.view[3] = vp->height;
    memcpy(room.sun, sun_way, sizeof sun_way);
    memcpy(room.fog, camera->fog, sizeof camera->fog);
    memcpy(room.fog_colour, camera->fog_colour, sizeof camera->fog_colour);
    memcpy(room.ambient, camera->ambient, sizeof camera->ambient);
    memcpy(room.light, camera->sun, sizeof camera->sun);
    for (k = 0; k < 3; k++)
        room.eye[k] = (float)eye[k];
    room.ambient[3] = (float)under.cast->width;
    if (!under.cast_readable) {         /* nothing was ever drawn in it */
        end_pass();
        clear_depth(under.cast);
        end_pass();
        depth_readable(under.cast, 1);
        under.cast_readable = 1;
    }
    offset = uniform_room(sizeof room);
    memcpy(now->uniforms.at + offset, &room, sizeof room);
    if (shown)
        shade_the_games(t, camera->rows, eye, &room, offset, vp, inside);
    if (frame_quad_count && views++ % 1800 == 0)
        fprintf(stderr, "[QUADSHADOW] %d quads, %d of them in view with %d parts, among %d solid draws; the light %.2f %.2f %.2f and %.2f %.2f %.2f\n",
                frame_quad_count, shown, caster_count, solid_draw_count, room.ambient[0], room.ambient[1], room.ambient[2],
                room.light[0], room.light[1], room.light[2]);
    return offset;
}
