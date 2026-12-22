/* Shadows under the quads on a ground of our own, included by vk_scenery.inc.
 *
 * The game shadows a quad in two steps: it draws the quad and its rider from
 * above into a 256 by 256 picture of its own, then draws the track's own
 * surfaces again with that picture laid over them. A map with ground of its own
 * has no surfaces of the game's to redraw, so the second step is missing and
 * nothing is shadowed.
 *
 * Each draw the game makes into a picture is made a second time into a mask of
 * ours, unchanged, but with the depth test on, so the mask keeps in its depth the
 * part of the quad nearest the camera. Every part (a tyre, a fender) has its own
 * place in the camera's rows, so those rows are left alone. The picture's camera
 * itself is the rows most draws share (the body's, which has no place of its own).
 * The camera's twist changes with the quad's pitch and roll, so the picture is not
 * laid down by heading: the point on the ground is put into the quad's own frame
 * (QuadPlace's right, up, forward) and through that camera, which is exact. The
 * ground is dark where the mask, looked at along the sun, has a part of the quad:
 * so it lands right on slopes and under a quad in the air. Points inside the quad
 * itself are left alone.
 *
 * Where the quads are comes with the frame (CAPTURE_QUADS), never from the game's
 * memory: by now the game, on its own thread, has moved them on, and above 60
 * pictures a second the quads are drawn between two of its places (smooth.c). */

#define UNDER_PAIRS 256
#define UNDER_VIEWS 8                   /* views of one picture that can have shadows */
#define UNDER_ROOM  256                 /* bytes for one quad in one view */

static QuadPlace frame_quads[GAME_QUADS];           /* this frame's: VkRenderer_TakeQuads */
static int frame_quad_count;

static struct {
    VkRenderPass pass;                  /* the colour alone: the depth is read */
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;
    VkSampler sampler;
    struct { VkImageView depth, picture, cast; VkDescriptorSet set; unsigned serial; int slot; } pairs[UNDER_PAIRS];
    Buffer room;                                    /* each quad's place, for each view of each frame in flight */
    int pair_count;
    int failed;
} under;

/* The pictures the game keeps its quads' shadows in, by where they live. The game
 * says which is a quad's (QuadPlace.picture); a quad a camera follows is not asked
 * about, and its picture is the one drawn every frame. A picture stays as it was
 * between its turns (the game draws one a frame, taking turns). */
#define PICTURE_LIFE 40                 /* frames: how recent a picture is to be a player's */
#define OWNER_LIFE   300                /* and how long a named quad's stays its own */
static struct {
    Target *target;
    unsigned frame, owned;              /* last drawn; last named as `owner`'s */
    uint32_t owner;                     /* the quad's body, 0: never named */
    float often;
} under_pictures[GAME_QUADS * 2];
static void draw_one(const CaptureDraw *d, const float (*over)[4]);
static void clear(const CaptureClear *c, int has_viewport);
static int under_picture_count;

/* A draw into a picture: 256 square, drawn 1 in from its edges. */
static void note_picture(const CaptureDraw *d, Target *t)
{
    int i, oldest = 0;

    if (d->target.width != 256 || d->target.height != 256 || d->viewport[0] != 1 || d->viewport[1] != 1
        || d->viewport[2] != 254 || d->viewport[3] != 254)
        return;
    for (i = 0; i < under_picture_count; i++)
        if (under_pictures[i].target == t) {
            if (under_pictures[i].frame != s_frame) {   /* how nearly every frame it is drawn */
                under_pictures[i].often = under_pictures[i].often * powf(0.9f, (float)(s_frame - under_pictures[i].frame)) + 1;
                under_pictures[i].frame = s_frame;
            }
            return;
        }
    if (under_picture_count < (int)(sizeof under_pictures / sizeof under_pictures[0])) {
        i = under_picture_count++;
    } else {
        for (i = 1; i < under_picture_count; i++)
            if (under_pictures[i].frame < under_pictures[oldest].frame)
                oldest = i;
        i = oldest;
    }
    under_pictures[i].target = t;
    under_pictures[i].frame = s_frame;
    under_pictures[i].often = 1;
    under_pictures[i].owner = 0;
}

/* ---- the mask ---- */

#define MASK_BIT 0x40000000u            /* a mask's addresses: out of the game's memory */
static const float sun_way[3] = { -0.17509f, 0.82666f, -0.53477f };   /* towards the sun */

static int is_picture_draw(const CaptureDraw *d)
{
    return d->target.width == 256 && d->target.height == 256 && d->viewport[0] == 1 && d->viewport[1] == 1
           && d->viewport[2] == 254 && d->viewport[3] == 254;
}

/* The quad whose picture this is: the one the game names, else the `player`th that a
 * camera follows (the game seldom names those, and theirs are the pictures left over). */
static const QuadPlace *picture_pose(uint32_t picture, int player)
{
    const QuadPlace *last = NULL;
    int i;

    for (i = 0; i < frame_quad_count; i++)
        if (frame_quads[i].picture == picture)
            return &frame_quads[i];
    for (i = 0; i < frame_quad_count; i++)          /* players come first */
        if (frame_quads[i].player) {
            last = &frame_quads[i];
            if (i == player)
                break;
        }
    return last;
}

static void unit(float v[3])
{
    float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    if (length > 1e-6f)
        for (int i = 0; i < 3; i++)
            v[i] /= length;
}

/* The quad's frame: across it (up cross forward), up, and forward. */
static void quad_frame(const QuadPlace *quad, float out[9])
{
    float *x = out, *y = out + 3, *z = out + 6;
    int k;

    for (k = 0; k < 3; k++)
        z[k] = quad->ahead[k];
    unit(z);
    x[0] = quad->up[1] * z[2] - quad->up[2] * z[1];
    x[1] = quad->up[2] * z[0] - quad->up[0] * z[2];
    x[2] = quad->up[0] * z[1] - quad->up[1] * z[0];
    unit(x);
    y[0] = z[1] * x[2] - z[2] * x[1];
    y[1] = z[2] * x[0] - z[0] * x[2];
    y[2] = z[0] * x[1] - z[1] * x[0];
}

/* What each picture's draws used: the rows of the camera (constants 96 to 98) and
 * how many draws used each, and the quad's frame when they were drawn. */
#define MASK_SEEN 48
typedef struct {
    uint32_t color;
    float frame[GAME_CAMERAS][9];                   /* as each player's picture; all the same for a named one */
    int n;
    unsigned last;                                  /* the frame whose draws these are */
    struct { float rows[12]; unsigned count; } seen[MASK_SEEN];
} MaskRows;
static MaskRows mask_rows[GAME_QUADS * 2];
static int mask_rows_count;

static MaskRows *mask_rows_of(uint32_t color, int make)
{
    int i, k;

    for (i = 0; i < mask_rows_count; i++)
        if (mask_rows[i].color == color)
            return &mask_rows[i];
    if (!make)
        return NULL;
    if (i < (int)(sizeof mask_rows / sizeof mask_rows[0]))
        mask_rows_count++;
    else                                            /* full of earlier races' pictures: the oldest goes */
        for (i = 0, k = 1; k < mask_rows_count; k++)
            if (mask_rows[k].last < mask_rows[i].last)
                i = k;
    memset(&mask_rows[i], 0, sizeof mask_rows[i]);
    mask_rows[i].color = color;
    return &mask_rows[i];
}

/* The mask a picture's draws were made into again, or NULL. */
static Target *mask_of(const Target *picture)
{
    uint64_t key = ((picture->key >> 32) | MASK_BIT) << 32 | (((uint32_t)picture->key) | MASK_BIT);
    int i;

    for (i = 0; i < target_count; i++)
        if (targets[i].key == key)
            return &targets[i];
    return NULL;
}

/* After a draw into a picture: the same draw into its mask. Called for every draw. */
static void quad_mask_draw(const CaptureDraw *d)
{
    static float same[CAPTURE_CONSTANTS / 16][4];
    const Blob *constants;
    const Shader *vs = NULL;
    CaptureDraw copy;
    int i, k;
    MaskRows *mine;

    if (!scenery || !frame_quad_count || !is_picture_draw(d))
        return;
    for (i = 0; i < shader_count; i++)
        if (shaders[i].handle == d->vertex_shader)
            vs = &shaders[i];
    if (!vs || !vs->world || !picture_pose(d->target.color, 0))
        return;
    constants = blob_of(d->constants_blob);
    if (!constants->data || constants->bytes < CAPTURE_CONSTANTS)
        return;
    memcpy(same, constants->data, CAPTURE_CONSTANTS);
    mine = mask_rows_of(d->target.color, 1);
    if (!mine)
        return;
    if (mine->last != s_frame) {                    /* a new frame's draws: the camera of the last one is not this one's */
        mine->last = s_frame;
        mine->n = 0;
    }

    for (k = 0; k < GAME_CAMERAS; k++)
        quad_frame(picture_pose(d->target.color, k), mine->frame[k]);
    for (i = 0; i < mine->n; i++)
        if (!memcmp(mine->seen[i].rows, same[96], sizeof mine->seen[i].rows))
            break;
    if (i == mine->n) {
        if (i == MASK_SEEN) {                       /* full: the one used least goes */
            for (k = 0, i = 0; k < MASK_SEEN; k++)
                if (mine->seen[k].count < mine->seen[i].count)
                    i = k;
        } else {
            mine->n++;
        }
        memcpy(mine->seen[i].rows, same[96], sizeof mine->seen[i].rows);
        mine->seen[i].count = 0;
    }
    if (i < mine->n)
        mine->seen[i].count++;

    copy = *d;
    copy.target.color |= MASK_BIT;
    copy.target.depth |= MASK_BIT;
    copy.depth_test = copy.depth_write = 1;         /* the game paints these in order; the mask keeps the nearest */
    copy.depth_func = 0x201;
    copy.cull = 0;
    {   uint64_t key = (uint64_t)copy.target.color << 32 | copy.target.depth;
        int made = 0;
        for (i = 0; i < target_count; i++)
            made |= targets[i].key == key;
        if (!made) {                                /* a new mask starts empty, not as the memory happens to be */
            CaptureClear first = { 0 };
            first.target = copy.target;
            first.flags = 0xF1;
            clear(&first, 0);
        }
    }
    draw_one(&copy, (const float (*)[4])same);
    bound.have_constants = 0;
}

/* A picture cleared: its mask too. */
static void quad_mask_clear(const CaptureClear *c, int has_viewport)
{
    CaptureClear copy;
    int i;

    if (c->target.width != 256 || c->target.height != 256 || (c->target.color & MASK_BIT))
        return;
    for (i = 0; i < under_picture_count; i++)
        if (under_pictures[i].target->data == c->target.color)
            break;
    if (i == under_picture_count)
        return;
    { MaskRows *m = mask_rows_of(c->target.color, 0); if (m) m->n = 0; }
    copy = *c;
    copy.target.color |= MASK_BIT;
    copy.target.depth |= MASK_BIT;
    copy.flags |= 1;                                /* the game's picture has no depth to clear; the mask does */
    clear(&copy, 0);
}

static float how_often(int j)
{
    return under_pictures[j].often * powf(0.9f, (float)(s_frame - under_pictures[j].frame));
}

/* The picture of each quad, or NULL. */
static void pictures_of_quads(Target **found, const QuadPlace *quad, int count)
{
    static Target *kept_pick[GAME_CAMERAS];
    int taken[sizeof under_pictures / sizeof under_pictures[0]] = { 0 };
    int i, j;

    for (i = 0; i < count; i++) {                       /* those the game names */
        int best = -1;

        found[i] = NULL;
        /* an earlier race can have left another at the same address: the one drawn last */
        for (j = 0; quad[i].picture && j < under_picture_count; j++)
            if (under_pictures[j].target->data == quad[i].picture
                && (best < 0 || under_pictures[j].target->order > under_pictures[best].target->order))
                best = j;
        if (best < 0)
            continue;
        found[i] = under_pictures[best].target;
        taken[best] = 1;
        under_pictures[best].owner = quad[i].body;
        under_pictures[best].owned = s_frame;
    }
    for (i = 0; i < count && i < GAME_CAMERAS; i++) {   /* a player's: its own, the one kept, or the busiest left */
        int best = -1, kept = -1;

        if (!quad[i].player || found[i])
            continue;
        for (j = 0; j < under_picture_count; j++) {
            int owned = under_pictures[j].owner && s_frame - under_pictures[j].owned < OWNER_LIFE;

            if (taken[j] || s_frame - under_pictures[j].frame > PICTURE_LIFE)
                continue;
            if (owned && under_pictures[j].owner != quad[i].body)
                continue;                               /* another rider's, not named just now */
            if (owned) {
                best = j;
                kept = -1;
                break;
            }
            if (under_pictures[j].target == kept_pick[i])
                kept = j;
            if (best < 0 || how_often(j) > how_often(best))
                best = j;
        }
        if (kept >= 0 && how_often(kept) > 0.5f * how_often(best))
            best = kept;                                /* no swapping between two drawn about as often */
        if (best >= 0) {
            taken[best] = 1;
            found[i] = under_pictures[best].target;
            kept_pick[i] = found[i];
        }
    }
}

/* Push constants: the camera's matrix, the view in pixels, then the quad. */
#define UNDER_STRUCTS \
    "cbuffer Quad : register(b0) { float4 row0; float4 row1; float4 row2; float4 row3;\n" \
    "    float4 view; float4 at; float4 xl; float4 yl; float4 zl;\n" \
    "    float4 cam0; float4 cam1; float4 cam2; float4 xn; float4 yn; float4 zn; };\n" \
    "static const float3 sun = float3(xl.w, yl.w, zl.w);\n"        /* towards the light, as the picture's camera stands */
/* The quad's frame is in there twice: as its picture was drawn (l), and now (n). */

static const char under_vertex[] =
UNDER_STRUCTS
"float4 main(uint id : SV_VertexID) : SV_Position {\n"
"  static const float2 corner[6] = { float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1) };\n"
"  uint axis = id / 12, side = (id / 6) & 1;\n"
"  float2 c = corner[id % 6];\n"
"  float p[3];\n"
"  p[axis] = side;\n"
"  p[(axis + 1) % 3] = side != 0 ? c.x : c.y;\n"
"  p[(axis + 2) % 3] = side != 0 ? c.y : c.x;\n"
/* a slanted box down the way the sun shines, from just over the quad to 25 metres under it */
"  float fall = p[1] != 0 ? -0.5 : 25;\n"
"  float4 q = float4(at.xyz + float3(p[0] * 5.2 - 2.6, 0, p[2] * 5.2 - 2.6) - sun * (fall / sun.y), 1);\n"
"  return float4(dot(row0, q), dot(row1, q), dot(row2, q), dot(row3, q));\n"
"}\n";

static const char under_pixels[] =
UNDER_STRUCTS
"Texture2D<float> depth : register(t0);\n"
"Texture2D<float4> picture : register(t1);\n"       /* the mask's outline */
"Texture2D<float> cast : register(t2);\n"           /* and how far up the sun a quad is, there */
"SamplerState linear_clamp : register(s0);\n"
"float4 main(float4 pixel : SV_Position) : SV_Target {\n"
"  float d = depth.Load(int3(pixel.xy, 0));\n"
"  if (d >= 1) discard;\n"                                      /* sky */
/* the point this pixel shows: where the three planes of its place and depth meet */
"  float2 n = (pixel.xy - view.xy) / view.zw * 2 - 1;\n"
"  float4 a = row0 - n.x * row3, b = row1 - n.y * row3, c = row2 - d * row3;\n"
"  float3 p = -(a.w * cross(b.xyz, c.xyz) + b.w * cross(c.xyz, a.xyz) + c.w * cross(a.xyz, b.xyz))\n"
"             / dot(a.xyz, cross(b.xyz, c.xyz));\n"
"  float3 from = p - at.xyz;\n"
"  float up_sun = dot(from, sun);\n"
"  if (up_sun < -24 || up_sun > 0.4) discard;\n"     /* beyond the box, or on the sun's side of the quad */
"  float3 q = float3(dot(from, xl.xyz), dot(from, yl.xyz), dot(from, zl.xyz));\n"     /* in the quad's frame */
"  float3 qv = q + float3(0, -0.65, 0.235);\n"                          /* the game's own origin: its wheels sit at -0.83 up, 0.87 and -0.40 along */
"  float3 cm = float3(dot(cam0.xyz, qv) + cam0.w, dot(cam1.xyz, qv) + cam1.w, dot(cam2.xyz, qv) + cam2.w);\n"
/* The game's camera stands some 20 metres off, so its picture would grow as it falls: the sun's does not.
 * The size is that at the quad's middle (the camera's depth starts 20 metres out). */
"  float2 ndc = cm.xy / max(dot(cam2.xyz, float3(0, -0.65, 0.235)) + cam2.w + 20, 1);\n"
"  float2 at_mask = float2(1 + (0.5 + 0.5 * ndc.x) * 254, 1 + (0.5 - 0.5 * ndc.y) * 254) / 256;\n"
"  if (any(at_mask < 0.01) || any(at_mask > 0.99)) discard;\n"
"  float dark = picture.SampleLevel(linear_clamp, at_mask, 0).a * 0.7;\n"
"  dark *= saturate((24 + up_sun) / 8) * saturate((0.4 - up_sun) / 0.15);\n"      /* high jumps: it fades, not pops */
"  if (dark <= 0.01) discard;\n"
"  float3 own = float3(dot(from, xn.xyz), dot(from, yn.xyz), dot(from, zn.xyz));\n"
"  if (abs(own.x) < 0.8 && abs(own.z) < 1.4 && own.y > -0.08) discard;\n"       /* the quad and its rider: not on themselves */
"  return float4(1 - dark, 1 - dark, 1 - dark, 1);\n"
"}\n\n";

static void make_under_pipeline(void)
{
    VkAttachmentDescription colour = { 0 };
    VkAttachmentReference used = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription subpass = { 0 };
    VkRenderPassCreateInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkDescriptorSetLayoutBinding binding[5];
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkSamplerCreateInfo sampling = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkDescriptorPoolSize size[2] = { { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 3 * UNDER_PAIRS }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, UNDER_PAIRS } };
    VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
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
    int i;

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
    sampling.magFilter = sampling.minFilter = VK_FILTER_LINEAR;
    sampling.addressModeU = sampling.addressModeV = sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    CHECK(vkCreateSampler(device, &sampling, NULL, &under.sampler));
    memset(binding, 0, sizeof binding);
    for (i = 0; i < 3; i++) {                       /* the depth, then the mask's outline and its depth */
        binding[i].binding = SLOT_TEXTURES + i;
        binding[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        binding[i].descriptorCount = 1;
        binding[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    binding[3].binding = SLOT_SAMPLERS;
    binding[3].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    binding[3].descriptorCount = 1;
    binding[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    binding[3].pImmutableSamplers = &under.sampler;
    binding[4].binding = SLOT_VERTEX_CONSTANTS;       /* where each quad's place is put */
    binding[4].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    binding[4].descriptorCount = 1;
    binding[4].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    slots.bindingCount = 5;
    slots.pBindings = binding;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &under.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &under.slots;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &under.layout));
    make_buffer(&under.room, (VkDeviceSize)IN_FLIGHT * UNDER_VIEWS * GAME_QUADS * UNDER_ROOM, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, 0);
    pool.maxSets = UNDER_PAIRS;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = size;
    CHECK(vkCreateDescriptorPool(device, &pool, NULL, &under.pool));

    memset(stages, 0, sizeof stages);
    for (i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = make_module(i ? under_pixels : under_vertex, i);
        stages[i].pName = "main";
        if (!stages[i].module) {
            fprintf(stderr, "[QUADSHADOW] the %s shader would not build\n", i ? "pixel" : "vertex");
            under.failed = 1;
            return;
        }
    }
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_FRONT_BIT;       /* the far sides: once each, from inside too */
    raster.lineWidth = 1;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    blend.blendEnable = VK_TRUE;                    /* what is there, times ours */
    blend.srcColorBlendFactor = VK_BLEND_FACTOR_ZERO;
    blend.dstColorBlendFactor = VK_BLEND_FACTOR_SRC_COLOR;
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
    info.layout = under.layout;
    info.renderPass = under.pass;
    CHECK(vkCreateGraphicsPipelines(device, pipeline_cache, 1, &info, NULL, &under.pipeline));
}

/* The target's colour alone, to draw into with its depth to read. */
static void under_target(Target *t)
{
    VkFramebufferCreateInfo frame = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };

    frame.renderPass = under.pass;
    frame.attachmentCount = 1;
    frame.pAttachments = &t->color.view;
    frame.width = t->width;
    frame.height = t->height;
    frame.layers = 1;
    CHECK(vkCreateFramebuffer(device, &frame, NULL, &t->colour_only));
}

/* The descriptors that show `depth`, a mask's outline and its depth: one for each frame in
 * flight, written again the first time it is used after the commands began (the card is
 * done with that frame's then, though not with the other's). */
static VkDescriptorSet under_set(VkImageView depth, VkImageView picture, VkImageView cast)
{
    VkDescriptorImageInfo image[3] = { { 0 } };
    VkDescriptorBufferInfo room = { 0 };
    VkWriteDescriptorSet write[4] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
                                      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET } };
    int i, k, slot = (int)(now - frames);

    for (i = 0; i < under.pair_count; i++)
        if (under.pairs[i].slot == slot && under.pairs[i].depth == depth && under.pairs[i].picture == picture && under.pairs[i].cast == cast)
            break;
    if (i == UNDER_PAIRS) {                         /* full: this frame's set that was used longest ago */
        for (i = -1, k = 0; k < UNDER_PAIRS; k++)
            if (under.pairs[k].slot == slot && under.pairs[k].serial != commands_serial
                && (i < 0 || under.pairs[k].serial < under.pairs[i].serial))
                i = k;
        if (i < 0)
            return VK_NULL_HANDLE;
        under.pairs[i].depth = depth;
        under.pairs[i].picture = picture;
        under.pairs[i].cast = cast;
    } else if (i == under.pair_count) {
        VkDescriptorSetAllocateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        set.descriptorPool = under.pool;
        set.descriptorSetCount = 1;
        set.pSetLayouts = &under.slots;
        CHECK(vkAllocateDescriptorSets(device, &set, &under.pairs[i].set));
        under.pairs[i].depth = depth;
        under.pairs[i].picture = picture;
        under.pairs[i].cast = cast;
        under.pairs[i].serial = 0;
        under.pairs[i].slot = slot;
        under.pair_count++;
        room.buffer = under.room.buffer;
        room.range = 240;
        write[3].dstSet = under.pairs[i].set;
        write[3].dstBinding = SLOT_VERTEX_CONSTANTS;
        write[3].descriptorCount = 1;
        write[3].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
        write[3].pBufferInfo = &room;
        vkUpdateDescriptorSets(device, 1, &write[3], 0, NULL);
    }
    if (under.pairs[i].serial != commands_serial) {
        under.pairs[i].serial = commands_serial;
        image[0].imageView = depth;
        image[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        image[1].imageView = picture;
        image[1].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        image[2].imageView = cast;
        image[2].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        for (k = 0; k < 3; k++) {
            write[k].dstSet = under.pairs[i].set;
            write[k].dstBinding = SLOT_TEXTURES + k;
            write[k].descriptorCount = 1;
            write[k].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            write[k].pImageInfo = &image[k];
        }
        vkUpdateDescriptorSets(device, 3, write, 0, NULL);
    }
    return under.pairs[i].set;
}

/* Towards the light, in the world: where a picture's camera (its rows, in the quad's frame) stands. */
static void light_way(const float rows[12], const float drawn[9], float out[3])
{
    float way[3], length;
    int k;

    for (k = 0; k < 3; k++)         /* what does not move in the picture: along both of its rows */
        way[k] = rows[(k + 1) % 3] * rows[4 + (k + 2) % 3] - rows[(k + 2) % 3] * rows[4 + (k + 1) % 3];
    length = sqrtf(way[0] * way[0] + way[1] * way[1] + way[2] * way[2]);
    for (k = 0; k < 3; k++)
        out[k] = way[0] * drawn[k] + way[1] * drawn[3 + k] + way[2] * drawn[6 + k];
    if (out[1] < 0)
        for (k = 0; k < 3; k++)
            out[k] = -out[k];
    unit(out);
    if (!(length > 1e-6f) || !(out[1] > 0.3f))      /* no camera above the quad (it is on its side, say) */
        memcpy(out, sun_way, sizeof sun_way);
}

/* Over everything solid drawn so far in this view of `t`. */
static void draw_under_quads(Target *t, const float rows[16], const VkViewport *vp, const VkRect2D *inside,
                             const QuadPlace *quad, int count)
{
    VkRenderPassBeginInfo begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkMemoryBarrier written = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    static unsigned views_in, views;    /* how many views this picture has had */
    float frame[60], (*drawn)[9], own[9];
    MaskRows *seen[GAME_QUADS];
    Target *picture[GAME_QUADS], *mask[GAME_QUADS], *shown[GAME_QUADS];
    VkDescriptorSet sets[GAME_QUADS];
    uint32_t offset;
    int i, k, shown_count = 0, any = 0;

    if (!under.pipeline && !under.failed)
        make_under_pipeline();
    if (under.failed)
        return;
    pictures_of_quads(picture, quad, count);
    for (i = 0; i < count; i++) {
        mask[i] = picture[i] ? mask_of(picture[i]) : NULL;
        seen[i] = mask[i] ? mask_rows_of(mask[i]->data & ~MASK_BIT, 0) : NULL;
        if (seen[i] && !seen[i]->n)
            seen[i] = NULL;
        sets[i] = seen[i] ? under_set(t->depth.view, mask[i]->color.view, mask[i]->depth.view) : VK_NULL_HANDLE;
        any |= sets[i] != VK_NULL_HANDLE;
    }
    {   static unsigned calls;
        if (calls++ % 1200 == 0) {
            int with = 0, masked = 0;
            for (i = 0; i < count; i++) {
                with += picture[i] != NULL;
                masked += mask[i] != NULL;
            }
            fprintf(stderr, "[QUADSHADOW] %d quads, %d with a picture, %d with a mask, %d ready to draw\n", count, with, masked, any);
            for (i = 0; i < count && i < 2; i++)
                if (seen[i]) {
                    int best = 0;
                    for (k = 1; k < seen[i]->n; k++)
                        if (seen[i]->seen[k].count > seen[i]->seen[best].count)
                            best = k;
                    fprintf(stderr, "[QUADSHADOW] quad %d: %d camera sets, the most used %u times: %.2f %.2f %.2f %.2f / %.2f %.2f %.2f %.2f / %.2f %.2f %.2f %.2f; frame %.2f %.2f %.2f / %.2f %.2f %.2f / %.2f %.2f %.2f; at %.1f %.1f %.1f\n",
                            i, seen[i]->n, seen[i]->seen[best].count, seen[i]->seen[best].rows[0], seen[i]->seen[best].rows[1],
                            seen[i]->seen[best].rows[2], seen[i]->seen[best].rows[3], seen[i]->seen[best].rows[4],
                            seen[i]->seen[best].rows[5], seen[i]->seen[best].rows[6], seen[i]->seen[best].rows[7],
                            seen[i]->seen[best].rows[8], seen[i]->seen[best].rows[9], seen[i]->seen[best].rows[10],
                            seen[i]->seen[best].rows[11], seen[i]->frame[0][0], seen[i]->frame[0][1], seen[i]->frame[0][2],
                            seen[i]->frame[0][3], seen[i]->frame[0][4], seen[i]->frame[0][5], seen[i]->frame[0][6], seen[i]->frame[0][7],
                            seen[i]->frame[0][8], quad[i].at[0], quad[i].at[1], quad[i].at[2]);
                }
        }
    }
    if (!any)
        return;
    if (views_in != s_frame) {
        views_in = s_frame;
        views = 0;
    }
    if (views == UNDER_VIEWS)
        return;
    end_pass();
    if (!t->colour_only)
        under_target(t);
    memset(frame, 0, sizeof frame);
    memcpy(frame, rows, 64);
    frame[16] = vp->x;
    frame[17] = vp->y;
    frame[18] = vp->width;
    frame[19] = vp->height;
    /* the masks were drawn, and the world's depth with them, a moment ago */
    written.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    written.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(now->cb,
                         VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &written, 0, NULL, 0, NULL);
    change_layout(t->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    for (i = 0; i < count; i++) {                   /* each mask's depth, to be read: once */
        if (!sets[i])
            continue;
        for (k = 0; k < shown_count && shown[k] != mask[i]; k++)
            ;
        if (k == shown_count) {
            shown[shown_count++] = mask[i];
            change_layout(mask[i]->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                          VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
    }
    begin.renderPass = under.pass;
    begin.framebuffer = t->colour_only;
    begin.renderArea.extent.width = t->width;
    begin.renderArea.extent.height = t->height;
    vkCmdBeginRenderPass(now->cb, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdSetViewport(now->cb, 0, 1, vp);
    vkCmdSetScissor(now->cb, 0, 1, inside);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.pipeline);
    for (i = 0; i < count; i++) {
        if (!sets[i])
            continue;
        {   int best = 0;
            for (k = 1; k < seen[i]->n; k++)
                if (seen[i]->seen[k].count > seen[i]->seen[best].count)
                    best = k;
            drawn = &seen[i]->frame[quad[i].player && i < GAME_CAMERAS ? i : 0];
            quad_frame(&quad[i], own);
            for (k = 0; k < 3; k++) {
                frame[20 + k] = quad[i].at[k];
                frame[24 + k] = (*drawn)[k];
                frame[28 + k] = (*drawn)[3 + k];
                frame[32 + k] = (*drawn)[6 + k];
                frame[48 + k] = own[k];
                frame[52 + k] = own[3 + k];
                frame[56 + k] = own[6 + k];
            }
            memcpy(frame + 36, seen[i]->seen[best].rows, 48);
            {   float light[3];
                light_way(seen[i]->seen[best].rows, *drawn, light);
                for (k = 0; k < 3; k++)
                    frame[27 + 4 * k] = light[k];
            }
        }
        offset = (uint32_t)((((now - frames) * UNDER_VIEWS + views) * GAME_QUADS + i) * UNDER_ROOM);
        memcpy(under.room.at + offset, frame, sizeof frame);
        vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.layout, 0, 1, &sets[i], 1, &offset);
        vkCmdDraw(now->cb, 36, 1, 0, 0);
    }
    vkCmdEndRenderPass(now->cb);
    views++;
    change_layout(t->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    for (k = 0; k < shown_count; k++)
        change_layout(shown[k]->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
}
