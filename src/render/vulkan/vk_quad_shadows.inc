/* Shadows under the quads on a ground of our own, included by vk_scenery.inc.
 *
 * The game shadows a quad in two steps: it draws the quad and its rider from
 * above into a 256 by 256 picture of its own, then draws the track's own
 * surfaces again with that picture laid over them. A map with ground of its own
 * has no surfaces of the game's to redraw, so the second step is missing and
 * nothing is shadowed.
 *
 * The picture's camera turns with the quad in ways that are not worth following
 * (its twist changes with the quad's pitch and roll), so the picture itself is
 * not used. Each draw into a picture is made a second time into a mask of ours,
 * with the same vertices and shaders but a camera of ours: straight along the
 * sun, its sides fixed to the world, so it cannot be turned the wrong way. The
 * mask keeps the quad's outline in its colour and, in its depth, how far up the
 * sun's way each part of the quad is. Then, in the picture of the screen, a box
 * round each quad darkens every pixel whose depth puts it on a surface with the
 * quad's outline between it and the sun: the test a shadow map makes, so it
 * lands right on slopes and under a quad in the air, and the quad does not
 * shade itself.
 *
 * The game gives these draws the quad's own place (the vertices are in a frame
 * of the quad's: right, up, forward as QuadPlace gives them) and its camera in
 * constants 96 to 99; those four rows are what is replaced. */

#define UNDER_PAIRS 64

static struct {
    VkRenderPass pass;                  /* the colour alone: the depth is read */
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;
    VkSampler sampler;
    struct { VkImageView depth, picture, cast; VkDescriptorSet set; unsigned serial; } pairs[UNDER_PAIRS];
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
#define MASK_HALF 2.0f                  /* metres from the middle of a mask to its edge */
#define MASK_REACH 0.1f                 /* depth for each metre up the sun's way */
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

/* After a draw into a picture: the same draw into its mask, the quad's frame turned
 * into ours. Called for every draw; only the quads' own pass is of interest. */
static void quad_mask_draw(const CaptureDraw *d)
{
    static float over[CAPTURE_CONSTANTS / 16][4];
    const Blob *constants;
    const Shader *vs = NULL;
    CaptureDraw copy;
    QuadPlace quad;
    float x[3], y[3], z[3], a[3], b[3], sun_local[3];
    int i, k;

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
    memcpy(over, constants->data, CAPTURE_CONSTANTS);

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
    /* the mask's sides: across and along what the sun lights, fixed to the world (see the shader) */
    a[0] = sun_way[2]; a[1] = 0; a[2] = -sun_way[0];
    unit(a);
    b[0] = sun_way[1] * a[2] - sun_way[2] * a[1];
    b[1] = sun_way[2] * a[0] - sun_way[0] * a[2];
    b[2] = sun_way[0] * a[1] - sun_way[1] * a[0];
    for (k = 0; k < 3; k++)
        sun_local[k] = sun_way[0] * (k == 0 ? x[0] : k == 1 ? y[0] : z[0])
                     + sun_way[1] * (k == 0 ? x[1] : k == 1 ? y[1] : z[1])
                     + sun_way[2] * (k == 0 ? x[2] : k == 1 ? y[2] : z[2]);
    for (k = 0; k < 3; k++) {
        const float *axis = k == 0 ? x : k == 1 ? y : z;
        over[96][k] = (a[0] * axis[0] + a[1] * axis[1] + a[2] * axis[2]) / MASK_HALF;
        over[97][k] = (b[0] * axis[0] + b[1] * axis[1] + b[2] * axis[2]) / MASK_HALF;
        over[98][k] = -MASK_REACH * sun_local[k];
        over[99][k] = 0;
    }
    over[96][3] = over[97][3] = 0;
    over[98][3] = 0.5f;                             /* depth is the clip's z as it is (the library's c58 and c59 leave it) */
    over[99][3] = 1;
    copy = *d;
    copy.target.color |= MASK_BIT;
    copy.target.depth |= MASK_BIT;
    copy.depth_test = copy.depth_write = 1;         /* the game paints these in order; the mask keeps the highest */
    copy.depth_func = 0x201;
    copy.cull = 0;                                  /* a camera of ours may turn the faces round */
    draw_one(&copy, (const float (*)[4])over);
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
    copy = *c;
    copy.target.color |= MASK_BIT;
    copy.target.depth |= MASK_BIT;
    clear(&copy, has_viewport);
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
    for (i = 0; i < count; i++) {                       /* a player's: the busiest of what is left */
        int best = -1;

        if (!quad[i].player)
            continue;
        for (j = 0; j < under_picture_count; j++) {
            float often = under_pictures[j].often * powf(0.9f, (float)(s_frame - under_pictures[j].frame));

            if (!taken[j] && s_frame - under_pictures[j].frame <= PICTURE_LIFE
                && (best < 0 || often > under_pictures[best].often * powf(0.9f, (float)(s_frame - under_pictures[best].frame))))
                best = j;
        }
        if (best >= 0) {
            taken[best] = 1;
            found[i] = under_pictures[best].target;
        }
    }
}

/* Push constants: the camera's matrix, the view in pixels, then the quad. */
#define UNDER_STRUCTS \
    "[[vk::push_constant]] cbuffer Quad { float4 row0; float4 row1; float4 row2; float4 row3;\n" \
    "    float4 view; float4 at; };\n" \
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
"  float high = dot(from, sun);\n"                            /* how far up the sun's way this point is */
"  if (high < -10) discard;\n"
"  float3 across = normalize(float3(sun.z, 0, -sun.x));\n"    /* the mask's sides (quad_mask_draw) */
"  float3 along = cross(sun, across);\n"
"  float2 at_mask = float2(0.5 + 0.2480 * dot(from, across), 0.5 - 0.2480 * dot(from, along));\n"
"  if (any(at_mask < 0.01) || any(at_mask > 0.99)) discard;\n"
"  float dark = picture.SampleLevel(linear_clamp, at_mask, 0).a * 0.7;\n"
"  if (dark <= 0.01) discard;\n"
"  uint w, h;\n"
"  cast.GetDimensions(w, h);\n"
"  float up_there = (0.5 - cast.Load(int3(int2(at_mask * float2(w, h)), 0))) / 0.1;\n"
"  if (up_there < high + 0.06) discard;\n"                    /* nothing of the quad between here and the sun */
"  return float4(1 - dark, 1 - dark, 1 - dark, 1);\n"
"}\n\n";

static void make_under_pipeline(void)
{
    VkAttachmentDescription colour = { 0 };
    VkAttachmentReference used = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription subpass = { 0 };
    VkRenderPassCreateInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkDescriptorSetLayoutBinding binding[4];
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkSamplerCreateInfo sampling = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPushConstantRange quad = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128 };
    VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 3 * UNDER_PAIRS };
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
    slots.bindingCount = 4;
    slots.pBindings = binding;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &under.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &under.slots;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &quad;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &under.layout));
    pool.maxSets = UNDER_PAIRS;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    CHECK(vkCreateDescriptorPool(device, &pool, NULL, &under.pool));

    memset(stages, 0, sizeof stages);
    for (i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = make_module(i ? under_pixels : under_vertex, i);
        stages[i].pName = "main";
        if (!stages[i].module) {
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
    VkWriteDescriptorSet write[3] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET },
                                      { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET } };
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
    float frame[24];
    Target *picture[GAME_QUADS], *mask[GAME_QUADS], *shown[GAME_QUADS];
    VkDescriptorSet sets[GAME_QUADS];
    int i, k, shown_count = 0, any = 0;

    if (!under.pipeline && !under.failed)
        make_under_pipeline();
    if (under.failed)
        return;
    pictures_of_quads(picture, quad, count);
    for (i = 0; i < count; i++) {
        mask[i] = picture[i] ? mask_of(picture[i]) : NULL;
        sets[i] = mask[i] ? under_set(t->depth.view, mask[i]->color.view, mask[i]->depth.view) : VK_NULL_HANDLE;
        any |= sets[i] != VK_NULL_HANDLE;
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
        vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.layout, 0, 1, &sets[i], 0, NULL);
        for (k = 0; k < 3; k++)
            frame[20 + k] = quad[i].at[k];
        vkCmdPushConstants(now->cb, under.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof frame, frame);
        vkCmdDraw(now->cb, 36, 1, 0, 0);
    }
    vkCmdEndRenderPass(now->cb);
    change_layout(t->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    for (k = 0; k < shown_count; k++)
        change_layout(shown[k]->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
}
