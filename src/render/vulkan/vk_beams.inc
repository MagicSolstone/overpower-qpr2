/* The quads' headlights on a dark track, included by vk_scenery.inc after the lamps.
 *
 * Each quad has a lamp whose light goes only into a cone ahead of it. All of a view's beams are one pass over the picture
 * so far: for each pixel the light of every beam on it is added up and held to a most, so that eight quads at a start line do
 * not burn the ground white, and the pixel's own colour is made that much brighter. A blend can at most double what is
 * there, which is little at night; so the picture is copied and read.
 * As with the lamps, only what the view shows can be in a beam's way. Places are measured from the eye: far out on a
 * large map a float is too coarse for the way a surface faces. */

#define BEAM_REACH 48.0f
#define BEAM_EDGE 0.848f                /* 32 degrees */
#define BEAM_DIP 0.07f                  /* a little down */

typedef struct {
    float rows[16], view[4], count[4];                  /* the camera, its eye at 0; the view in pixels */
    struct { float at[4], way[4], colour[4]; } beam[GAME_QUADS];    /* place and reach; direction and the cosine of its edge */
} BeamRoom;

static BeamRoom beam_room;

static struct {
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline over;
    Image before;                       /* the picture without them */
    uint32_t width, height;
    int failed;
} beams;

static const char beam_vertex[] =
"float4 main(uint id : SV_VertexID) : SV_Position {\n"
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * 2 - 1, 0, 1);\n"
"}\n";

static const char beam_pixels[] =
"struct Beam { float4 at; float4 way; float4 colour; };\n"
"cbuffer Beams : register(b1) { float4 row0; float4 row1; float4 row2; float4 row3; float4 view; float4 count; Beam beam[16]; };\n"
"Texture2D<float> depth : register(t0);\n"
"Texture2D<float4> before : register(t1);\n"
PIXEL_PLACE
/* How much of the beam from `lamp` reaches `p` (see vk_lamps.inc). Its own quad does not count: from the camera behind it,
 * it is in front of all the light just ahead of it. */
"float open(float3 p, float3 lamp, float3 way, float jitter) {\n"
"  float shut = 0;\n"
"  for (int i = 0; i < 20; i++) {\n"
"    float4 q = float4(lerp(p, lamp, (i + jitter) / 20.0 * 0.92 + 0.03), 1);\n"
"    float w = dot(row3, q);\n"
"    if (w < 0.1) continue;\n"
"    float2 ndc = float2(dot(row0, q), dot(row1, q)) / w;\n"
"    if (abs(ndc.x) >= 1 || abs(ndc.y) >= 1) continue;\n"
"    float2 at_pix = view.xy + (ndc * 0.5 + 0.5) * view.zw;\n"
"    float seen = depth.Load(int3(at_pix, 0));\n"
"    if (seen >= 1) continue;\n"
"    float3 thing = world(at_pix, seen);\n"
"    float gap = w - dot(row3, float4(thing, 1));\n"
"    if (gap > 0.12 + 0.02 * w && gap < 4 && distance(thing, lamp - way * 0.5) > 1.8) shut += 1;\n"
"  }\n"
"  return 1 - saturate(shut * 0.45);\n"
"}\n"
"float4 main(float4 pixel : SV_Position) : SV_Target {\n"
"  float d = depth.Load(int3(pixel.xy, 0));\n"
"  if (d >= 1) discard;\n"                                       /* sky */
"  float3 p = world(pixel.xy, d);\n"
"  float3 t = cross(ddy(p), ddx(p));\n"
"  float flat_ = dot(t, t);\n"
"  t = flat_ > 1e-14 ? t / sqrt(flat_) : 0;\n"
"  float jitter = frac(sin(dot(pixel.xy, float2(12.9898, 78.233))) * 43758.5453);\n"
"  float3 sum = 0;\n"
"  for (int i = 0; i < int(count.x); i++) {\n"
"    float3 to = beam[i].at.xyz - p, way = beam[i].way.xyz;\n"
"    float dist = length(to), reach = beam[i].at.w, edge = beam[i].way.w;\n"
"    if (dist >= reach) continue;\n"
"    float3 l = to / max(dist, 0.001);\n"
"    float s = (dot(-l, way) - edge) / (1 - edge);\n"           /* 0 at the cone's edge, 1 along its middle */
"    if (s <= 0) continue;\n"
"    float fall = 1 - dist * dist / (reach * reach);\n"
"    float lit = fall * fall * smoothstep(0, 0.45, s) * (0.4 + 0.6 * s) * (0.35 + 0.65 * (flat_ > 1e-14 ? abs(dot(t, l)) : 0.5));\n"
"    if (lit > 0.004) lit *= open(p, beam[i].at.xyz, way, jitter);\n"
"    sum += beam[i].colour.rgb * lit;\n"
"  }\n"
"  float most = max(sum.r, max(sum.g, sum.b));\n"
"  if (most <= 0.002) discard;\n"
"  float3 light = sum / most * (1 - exp(-1.7 * most));\n"
"  float4 c = before.Load(int3(pixel.xy, 0));\n"
"  return float4(saturate(c.rgb * (1 + 3.6 * light) + 0.06 * light), c.a);\n"
"}\n";

static void make_beams(void)
{
    VkDescriptorSetLayoutBinding binding[3];
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkShaderModule vs = make_module(beam_vertex, 0), ps = make_module(beam_pixels, 1);
    int i;

    if (!vs || !ps) {
        fprintf(stderr, "[BEAMS] the shader would not build: no headlights\n");
        beams.failed = 1;
        return;
    }
    memset(binding, 0, sizeof binding);
    for (i = 0; i < 3; i++) {
        binding[i].binding = i ? SLOT_TEXTURES + i - 1 : SLOT_DRAW;
        binding[i].descriptorType = i ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        binding[i].descriptorCount = 1;
        binding[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    slots.bindingCount = 3;
    slots.pBindings = binding;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &beams.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &beams.slots;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &beams.layout));
    beams.over = over_pipeline(beams.layout, vs, ps, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO);
}

/* The beams of this picture's quads, into beam_room; returns how many. */
static int find_beams(void)
{
    static const float white[3] = { 1.0f, 0.94f, 0.80f };
    float dark = Track_Dark(), ambient[3], sun[3], colour[3], mean = 0;
    int i, k, count = 0;

    if (dark <= 0 || !Track_Light(ambient, sun))
        return 0;
    /* What is there has the night's colour on it, and a beam makes that brighter: for its light to look white, the night's
     * blue is taken out of it again (not wholly: ground of the game's has its colour from the map maker). */
    for (k = 0; k < 3; k++) {
        colour[k] = ambient[k] + 0.6f * sun[k] + 0.02f;
        mean += colour[k] / 3;
    }
    for (k = 0; k < 3; k++)
        colour[k] = white[k] * powf(mean / colour[k], 0.8f) * dark;
    for (i = 0; i < frame_lit_count; i++) {
        const QuadPlace *q = &frame_lit[i];
        const float *u = q->up, *a = q->ahead;
        const float right[3] = { u[1] * a[2] - u[2] * a[1], u[2] * a[0] - u[0] * a[2], u[0] * a[1] - u[1] * a[0] };
        float *at = beam_room.beam[count].at, *way = beam_room.beam[count].way, length = 0;

        if (!q->lamp[0] && !q->lamp[1] && !q->lamp[2])
            continue;
        for (k = 0; k < 3; k++) {
            at[k] = q->at[k] + right[k] * q->lamp[0] + u[k] * q->lamp[1] + a[k] * q->lamp[2];
            way[k] = a[k] - u[k] * BEAM_DIP;
            length += way[k] * way[k];
        }
        if (!(length > 0.01f))
            continue;
        for (k = 0; k < 3; k++)
            way[k] /= sqrtf(length);
        at[3] = BEAM_REACH;
        way[3] = BEAM_EDGE;
        memcpy(beam_room.beam[count++].colour, colour, sizeof colour);
    }
    return count;
}

/* The part of the view that a beam can reach: that of the pyramid round it. 0 when it is none. */
static int beam_reach(const float rows[16], const VkViewport *vp, const VkRect2D *inside, const float *at, const float *way, VkRect2D *out)
{
    float corner[5][3], side[3], over[3], wide = at[3] * sqrtf(1 - way[3] * way[3]) / way[3], length;
    int i, k;

    if (fabsf(way[1]) < 0.9f) {         /* any two directions across it */
        side[0] = way[2]; side[1] = 0; side[2] = -way[0];
    } else {
        side[0] = 0; side[1] = way[2]; side[2] = -way[1];
    }
    length = sqrtf(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
    for (k = 0; k < 3; k++)
        side[k] /= length;
    over[0] = way[1] * side[2] - way[2] * side[1];
    over[1] = way[2] * side[0] - way[0] * side[2];
    over[2] = way[0] * side[1] - way[1] * side[0];
    for (k = 0; k < 3; k++) {
        corner[0][k] = at[k];
        for (i = 0; i < 4; i++)
            corner[1 + i][k] = at[k] + way[k] * at[3] + side[k] * ((i & 1) ? wide : -wide) + over[k] * ((i & 2) ? wide : -wide);
    }
    for (i = 0, k = 0; i < 5; i++)
        k += rows[12] * corner[i][0] + rows[13] * corner[i][1] + rows[14] * corner[i][2] + rows[15] < 0.05f;
    return k < 5 && points_reach(rows, vp, inside, (const float (*)[3])corner, 5, out);
}

/* Over everything solid drawn so far in this view of `t`: the first `found` of beam_room, as many as can be seen. */
static void draw_beams(Target *t, const float rows[16], const VkViewport *vp, const VkRect2D *inside, int found)
{
    static BeamRoom room;
    int left = 0, top = 0, right = 0, bottom = 0, i, k, count = 0;
    VkDescriptorSet set;
    VkImageCopy copy;
    VkRect2D all;
    double eye[3];
    uint32_t offset;

    if (!found || beams.failed)
        return;
    GroundCamera_Eye(rows, eye);
    for (i = 0; i < found; i++) {
        const float *at = beam_room.beam[i].at;
        VkRect2D part;
        int r, b;

        if (!beam_reach(rows, vp, inside, at, beam_room.beam[i].way, &part))
            continue;
        r = part.offset.x + (int)part.extent.width;
        b = part.offset.y + (int)part.extent.height;
        if (!count || part.offset.x < left) left = part.offset.x;
        if (!count || part.offset.y < top) top = part.offset.y;
        if (!count || r > right) right = r;
        if (!count || b > bottom) bottom = b;
        room.beam[count] = beam_room.beam[i];
        for (k = 0; k < 3; k++)
            room.beam[count].at[k] = (float)(at[k] - eye[k]);
        count++;
    }
    if (!count)
        return;
    if (!beams.layout)
        make_beams();
    if (beams.failed || !(set = passing_set(beams.slots)))
        return;
    all.offset.x = left;
    all.offset.y = top;
    all.extent.width = (uint32_t)(right - left);
    all.extent.height = (uint32_t)(bottom - top);
    for (i = 0; i < 4; i++) {
        double sum = rows[i * 4 + 3];
        for (k = 0; k < 3; k++) {
            room.rows[i * 4 + k] = rows[i * 4 + k];
            sum += rows[i * 4 + k] * eye[k];
        }
        room.rows[i * 4 + 3] = (float)sum;
    }
    room.view[0] = vp->x;
    room.view[1] = vp->y;
    room.view[2] = vp->width;
    room.view[3] = vp->height;
    room.count[0] = (float)count;
    offset = uniform_room(sizeof room);
    memcpy(now->uniforms.at + offset, &room, sizeof room);

    end_pass();
    if (beams.width != t->width || beams.height != t->height) {
        if (beams.width)
            discard_image(&beams.before);
        make_image(&beams.before, t->width, t->height, 1, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        change_layout(beams.before.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        beams.width = t->width;
        beams.height = t->height;
    }
    wait_for_earlier();
    memset(&copy, 0, sizeof copy);
    copy.srcSubresource.aspectMask = copy.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = copy.dstSubresource.layerCount = 1;
    copy.srcOffset.x = copy.dstOffset.x = left;
    copy.srcOffset.y = copy.dstOffset.y = top;
    copy.extent.width = all.extent.width;
    copy.extent.height = all.extent.height;
    copy.extent.depth = 1;
    vkCmdCopyImage(now->cb, t->color.image, VK_IMAGE_LAYOUT_GENERAL, beams.before.image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    wait_for_earlier();

    {
        VkDescriptorBufferInfo constants = { now->uniforms.buffer, 0, sizeof room };
        VkDescriptorImageInfo image = { VK_NULL_HANDLE, beams.before.view, VK_IMAGE_LAYOUT_GENERAL };
        VkWriteDescriptorSet write[2] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET } };

        write[0].dstSet = write[1].dstSet = set;
        write[0].descriptorCount = write[1].descriptorCount = 1;
        write[0].dstBinding = SLOT_DRAW;
        write[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        write[0].pBufferInfo = &constants;
        write[1].dstBinding = SLOT_TEXTURES + 1;
        write[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        write[1].pImageInfo = &image;
        vkUpdateDescriptorSets(device, 2, write, 0, NULL);
    }
    show_depth(set, SLOT_TEXTURES, t->depth.view);
    begin_over(t, vp, &all);
    vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, beams.layout, 0, 1, &set, 1, &offset);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, beams.over);
    vkCmdDraw(now->cb, 3, 1, 0, 0);
    end_over(t);
}
