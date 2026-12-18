/* Shadows under the quads on a ground of our own, included by vk_scenery.inc.
 *
 * The game shadows a quad in two steps: it draws the quad and its rider from
 * above into a 256 by 256 picture of its own, then draws the track's own
 * surfaces again with that picture laid over them (the world's shader
 * projects each point along the sun onto the picture). A map with ground of
 * its own has no surfaces of the game's to redraw, so the second step is
 * missing and nothing is shadowed.
 *
 * The first step still happens, so these are the game's own pictures. Here the
 * second step is done in the picture of the screen: a box round each quad, and
 * in it every pixel whose depth puts it on a surface below that quad, along the
 * sun, is darkened by what the quad's picture holds at that spot. That sits
 * right on any ground, the game's models and ours alike, and under a quad in
 * the air.
 *
 * What the game's shader does, measured on an original track: the point goes to
 * the picture's middle at the quad, its sides are the quad's forward (turned
 * away) and across it, both laid flat against the sun, and the picture spans
 * 2.75 metres. */

#define UNDER_PAIRS 64

static struct {
    VkRenderPass pass;                  /* the colour alone: the depth is read */
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;
    VkSampler sampler;
    struct { VkImageView depth, picture; VkDescriptorSet set; unsigned serial; } pairs[UNDER_PAIRS];
    int pair_count;
    int failed;
} under;

/* The pictures the game keeps its quads' shadows in. It draws one quad's picture
 * a frame, taking turns, so a picture stays as it was between its turns. As many
 * of the most recently drawn as there are quads belong to them. The picture of
 * a quad a camera follows is the one drawn every frame; the others keep one
 * order, by where they live. */
#define PICTURE_LIFE 40                 /* frames: older ones are of quads that left */
static struct { Target *target; unsigned frame; float often; } under_pictures[GAME_QUADS * 2];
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

/* The pictures of `count` quads, in the order of the quads: the first `players` of
 * them are followed by a camera. */
static int pictures_of_quads(Target **found, int count, int players)
{
    int taken[sizeof under_pictures / sizeof under_pictures[0]] = { 0 };
    float often[GAME_QUADS];
    int n = 0, i, j;

    if (count > GAME_QUADS)
        count = GAME_QUADS;
    while (n < count) {                                 /* the freshest not taken */
        int best = -1;
        for (i = 0; i < under_picture_count; i++)
            if (!taken[i] && s_frame - under_pictures[i].frame <= PICTURE_LIFE
                && (best < 0 || under_pictures[i].frame > under_pictures[best].frame))
                best = i;
        if (best < 0)
            break;
        taken[best] = 1;
        often[n] = under_pictures[best].often * powf(0.9f, (float)(s_frame - under_pictures[best].frame));
        found[n++] = under_pictures[best].target;
    }
    if (players > n)
        players = n;
    for (i = 0; i < players; i++) {                     /* the busiest, first */
        int busiest = i;
        Target *tt;
        float ff;

        for (j = i + 1; j < n; j++)
            if (often[j] > often[busiest])
                busiest = j;
        tt = found[i]; found[i] = found[busiest]; found[busiest] = tt;
        ff = often[i]; often[i] = often[busiest]; often[busiest] = ff;
    }
    for (i = players + 1; i < n; i++)                   /* the rest in order of where they live */
        for (j = i; j > players && found[j]->data < found[j - 1]->data; j--) {
            Target *tt = found[j];
            found[j] = found[j - 1];
            found[j - 1] = tt;
        }
    return n;
}

/* Push constants: the camera's matrix, the view in pixels, then the quad. */
#define UNDER_STRUCTS \
    "[[vk::push_constant]] cbuffer Quad { float4 row0; float4 row1; float4 row2; float4 row3;\n" \
    "    float4 view; float4 at; float4 ahead; float4 up; };\n" \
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
"Texture2D<float4> picture : register(t1);\n"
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
"  float high = dot(from, sun);\n"
"  if (high > -0.25 || high < -10) discard;\n"                  /* the quad itself, or what is above it */
"  float3 f = ahead.xyz - dot(ahead.xyz, sun) * sun;\n"
"  f = f / max(length(f), 0.001);\n"
"  float2 at_picture = 0.5 + 0.3636 * float2(dot(from, -f), dot(from, cross(f, sun)));\n"
"  if (any(at_picture < 0.01) || any(at_picture > 0.99)) discard;\n"
"  float dark = picture.SampleLevel(linear_clamp, at_picture, 0).a * 0.7;\n"
"  if (dark <= 0.01) discard;\n"
"  return float4(1 - dark, 1 - dark, 1 - dark, 1);\n"
"}\n";

static void make_under_pipeline(void)
{
    VkAttachmentDescription colour = { 0 };
    VkAttachmentReference used = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription subpass = { 0 };
    VkRenderPassCreateInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkDescriptorSetLayoutBinding binding[3];
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkSamplerCreateInfo sampling = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPushConstantRange quad = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128 };
    VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 2 * UNDER_PAIRS };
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
    for (i = 0; i < 2; i++) {                       /* the depth, then the quad's picture */
        binding[i].binding = SLOT_TEXTURES + i;
        binding[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        binding[i].descriptorCount = 1;
        binding[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    binding[2].binding = SLOT_SAMPLERS;
    binding[2].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    binding[2].descriptorCount = 1;
    binding[2].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    binding[2].pImmutableSamplers = &under.sampler;
    slots.bindingCount = 3;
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

/* The descriptors that show `depth` and `picture`: made once, and written again
 * the first time they are used after the commands began (nothing is still using
 * them then: a picture waits for the one before). */
static VkDescriptorSet under_set(VkImageView depth, VkImageView picture)
{
    VkDescriptorImageInfo image[2] = { { 0 } };
    VkWriteDescriptorSet write[2] = { { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET }, { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET } };
    int i;

    for (i = 0; i < under.pair_count; i++)
        if (under.pairs[i].depth == depth && under.pairs[i].picture == picture)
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
        under.pairs[i].serial = 0;
        under.pair_count++;
    }
    if (under.pairs[i].serial != commands_serial) {
        under.pairs[i].serial = commands_serial;
        image[0].imageView = depth;
        image[0].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        image[1].imageView = picture;
        image[1].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        for (int k = 0; k < 2; k++) {
            write[k].dstSet = under.pairs[i].set;
            write[k].dstBinding = SLOT_TEXTURES + k;
            write[k].descriptorCount = 1;
            write[k].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
            write[k].pImageInfo = &image[k];
        }
        vkUpdateDescriptorSets(device, 2, write, 0, NULL);
    }
    return under.pairs[i].set;
}

/* Over everything solid drawn so far in this view of `t`. */
static void draw_under_quads(Target *t, const float rows[16], const VkViewport *vp, const VkRect2D *inside,
                             const QuadPlace *quad, int count)
{
    VkRenderPassBeginInfo begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkMemoryBarrier written = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    float frame[32];
    Target *picture[GAME_QUADS];
    int i, k, pictures, begun = 0;

    if (!under.pipeline && !under.failed)
        make_under_pipeline();
    if (under.failed)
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
    for (i = 0, k = 0; i < count; i++)
        k += quad[i].player;
    pictures = pictures_of_quads(picture, count, k);
    for (i = 0; i < pictures; i++) {
        VkDescriptorSet set = under_set(t->depth.view, picture[i]->color.view);

        if (!set)
            continue;
        if (!begun) {
            /* the pictures were drawn, and the world's depth with them, a moment ago */
            written.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
            written.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            vkCmdPipelineBarrier(now->cb,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 1, &written, 0, NULL, 0, NULL);
            change_layout(t->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                          VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            begin.renderPass = under.pass;
            begin.framebuffer = t->colour_only;
            begin.renderArea.extent.width = t->width;
            begin.renderArea.extent.height = t->height;
            vkCmdBeginRenderPass(now->cb, &begin, VK_SUBPASS_CONTENTS_INLINE);
            vkCmdSetViewport(now->cb, 0, 1, vp);
            vkCmdSetScissor(now->cb, 0, 1, inside);
            vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.pipeline);
            begun = 1;
        }
        vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.layout, 0, 1, &set, 0, NULL);
        for (k = 0; k < 3; k++) {
            frame[20 + k] = quad[i].at[k];
            frame[24 + k] = quad[i].ahead[k];
            frame[28 + k] = quad[i].up[k];
        }
        vkCmdPushConstants(now->cb, under.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof frame, frame);
        vkCmdDraw(now->cb, 36, 1, 0, 0);
    }
    if (!begun)
        return;
    vkCmdEndRenderPass(now->cb);
    change_layout(t->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
}
