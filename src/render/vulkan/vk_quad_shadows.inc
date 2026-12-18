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
 * depth then says whether a part of the quad is between that point and the sun:
 * the test a shadow map makes, so it lands right on slopes and under a quad in
 * the air. Points inside the quad itself are left alone. */

#define UNDER_PAIRS 64

static struct {
    VkRenderPass pass;                  /* the colour alone: the depth is read */
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;
    VkSampler sampler;
    struct { VkImageView depth, picture, cast; VkDescriptorSet set; unsigned serial; } pairs[UNDER_PAIRS];
    Buffer room;                                    /* each quad's place: a part for each frame in flight */
    int pair_count;
    int failed;
} under;

/* The pictures the game keeps its quads' shadows in, by where they live. The game
 * says which is a quad's (QuadPlace.picture); a quad a camera follows is not asked
 * about, and its picture is the one drawn every frame. A picture stays as it was
 * between its turns (the game draws one a frame, taking turns). */
#define PICTURE_LIFE 40                 /* frames: how recent a picture is to be a player's */
static struct { Target *target; unsigned frame; float often; } under_pictures[GAME_QUADS * 2];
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
}

/* ---- the mask ---- */

#define MASK_BIT 0x40000000u            /* a mask's addresses: out of the game's memory */
static const float sun_way[3] = { -0.17509f, 0.82666f, -0.53477f };   /* towards the sun */

static int is_picture_draw(const CaptureDraw *d)
{
    return d->target.width == 256 && d->target.height == 256 && d->viewport[0] == 1 && d->viewport[1] == 1
           && d->viewport[2] == 254 && d->viewport[3] == 254;
}

/* The quad whose picture this is: the one the game names, else a player's (the game
 * never asks about the quad a camera follows, and its picture is the one left over). */
static int picture_pose(uint32_t picture, QuadPlace *out)
{
    static unsigned frame = ~0u;
    static QuadPlace quad[GAME_QUADS];
    static int count;
    int i;

    if (frame != s_frame) {
        frame = s_frame;
        count = scenery ? scenery->quads(quad) : 0;
    }
    for (i = 0; i < count; i++)
        if (quad[i].picture == picture) {
            *out = quad[i];
            return 1;
        }
    for (i = 0; i < count; i++)
        if (quad[i].player) {
            *out = quad[i];
            return 1;
        }
    return 0;
}

static void unit(float v[3])
{
    float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    if (length > 1e-6f)
        for (int i = 0; i < 3; i++)
            v[i] /= length;
}

/* What each picture's draws used: the rows of the camera (constants 96 to 98) and
 * how many draws used each, and the quad's frame when they were drawn. */
#define MASK_SEEN 48
typedef struct {
    uint32_t color;
    float frame[9];
    int n;
    unsigned last;                                  /* the frame whose draws these are */
    struct { float rows[12]; unsigned count; } seen[MASK_SEEN];
} MaskRows;
static MaskRows mask_rows[GAME_QUADS * 2];
static int mask_rows_count;

static void *mask_rows_of(uint32_t color, int make)
{
    int i;

    for (i = 0; i < mask_rows_count; i++)
        if (mask_rows[i].color == color)
            return &mask_rows[i];
    if (!make || i == (int)(sizeof mask_rows / sizeof mask_rows[0]))
        return NULL;
    memset(&mask_rows[i], 0, sizeof mask_rows[i]);
    mask_rows[i].color = color;
    mask_rows_count++;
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
    QuadPlace quad;
    float x[3], y[3], z[3];
    int i, k;
    MaskRows *mine;

    if (!scenery || !is_picture_draw(d))
        return;
    for (i = 0; i < shader_count; i++)
        if (shaders[i].handle == d->vertex_shader)
            vs = &shaders[i];
    if (!vs || !vs->world || !picture_pose(d->target.color, &quad))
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

    /* the quad's frame: forward, across it (up cross forward) and up */
    for (k = 0; k < 3; k++)
        z[k] = quad.ahead[k];
    unit(z);
    x[0] = quad.up[1] * z[2] - quad.up[2] * z[1];
    x[1] = quad.up[2] * z[0] - quad.up[0] * z[2];
    x[2] = quad.up[0] * z[1] - quad.up[1] * z[0];
    unit(x);
    y[0] = z[1] * x[2] - z[2] * x[1];
    y[1] = z[2] * x[0] - z[0] * x[2];
    y[2] = z[0] * x[1] - z[1] * x[0];
    memcpy(mine->frame, x, 12);
    memcpy(mine->frame + 3, y, 12);
    memcpy(mine->frame + 6, z, 12);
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

/* The picture of each quad, or NULL. */
static void pictures_of_quads(Target **found, const QuadPlace *quad, int count)
{
    int taken[sizeof under_pictures / sizeof under_pictures[0]] = { 0 };
    int i, j;

    for (i = 0; i < count; i++) {
        found[i] = NULL;
        if (!quad[i].picture)
            continue;
        for (j = 0; j < under_picture_count; j++)
            if (under_pictures[j].target->data == quad[i].picture) {
                found[i] = under_pictures[j].target;
                taken[j] = 1;
            }
    }
    for (i = 0; i < count; i++) {                       /* a player's: the one kept, else the busiest of what is left */
        static Target *kept_pick[2];
        int best = -1, slot = i < 2 ? i : 1;

        if (!quad[i].player)
            continue;
        for (j = 0; j < under_picture_count; j++)
            if (under_pictures[j].target == kept_pick[slot] && !taken[j] && s_frame - under_pictures[j].frame <= 2)
                best = j;
        for (j = 0; best < 0 && j < under_picture_count; j++) {
            float often = under_pictures[j].often * powf(0.9f, (float)(s_frame - under_pictures[j].frame));

            if (!taken[j] && s_frame - under_pictures[j].frame <= PICTURE_LIFE
                && (best < 0 || often > under_pictures[best].often * powf(0.9f, (float)(s_frame - under_pictures[best].frame))))
                best = j;
        }
        if (best >= 0) {
            taken[best] = 1;
            found[i] = under_pictures[best].target;
            kept_pick[slot] = found[i];
        }
    }
}

/* Push constants: the camera's matrix, the view in pixels, then the quad. */
#define UNDER_STRUCTS \
    "cbuffer Quad : register(b0) { float4 row0; float4 row1; float4 row2; float4 row3;\n" \
    "    float4 view; float4 at; float4 xl; float4 yl; float4 zl;\n" \
    "    float4 cam0; float4 cam1; float4 cam2; };\n" \
    "static const float2 sun_slant = float2(0.212, 0.647);\n"    /* metres a shadow moves for each metre of fall */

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
/* as far as a shadow can fall from here: the picture is 2.75 metres across */
"  float3 low = at.xyz + float3(-2, -9, -2), high = at.xyz + float3(2, 0.5, 2);\n"
"  high.xz += 9 * sun_slant;\n"
"  float4 q = float4(lerp(low, high, float3(p[0], p[1], p[2])), 1);\n"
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
"  static const float3 sun = float3(-0.17509, 0.82666, -0.53477);\n"   /* towards the sun */
"  float3 from = p - at.xyz;\n"
"  if (dot(from, sun) < -10) discard;\n"
"  float3 q = float3(dot(from, xl.xyz), dot(from, yl.xyz), dot(from, zl.xyz));\n"     /* in the quad's frame */
"  float3 qv = q + float3(0, -0.65, 0.235);\n"                          /* the game's own origin: its wheels sit at -0.83 up, 0.87 and -0.40 along */
"  float3 cm = float3(dot(cam0.xyz, qv) + cam0.w, dot(cam1.xyz, qv) + cam1.w, dot(cam2.xyz, qv) + cam2.w);\n"
"  float w = cm.z + 20;\n"
"  if (w < 1) discard;\n"
"  float2 ndc = cm.xy / w;\n"
"  float2 at_mask = float2(1 + (0.5 + 0.5 * ndc.x) * 254, 1 + (0.5 - 0.5 * ndc.y) * 254) / 256;\n"
"  if (any(at_mask < 0.01) || any(at_mask > 0.99)) discard;\n"
"  float dark = picture.SampleLevel(linear_clamp, at_mask, 0).a * 0.7;\n"
"  if (dark <= 0.01) discard;\n"
"  if (dot(from, sun) > 0.4) discard;\n"                              /* on the sun's side of the quad: not in its shadow */
"  if (abs(q.x) < 0.8 && abs(q.z) < 1.4 && q.y > -0.08) discard;\n"       /* the quad and its rider: not on themselves */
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
    make_buffer(&under.room, (VkDeviceSize)IN_FLIGHT * GAME_QUADS * 256, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, 0);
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

/* The descriptors that show `depth`, a mask's outline and its depth: made once, and
 * written again the first time they are used after the commands began (nothing is
 * still using them then: a picture waits for the one before). */
static VkDescriptorSet under_set(VkImageView depth, VkImageView picture, VkImageView cast)
{
    VkDescriptorImageInfo image[3] = { { 0 } };
    VkDescriptorBufferInfo room = { 0 };
    VkWriteDescriptorSet write[4] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
                                      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET } };
    int i;

    for (i = 0; i < under.pair_count; i++)
        if (under.pairs[i].depth == depth && under.pairs[i].picture == picture && under.pairs[i].cast == cast)
            break;
    if (i == under.pair_count) {
        VkDescriptorSetAllocateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
        if (i == UNDER_PAIRS)
            return VK_NULL_HANDLE;
        set.descriptorPool = under.pool;
        set.descriptorSetCount = 1;
        set.pSetLayouts = &under.slots;
        CHECK(vkAllocateDescriptorSets(device, &set, &under.pairs[i].set));
        under.pairs[i].depth = depth;
        under.pairs[i].picture = picture;
        under.pairs[i].cast = cast;
        under.pairs[i].serial = 0;
        under.pair_count++;
        room.buffer = under.room.buffer;
        room.range = 192;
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
        for (int k = 0; k < 3; k++) {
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

/* Over everything solid drawn so far in this view of `t`. */
static void draw_under_quads(Target *t, const float rows[16], const VkViewport *vp, const VkRect2D *inside,
                             const QuadPlace *quad, int count)
{
    VkRenderPassBeginInfo begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkMemoryBarrier written = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    float frame[48];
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
                            seen[i]->seen[best].rows[11], seen[i]->frame[0], seen[i]->frame[1], seen[i]->frame[2],
                            seen[i]->frame[3], seen[i]->frame[4], seen[i]->frame[5], seen[i]->frame[6], seen[i]->frame[7],
                            seen[i]->frame[8], quad[i].at[0], quad[i].at[1], quad[i].at[2]);
                }
        }
    }
    if (!any)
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
            for (k = 0; k < 3; k++) {
                frame[20 + k] = quad[i].at[k];
                frame[24 + k] = seen[i]->frame[k];
                frame[28 + k] = seen[i]->frame[3 + k];
                frame[32 + k] = seen[i]->frame[6 + k];
            }
            memcpy(frame + 36, seen[i]->seen[best].rows, 48);
        }
        offset = (uint32_t)(((now - frames) * GAME_QUADS + i) * 256);
        memcpy(under.room.at + offset, frame, 192);
        vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.layout, 0, 1, &sets[i], 1, &offset);
        vkCmdDraw(now->cb, 36, 1, 0, 0);
    }
    vkCmdEndRenderPass(now->cb);
    change_layout(t->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    for (k = 0; k < shown_count; k++)
        change_layout(shown[k]->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
}
