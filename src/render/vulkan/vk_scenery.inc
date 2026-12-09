/* Our own objects in the game's scene (../scenery.h), drawn by vk_renderer.c,
 * which includes this. Our shaders put the game's points where its matrix does,
 * so ours only need that matrix, the viewport of the view and its depth buffer.
 * Each view of a split screen gets them. */

static const char scenery_code[] =
"struct Vertex { float3 position; float pad0; float3 normal; float pad1; float3 colour; float tinted; };\n"
"struct Instance { float3 position; float height; float yaw; float red; float green; float blue; };\n"
"StructuredBuffer<Instance> instances : register(t0);\n"
"StructuredBuffer<Vertex> mesh : register(t1);\n"
"[[vk::push_constant]] cbuffer Camera { float4 row0; float4 row1; float4 row2; float4 row3; };\n"
"struct Out { float4 position : SV_Position; float3 colour : COLOR; };\n"
"Out main(uint v : SV_VertexID, uint i : SV_InstanceID) {\n"
"  Vertex m = mesh[v]; Instance at = instances[i];\n"
"  float s = sin(at.yaw), c = cos(at.yaw);\n"
"  float3 p = m.position * at.height;\n"
"  p = float3(c * p.x + s * p.z, p.y, c * p.z - s * p.x) + at.position;\n"
"  float3 n = float3(c * m.normal.x + s * m.normal.z, m.normal.y, c * m.normal.z - s * m.normal.x);\n"
"  float4 q = float4(p, 1);\n"
"  Out o;\n"
"  o.position = float4(dot(row0, q), dot(row1, q), dot(row2, q), dot(row3, q));\n"
"  float light = 0.55 + 0.45 * saturate(dot(n, normalize(float3(0.4, 0.8, 0.3))));\n"
"  o.colour = (m.tinted > 0 ? float3(at.red, at.green, at.blue) : m.colour) * light;\n"
"  return o;\n"
"}\n";
static const char scenery_pixels[] =
"struct Out { float4 position : SV_Position; float3 colour : COLOR; };\n"
"float4 main(Out i) : SV_Target { return float4(i.colour, 1); }\n";

static const Scenery *scenery;
static struct {
    SceneryCamera camera;
    int drawn;                          /* in this view */
    Target *target;                     /* where the view is */
    uint32_t area[4];
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;
    VkDescriptorSet objects, ground;
    Buffer instances, shape, heights, identity;
    uint32_t count, shape_vertices, ground_vertices, version, used_in;
    int failed;
} extra;

static void make_scenery_pipeline(void)
{
    VkDescriptorSetLayoutBinding two[2];
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPushConstantRange camera = { VK_SHADER_STAGE_VERTEX_BIT, 0, 64 };
    VkDescriptorPoolSize size = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 };
    VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo sets_of = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkPipelineShaderStageCreateInfo stages[2];
    VkPipelineVertexInputStateCreateInfo input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo samples = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineDepthStencilStateCreateInfo depth = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState attachment;
    VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState moving[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    VkDescriptorSetLayout both[2];
    VkDescriptorSet made[2];
    int i;

    memset(two, 0, sizeof two);
    for (i = 0; i < 2; i++) {           /* the shader's t0 and t1 */
        two[i].binding = SLOT_VERTEX_DATA + i;
        two[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        two[i].descriptorCount = 1;
        two[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    }
    slots.bindingCount = 2;
    slots.pBindings = two;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &extra.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &extra.slots;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &camera;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &extra.layout));
    pool.maxSets = 2;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    CHECK(vkCreateDescriptorPool(device, &pool, NULL, &extra.pool));
    both[0] = both[1] = extra.slots;
    sets_of.descriptorPool = extra.pool;
    sets_of.descriptorSetCount = 2;
    sets_of.pSetLayouts = both;
    CHECK(vkAllocateDescriptorSets(device, &sets_of, made));
    extra.objects = made[0];
    extra.ground = made[1];

    memset(stages, 0, sizeof stages);
    for (i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = make_module(i ? scenery_pixels : scenery_code, i);
        stages[i].pName = "main";
        if (!stages[i].module) {
            extra.failed = 1;
            return;
        }
    }
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.lineWidth = 1;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    depth.depthTestEnable = depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    memset(&attachment, 0, sizeof attachment);
    attachment.colorWriteMask = 0xF;
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = moving;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = extra.layout;
    info.renderPass = render_pass;
    CHECK(vkCreateGraphicsPipelines(device, pipeline_cache, 1, &info, NULL, &extra.pipeline));
}

static void scenery_buffer(Buffer *b, const void *data, size_t bytes, VkDescriptorSet set, int slot)
{
    VkDescriptorBufferInfo whole = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    if (b->buffer)
        free_buffer(b);
    make_buffer(b, bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    memcpy(b->at, data, bytes);
    whole.buffer = b->buffer;
    write.dstSet = set;
    write.dstBinding = SLOT_VERTEX_DATA + slot;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &whole;
    vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
}

/* Draws ours into the current view, if it can by now. */
static void draw_scenery(void)
{
    SceneryData data;
    VkViewport vp;
    VkRect2D inside;
    float x, y;

    if (extra.failed || !extra.target || !scenery->data(&extra.camera, &data))
        return;
    if (!extra.pipeline)
        make_scenery_pipeline();
    if (extra.failed)
        return;
    if (data.version != extra.version) {
        if (extra.used_in == s_frame)
            return;                     /* in use by this frame: next one */
        CHECK(vkDeviceWaitIdle(device));
        extra.version = data.version;
        extra.count = data.count;
        extra.shape_vertices = data.shape_vertices;
        extra.ground_vertices = data.ground_vertices;
        if (data.count) {
            scenery_buffer(&extra.instances, data.instances,
                           (size_t)data.count * sizeof *data.instances, extra.objects, 0);
            scenery_buffer(&extra.shape, data.shape,
                           (size_t)data.shape_vertices * sizeof *data.shape, extra.objects, 1);
        }
        if (data.ground_vertices) {
            scenery_buffer(&extra.identity, data.identity, sizeof *data.identity, extra.ground, 0);
            scenery_buffer(&extra.heights, data.ground,
                           (size_t)data.ground_vertices * sizeof *data.ground, extra.ground, 1);
        }
    }
    begin_pass(extra.target);
    x = (float)extra.target->width / 640;
    y = (float)extra.target->height / 480;
    vp.x = extra.area[0] * x;
    vp.y = (extra.area[1] + extra.area[3]) * y;
    vp.width = extra.area[2] * x;
    vp.height = -(float)extra.area[3] * y;
    vp.minDepth = 0;
    vp.maxDepth = 1;
    inside.offset.x = (int32_t)(extra.area[0] * x);
    inside.offset.y = (int32_t)(extra.area[1] * y);
    inside.extent.width = (uint32_t)(extra.area[2] * x);
    inside.extent.height = (uint32_t)(extra.area[3] * y);
    vkCmdSetViewport(now->cb, 0, 1, &vp);
    vkCmdSetScissor(now->cb, 0, 1, &inside);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, extra.pipeline);
    vkCmdPushConstants(now->cb, extra.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, 64, extra.camera.rows);
    if (extra.count) {
        vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, extra.layout, 0, 1,
                                &extra.objects, 0, NULL);
        vkCmdDraw(now->cb, extra.shape_vertices, extra.count, 0, 0);
    }
    if (extra.ground_vertices) {
        vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, extra.layout, 0, 1,
                                &extra.ground, 0, NULL);
        vkCmdDraw(now->cb, extra.ground_vertices, 1, 0, 0);
    }
    extra.used_in = s_frame;
    extra.drawn = 1;
    bound.pipeline = VK_NULL_HANDLE;    /* the game's draws bind theirs again */
    bound.have_area = 0;
}

/* A view is over: at a clear of the screen, and at the end of a frame. */
static void scenery_view_end(void)
{
    if (!scenery)
        return;
    if (!extra.drawn)
        draw_scenery();
    memset(&extra.camera, 0, sizeof extra.camera);
    extra.drawn = 0;
    extra.target = NULL;
}

/* Before each of the game's draws to the screen. Ours go just ahead of the
 * first see-through effect, so that dust goes over them. */
static void scenery_before(const CaptureDraw *d, Target *target, const float (*constants)[4],
                           int world)
{
    if (!scenery || extra.drawn || d->target.width != 640 || d->target.height != 480)
        return;
    if (!d->depth_test || (!d->depth_write && d->blend))
        draw_scenery();
    if (!extra.drawn && d->depth_test) {
        int knew = extra.camera.known;
        scenery->look(&extra.camera, constants, world, d->depth_write != 0, d->blend != 0);
        if (extra.camera.known && !knew) {
            extra.target = target;
            Draw_Area(&d->target, d->viewport, extra.area);
        }
    }
}
