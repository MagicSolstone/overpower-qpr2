/* Shadows under the quads on a ground of our own, included by vk_scenery.inc.
 *
 * The game shadows a quad by drawing its track's own surfaces under it again. A
 * map with its own ground has none, so nothing is shadowed there. These are
 * ours: a box round each quad, and in it every pixel whose depth puts it on a
 * surface below that quad, along the sun, is darkened. That sits right on any
 * ground, the game's models and ours alike, and under a quad in the air. */

#define QUADS_MOST 16

static struct {
    VkRenderPass pass;                  /* the colour alone: the depth is read */
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;
    int failed;
} under;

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
/* as far as a shadow can fall from here */
"  float3 low = at.xyz + float3(-1.8, -8, -1.8), high = at.xyz + float3(1.8, 0.5, 1.8);\n"
"  high.xz += 8 * sun_slant;\n"
"  float4 q = float4(lerp(low, high, float3(p[0], p[1], p[2])), 1);\n"
"  return float4(dot(row0, q), dot(row1, q), dot(row2, q), dot(row3, q));\n"
"}\n";

static const char under_pixels[] =
UNDER_STRUCTS
"Texture2D<float> depth : register(t0);\n"
"float4 main(float4 pixel : SV_Position) : SV_Target {\n"
"  float d = depth.Load(int3(pixel.xy, 0));\n"
"  if (d >= 1) discard;\n"                                      /* sky */
/* the point this pixel shows: where the three planes of its place and depth meet */
"  float2 n = (pixel.xy - view.xy) / view.zw * 2 - 1;\n"
"  float4 a = row0 - n.x * row3, b = row1 - n.y * row3, c = row2 - d * row3;\n"
"  float3 p = -(a.w * cross(b.xyz, c.xyz) + b.w * cross(c.xyz, a.xyz) + c.w * cross(a.xyz, b.xyz))\n"
"             / dot(a.xyz, cross(b.xyz, c.xyz));\n"
"  if (dot(p - at.xyz, up.xyz) > -0.2) discard;\n"             /* the quad itself and its rider */
"  float fall = max(at.y - p.y, 0);\n"
"  float2 from = p.xz - fall * sun_slant - at.xz;\n"
"  float2 forward = normalize(ahead.xz + float2(0.0001, 0));\n"
"  float along = dot(from, forward), across = dot(from, float2(-forward.y, forward.x));\n"
"  float dark = 0.6 * (1 - smoothstep(0.65, 1.15, length(float2(along / 1.3, across / 1.05))))\n"
"             * saturate(1 - (fall - 0.5) / 7.5);\n"
"  if (dark <= 0) discard;\n"
"  return float4(1 - dark, 1 - dark, 1 - dark, 1);\n"
"}\n";

static void make_under_pipeline(void)
{
    VkAttachmentDescription colour = { 0 };
    VkAttachmentReference used = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription subpass = { 0 };
    VkRenderPassCreateInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkDescriptorSetLayoutBinding binding = { 0 };
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPushConstantRange quad = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128 };
    VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, MAX_TARGETS };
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
    binding.binding = SLOT_TEXTURES;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    slots.bindingCount = 1;
    slots.pBindings = &binding;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &under.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &under.slots;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &quad;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &under.layout));
    pool.maxSets = MAX_TARGETS;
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

/* What a target needs for this: its colour alone, and its depth to read. */
static void under_target(Target *t)
{
    VkFramebufferCreateInfo frame = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkDescriptorSetAllocateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorImageInfo image = { 0 };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    frame.renderPass = under.pass;
    frame.attachmentCount = 1;
    frame.pAttachments = &t->color.view;
    frame.width = t->width;
    frame.height = t->height;
    frame.layers = 1;
    CHECK(vkCreateFramebuffer(device, &frame, NULL, &t->colour_only));
    if (!t->depth_set) {
        set.descriptorPool = under.pool;
        set.descriptorSetCount = 1;
        set.pSetLayouts = &under.slots;
        CHECK(vkAllocateDescriptorSets(device, &set, &t->depth_set));
    }
    image.imageView = t->depth.view;
    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    write.dstSet = t->depth_set;
    write.dstBinding = SLOT_TEXTURES;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write.pImageInfo = &image;
    vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
}

/* Over everything solid drawn so far in this view of `t`. */
static void draw_under_quads(Target *t, const float rows[16], const VkViewport *vp, const VkRect2D *inside,
                             const QuadPlace *quad, int count)
{
    VkRenderPassBeginInfo begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    float frame[32];
    int i, k;

    if (!under.pipeline && !under.failed)
        make_under_pipeline();
    if (under.failed)
        return;
    end_pass();
    if (!t->colour_only)
        under_target(t);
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
    vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, under.layout, 0, 1, &t->depth_set, 0, NULL);
    memset(frame, 0, sizeof frame);
    memcpy(frame, rows, 64);
    frame[16] = vp->x;
    frame[17] = vp->y;
    frame[18] = vp->width;
    frame[19] = vp->height;
    for (i = 0; i < count; i++) {
        for (k = 0; k < 3; k++) {
            frame[20 + k] = quad[i].at[k];
            frame[24 + k] = quad[i].ahead[k];
            frame[28 + k] = quad[i].up[k];
        }
        vkCmdPushConstants(now->cb, under.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof frame, frame);
        vkCmdDraw(now->cb, 36, 1, 0, 0);
    }
    vkCmdEndRenderPass(now->cb);
    change_layout(t->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
}
