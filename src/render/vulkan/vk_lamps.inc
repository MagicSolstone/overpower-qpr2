/* The lamps of a custom map, included by vk_scenery.inc after the quads' shadows.
 *
 * The game lights a surface from the sun and one ambient colour; it has no lamps.
 * Here each lamp is the part of the view its reach covers (a scissor, worked out on
 * the CPU from the box round it; the whole view if the box is round the camera), and every pixel in it whose depth puts
 * it on a surface within the lamp's reach is lit: brighter the nearer, and the
 * more the surface faces the lamp (its tilt comes from the depth's slope). Two
 * draws a lamp, both over the picture so far: the surface's own colour made
 * brighter, which lights what has colour of its own, and a little of the lamp's
 * colour added, which gives dark places the lamp's tint. A lamp's light is stopped by what the view
 * itself shows in the way (a screen-space shadow: a wall, a quad, a hill in front of the camera), not by
 * what is out of view or behind it.
 * The map's own light and the haze go over them afterwards (vk_atmosphere.inc). */

#define LAMPS_MOST TRACK_LAMPS

static float lamp_list[LAMPS_MOST][8];
static int lamp_count;

void VkRenderer_SetTrackLamps(const float (*lamps)[8], int count)
{
    if (count < 0 || !lamps)
        count = 0;
    if (count > LAMPS_MOST)
        count = LAMPS_MOST;
    if (count)
        memcpy(lamp_list, lamps, sizeof lamp_list[0] * (size_t)count);
    lamp_count = count;
}

static struct {
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline brighten, tint;
    int failed;
} lamps;

/* Push constants: the camera's matrix, the view in pixels, the lamp (x, y, z, radius) and its colour (and how much). */
#define LAMP_STRUCTS \
    "[[vk::push_constant]] cbuffer Lamp { float4 row0; float4 row1; float4 row2; float4 row3;\n" \
    "    float4 view; float4 at; float4 colour; float4 spare; };\n"

/* the point a pixel shows: where the three planes of its place and depth meet */
#define PIXEL_PLACE \
    "float3 world(float2 pix, float d) {\n" \
    "  float2 n = (pix - view.xy) / view.zw * 2 - 1;\n" \
    "  float4 a = row0 - n.x * row3, b = row1 - n.y * row3, c = row2 - d * row3;\n" \
    "  return -(a.w * cross(b.xyz, c.xyz) + b.w * cross(c.xyz, a.xyz) + c.w * cross(a.xyz, b.xyz))\n" \
    "         / dot(a.xyz, cross(b.xyz, c.xyz));\n" \
    "}\n"

static const char lamp_vertex[] =
LAMP_STRUCTS
"float4 main(uint id : SV_VertexID) : SV_Position {\n"     /* the whole view; the scissor is the lamp's reach */
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * 2 - 1, 0, 1);\n"
"}\n";

static const char lamp_pixels[] =
LAMP_STRUCTS
"Texture2D<float> depth : register(t0);\n"
PIXEL_PLACE
/* How much of the lamp reaches `p`: walk the line to the lamp and, at each step, look at what the view
 * shows there. If it is a surface nearer the camera than the step (but not by more than a few metres,
 * or a tree in front of the camera would shade the ground behind it), something is in the way. */
"float open(float3 p, float3 lamp, float2 pix) {\n"
"  float shut = 0;\n"
"  float jitter = frac(sin(dot(pix, float2(12.9898, 78.233))) * 43758.5453);\n"
"  for (int i = 0; i < 20; i++) {\n"
"    float3 s = lerp(p, lamp, (i + jitter) / 20.0 * 0.92 + 0.03);\n"
"    float4 q = float4(s, 1);\n"
"    float w = dot(row3, q);\n"
"    if (w < 0.1) continue;\n"
"    float2 ndc = float2(dot(row0, q), dot(row1, q)) / w;\n"
"    if (abs(ndc.x) >= 1 || abs(ndc.y) >= 1) continue;\n"
"    float2 at_pix = view.xy + (ndc * 0.5 + 0.5) * view.zw;\n"
"    float seen = depth.Load(int3(at_pix, 0));\n"
"    if (seen >= 1) continue;\n"
"    float gap = w - dot(row3, float4(world(at_pix, seen), 1));\n"
"    if (gap > 0.12 + 0.02 * w && gap < 4) shut += 1;\n"
"  }\n"
"  return 1 - saturate(shut * 0.22);\n"
"}\n"
"float4 main(float4 pixel : SV_Position) : SV_Target {\n"
"  float d = depth.Load(int3(pixel.xy, 0));\n"
"  if (d >= 1) discard;\n"                                       /* sky */
"  float3 p = world(pixel.xy, d);\n"
"  float3 to = at.xyz - p;\n"
"  float dist = length(to);\n"
"  if (dist >= at.w) discard;\n"
"  float fall = 1 - dist / at.w;\n"
"  fall *= fall;\n"
"  float3 l = to / max(dist, 0.001);\n"
"  float3 t = cross(ddy(p), ddx(p));\n"                          /* which way the surface faces, from the depth's slope */
"  float facing = dot(t, t) > 1e-12 ? abs(dot(normalize(t), l)) : 0.7;\n"
"  float lit = fall * (0.35 + 0.65 * facing) * spare.x;\n"
"  if (lit > 0.002) lit *= open(p, at.xyz, pixel.xy);\n"
"  return float4(colour.rgb * lit, 1);\n"
"}\n";

static void make_lamp_pipelines(void)
{
    VkDescriptorSetLayoutBinding binding = { 0 };
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPushConstantRange lamp = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128 };
    VkShaderModule vs, ps;

    binding.binding = SLOT_TEXTURES;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    slots.bindingCount = 1;
    slots.pBindings = &binding;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &lamps.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &lamps.slots;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &lamp;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &lamps.layout));
    vs = make_module(lamp_vertex, 0);
    ps = make_module(lamp_pixels, 1);
    if (!vs || !ps) {
        lamps.failed = 1;
        return;
    }
    /* brighten what is there, then add the lamp's colour */
    lamps.brighten = over_pipeline(lamps.layout, vs, ps, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE);
    lamps.tint = over_pipeline(lamps.layout, vs, ps, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ONE);
}

/* The part of the view that these points are the corners of, as pixels; the whole view when a corner is behind
 * the camera (they are round it, or part way). False when it is entirely off the view. */
static int points_reach(const float rows[16], const VkViewport *vp, const VkRect2D *inside, const float (*points)[3], int count,
                        VkRect2D *out)
{
    float lo_x = 1e30f, lo_y = 1e30f, hi_x = -1e30f, hi_y = -1e30f;
    int corner;

    for (corner = 0; corner < count; corner++) {
        const float q[4] = { points[corner][0], points[corner][1], points[corner][2], 1 };
        float x = 0, y = 0, w = 0, px, py;
        int m;

        for (m = 0; m < 4; m++) {
            x += rows[m] * q[m];
            y += rows[4 + m] * q[m];
            w += rows[12 + m] * q[m];
        }
        if (w < 0.05f) {
            *out = *inside;
            return 1;
        }
        px = vp->x + (x / w * 0.5f + 0.5f) * vp->width;
        py = vp->y + (y / w * 0.5f + 0.5f) * vp->height;
        if (px < lo_x) lo_x = px;
        if (px > hi_x) hi_x = px;
        if (py < lo_y) lo_y = py;
        if (py > hi_y) hi_y = py;
    }
    {
        float x0 = floorf(lo_x) - 2, y0 = floorf(lo_y) - 2, x1 = ceilf(hi_x) + 2, y1 = ceilf(hi_y) + 2;
        float ix0 = (float)inside->offset.x, iy0 = (float)inside->offset.y;
        float ix1 = ix0 + (float)inside->extent.width, iy1 = iy0 + (float)inside->extent.height;

        if (x0 < ix0) x0 = ix0;
        if (y0 < iy0) y0 = iy0;
        if (x1 > ix1) x1 = ix1;
        if (y1 > iy1) y1 = iy1;
        if (x1 <= x0 || y1 <= y0)
            return 0;
        out->offset.x = (int32_t)x0;
        out->offset.y = (int32_t)y0;
        out->extent.width = (uint32_t)(x1 - x0);
        out->extent.height = (uint32_t)(y1 - y0);
    }
    return 1;
}

/* The same of the box round a lamp's reach. */
static int lamp_reach(const float rows[16], const VkViewport *vp, const VkRect2D *inside, const float *lamp, VkRect2D *out)
{
    float corner[8][3];
    int i, k;

    for (i = 0; i < 8; i++)
        for (k = 0; k < 3; k++)
            corner[i][k] = lamp[k] + ((i >> k & 1) ? lamp[3] : -lamp[3]);
    return points_reach(rows, vp, inside, (const float (*)[3])corner, 8, out);
}

/* Over everything solid drawn so far in this view of `t`. Returns whether it drew. */
static int draw_lamps(Target *t, const float rows[16], const VkViewport *vp, const VkRect2D *inside)
{
    VkDescriptorSet set;
    float frame[32];
    int i, k, begun = 0;

    if (!lamp_count)
        return 0;
    if (!lamps.layout && !lamps.failed)
        make_lamp_pipelines();
    if (lamps.failed)
        return 0;
    set = passing_set(lamps.slots);
    if (!set)
        return 0;
    show_depth(set, SLOT_TEXTURES, t->depth.view);
    memset(frame, 0, sizeof frame);
    memcpy(frame, rows, 64);
    frame[16] = vp->x;
    frame[17] = vp->y;
    frame[18] = vp->width;
    frame[19] = vp->height;
    for (i = 0; i < lamp_count; i++) {
        const float *lamp = lamp_list[i];
        float w = rows[12] * lamp[0] + rows[13] * lamp[1] + rows[14] * lamp[2] + rows[15];

        VkRect2D reach = *inside;

        if (w < -lamp[3] || !lamp_reach(rows, vp, inside, lamp, &reach))
            continue;                               /* behind the camera, or not in view */
        if (!begun) {
            begin_over(t, vp, inside);
            vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, lamps.layout, 0, 1, &set, 0, NULL);
            begun = 1;
        }
        for (k = 0; k < 4; k++) {
            frame[20 + k] = lamp[k];
            frame[24 + k] = lamp[4 + k < 7 ? 4 + k : 7];
        }
        for (k = 0; k < 2; k++) {
            frame[28] = k ? 0.35f : 1.4f;           /* how much of it each draw puts on */
            vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, k ? lamps.tint : lamps.brighten);
            vkCmdPushConstants(now->cb, lamps.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                               0, sizeof frame, frame);
            vkCmdSetScissor(now->cb, 0, 1, &reach);
            vkCmdDraw(now->cb, 3, 1, 0, 0);
        }
    }
    if (!begun)
        return 0;
    end_over(t);
    return 1;
}
