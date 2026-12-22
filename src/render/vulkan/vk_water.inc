/* The water of a custom map (water.h), included by vk_scenery.inc after the lamps.
 *
 * Drawn once over the finished solid picture of a view, before the game's dust and splashes: every pixel's line of
 * sight is met with the flat sheets, and where one is nearer than what the depth buffer holds, the pixel becomes water.
 * What is under it shows through, bent by the waves and lost in the water's colour the deeper it lies; over that goes
 * what the surface mirrors, more of it the flatter it is looked along: the hills and sky the view itself shows, found by
 * walking the mirrored line through the depth buffer, or else a sky made of the fog's colour. The sun glints on it, and
 * it breaks white in a thin line round whatever stands in it.
 * With the eye below a sheet only the water's colour is laid over the view.
 * The picture under it is a copy, as a picture cannot be read while it is drawn into. */

static Water track_water;
static double water_clock = -1;         /* the tests stop the waves with it */

void VkRenderer_SetTrackWater(const void *water)
{
    if (water)
        track_water = *(const Water *)water;
    else
        track_water.count = 0;
}

typedef struct {
    float rows[16];                     /* the camera, from the eye */
    float view[4], fog[4], fog_colour[4], ambient[4], light[4], sun[4];     /* sun.w: sheets; light.w: seconds */
    float eye[4];                       /* where the waves are counted from */
    float inside[4];                    /* the view's own pixels: first, one past the last */
    float sheet[WATER_MOST][12];        /* as in the file, from the eye */
} WaterRoom;

static struct {
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline over;
    VkSampler sampler;
    Image below;
    uint32_t width, height;
    int failed;
} water;

static const char water_vertex[] =
"float4 main(uint id : SV_VertexID) : SV_Position {\n"
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * 2 - 1, 0, 1);\n"
"}\n";

static const char water_pixels[] =
"cbuffer Room : register(b1) { float4 row0; float4 row1; float4 row2; float4 row3;\n"
"  float4 view; float4 fog; float4 fog_colour; float4 ambient; float4 light; float4 sun; float4 eye; float4 inside;\n"
"  float4 sheet[96]; };\n"
"Texture2D<float> depth : register(t0);\n"
"Texture2D<float4> below : register(t1);\n"
"SamplerState smooth_edge : register(s0);\n"
"float3 way(float2 pix) {\n"                                    /* a pixel's line of sight, one metre along the view */
"  float2 n = (pix - view.xy) / view.zw * 2 - 1;\n"
"  float3 d = cross(row0.xyz - n.x * row3.xyz, row1.xyz - n.y * row3.xyz);\n"
"  return d / dot(d, row3.xyz);\n"
"}\n"
/* how far along the view what a pixel shows is: the depth is z / w, and both grow evenly along the line */
"float far_at(float2 pix, float3 d) {\n"
"  float seen = depth.Load(int3(clamp(pix, inside.xy, inside.zw - 1), 0));\n"
"  if (seen >= 1) return 1e6;\n"
"  float down = dot(row2.xyz, d) - seen;\n"
"  return abs(down) > 1e-9 ? clamp((seen * row3.w - row2.w) / down, 0, 1e6) : 1e6;\n"
"}\n"
"float2 place(float3 p) {\n"
"  float4 q = float4(p, 1);\n"
"  return view.xy + (float2(dot(row0, q), dot(row1, q)) / dot(row3, q) * 0.5 + 0.5) * view.zw;\n"
"}\n"
"float3 picture(float2 pix) { return below.SampleLevel(smooth_edge, clamp(pix, inside.xy + 0.5, inside.zw - 0.5) / eye.w / float2(1, fog.w), 0).rgb; }\n"
/* how steep the waves are at a place: long ones that wander, short ones on them; those finer than `pixel` metres are left out */
"float2 waves(float2 p, float pixel) {\n"
"  static const float3 wave[7] = { float3(0.36, 0.17, 0.030), float3(-0.29, 0.62, 0.028), float3(1.13, -0.71, 0.026),\n"
"    float3(-1.9, -1.35, 0.024), float3(2.2, 3.4, 0.021), float3(-5.6, 2.9, 0.018), float3(6.1, -8.3, 0.015) };\n"
"  float t = light.w;\n"
"  p += float2(sin(p.y * 0.11 + t * 0.21), sin(p.x * 0.093 - t * 0.17)) * 1.7;\n"
"  p += float2(sin(p.y * 0.71 + t * 0.5), sin(p.x * 0.83 + t * 0.43)) * 0.22;\n"
"  float2 slope = 0;\n"
"  for (int i = 0; i < 7; i++) {\n"
"    float k = length(wave[i].xy);\n"
"    float seen = saturate(1.5 - pixel * k * 0.5);\n"
"    slope += wave[i].xy / k * cos(dot(wave[i].xy, p) + sqrt(9.8 * k) * t * 0.55) * wave[i].z * seen;\n"
"  }\n"
"  return slope;\n"
"}\n"
"float3 mirrored(float3 from, float3 r, float2 pix) {\n"
"  float3 sky = lerp(fog_colour.rgb, fog_colour.rgb * float3(0.62, 0.78, 1.0), saturate(r.y * 1.6));\n"
"  float jitter = frac(52.9829189 * frac(dot(floor(pix), float2(0.06711056, 0.00583715))));\n"
"  float reach = min(500, 60 + 6 * length(from)), before = 0;\n"
"  for (int i = 1; i <= 28; i++) {\n"
"    float s = (i - jitter) / 28.0;\n"
"    float along = reach * s * s;\n"
"    float3 p = from + r * along;\n"
"    float w = dot(row3, float4(p, 1));\n"
"    if (w < 0.2) return sky;\n"
"    float2 at = place(p);\n"
"    if (any(at < inside.xy) || any(at >= inside.zw)) break;\n"
"    float gap = w - far_at(at, way(at));\n"
"    if (gap > 0 && gap < (along - before) * 1.5 + 0.3) {\n"
"      float2 off = min(at - inside.xy, inside.zw - at) / (inside.zw - inside.xy);\n"
"      return lerp(sky, picture(at), saturate(min(off.x, off.y) * 12));\n"       /* no hard edge where the view ends */
"    }\n"
"    before = along;\n"
"  }\n"
"  float3 end = r * 4000;\n"                                    /* nothing in its way: the sky itself, if it is in view */
"  if (dot(row3.xyz, r) > 0.02) {\n"
"    float2 at = place(end);\n"
"    float2 off = min(at - inside.xy, inside.zw - at) / (inside.zw - inside.xy);\n"
"    if (min(off.x, off.y) > 0 && depth.Load(int3(at, 0)) >= 1)\n"
"      return lerp(sky, picture(at), saturate(min(off.x, off.y) * 6));\n"
"  }\n"
"  return sky;\n"
"}\n"
"float4 main(float4 pixel : SV_Position) : SV_Target {\n"
"  float3 d = way(pixel.xy);\n"
"  float behind = far_at(pixel.xy, d), near = behind;\n"
"  int which = -1;\n"
"  bool under = false;\n"
"  for (int i = 0; i < (int)sun.w; i++) {\n"
"    float4 a = sheet[i * 3], b = sheet[i * 3 + 1];\n"
"    if (a.y > 0) {\n"                                         /* the eye is lower than it: is it in this water? */
"      if (abs(dot(a.xz, float2(a.w, b.x))) <= b.y && abs(dot(a.xz, float2(-b.x, a.w))) <= b.z) { which = i; under = true; near = 0; break; }\n"
"      continue;\n"
"    }\n"
"    if (d.y >= -1e-6) continue;\n"
"    float t = a.y / d.y;\n"
"    float2 off = d.xz * t - a.xz;\n"
"    if (t < near && abs(dot(off, float2(a.w, b.x))) <= b.y && abs(dot(off, float2(-b.x, a.w))) <= b.z) { near = t; which = i; }\n"
"  }\n"
"  if (which < 0) discard;\n"
"  float4 a = sheet[which * 3], b = sheet[which * 3 + 1], c = sheet[which * 3 + 2];\n"
"  float3 own = float3(b.w, c.x, c.y) * saturate((ambient.rgb + light.rgb * 0.83) / 1.0633);\n"
"  float3 lost = lerp(float3(0.16, 0.08, 0.06), float3(2.6, 2.0, 1.8), c.z * c.z);\n"        /* of the light, in a metre */
"  float metre = length(d);\n"
"  if (under) {\n"
"    float to = d.y > 1e-6 ? min(behind, a.y / d.y) : behind;\n"
"    return float4(lerp(own, picture(pixel.xy), exp(-lost * min(to * metre, 200))), 1);\n"
"  }\n"
"  float3 p = d * near, v = d / metre;\n"
"  float2 at = eye.xz + p.xz;\n"
"  float size = near / view.z * 2 / max(-v.y, 0.04) / length(row0.xyz);\n"                    /* metres of water in a pixel */
"  float2 slope = waves(at, size);\n"
"  float3 n = normalize(float3(-slope.x, 1, -slope.y));\n"
/* what is under it, from where the waves bend the sight to, unless that is something in front of the water */
"  float2 shift = slope * min(behind - near, 3) / near * abs(view.zw) * 0.35;\n"
"  float2 bent = pixel.xy + float2(shift.x, shift.y);\n"
"  float3 bent_way = way(bent);\n"
"  float bottom = far_at(bent, bent_way);\n"
"  float through = bottom * length(bent_way) - near * metre;\n"
"  if (bottom < near + 0.02) { bent = pixel.xy; through = (behind - near) * metre; }\n"
"  float deep = saturate((behind * d.y - a.y) * -1 / 0.35);\n"                                /* 0 at the very edge */
"  float3 clear = exp(-lost * min(through, 200));\n"
"  float shown = saturate(near * fog.x + fog.y);\n"
"  float3 colour = picture(bent) * clear + lerp(fog_colour.rgb, own, shown) * (1 - clear);\n"
/* what it mirrors */
"  float3 r = reflect(v, n);\n"
"  r.y = abs(r.y) + 0.002;\n"
"  r = normalize(r);\n"
"  float facing = saturate(-dot(v, n));\n"
"  float much = 0.03 + 0.97 * pow(1 - facing, 5) * (1 - 0.35 * saturate(size));\n"
"  float3 mirror = lerp(fog_colour.rgb, mirrored(p, r, pixel.xy), shown);\n"
"  float glint = pow(saturate(dot(r, normalize(sun.xyz))), 260) * 1.6 + pow(saturate(dot(r, normalize(sun.xyz))), 24) * 0.05;\n"
"  mirror += light.rgb * glint * shown;\n"
"  colour = lerp(colour, mirror, much * deep);\n"
/* white where it laps against something */
"  float lap = saturate(1 - deep * 1.6) * saturate(deep * 14) * saturate(2 - near * 0.012);\n"
"  float broken = 0.5 + 0.5 * sin(at.x * 2.3 + sin(at.y * 1.7 + light.w * 0.8) * 1.6 + light.w * 1.1) * sin(at.y * 2.9 - light.w * 0.9);\n"
"  colour = lerp(colour, saturate((ambient.rgb + light.rgb * 0.83) * 0.9), lap * broken * 0.45 * shown);\n"
"  return float4(colour, 1);\n"
"}\n";

static void make_water(void)
{
    VkDescriptorSetLayoutBinding binding[4];
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkSamplerCreateInfo sampling = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkShaderModule vs, ps;
    int i;

    sampling.magFilter = sampling.minFilter = VK_FILTER_LINEAR;
    sampling.addressModeU = sampling.addressModeV = sampling.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    CHECK(vkCreateSampler(device, &sampling, NULL, &water.sampler));
    memset(binding, 0, sizeof binding);
    for (i = 0; i < 4; i++) {
        binding[i].binding = i == 0 ? SLOT_DRAW : i == 3 ? SLOT_SAMPLERS : SLOT_TEXTURES + i - 1;
        binding[i].descriptorType = i == 0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC
                                  : i == 3 ? VK_DESCRIPTOR_TYPE_SAMPLER : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        binding[i].descriptorCount = 1;
        binding[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    binding[3].pImmutableSamplers = &water.sampler;
    slots.bindingCount = 4;
    slots.pBindings = binding;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &water.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &water.slots;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &water.layout));
    vs = make_module(water_vertex, 0);
    ps = make_module(water_pixels, 1);
    if (!vs || !ps) {
        fprintf(stderr, "[WATER] its shader would not build: the water of this map is not to be seen\n");
        water.failed = 1;
        return;
    }
    water.over = over_pipeline(water.layout, vs, ps, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_ZERO);
}

/* The part of the view a sheet can be in; 0 when it is none. The whole view when the eye is in it or it comes behind the eye. */
static int water_reach(const float rows[16], const VkViewport *vp, const VkRect2D *inside, const WaterSheet *s, const double eye[3],
                       VkRect2D *out)
{
    float lo[2] = { 1e30f, 1e30f }, hi[2] = { -1e30f, -1e30f };
    int first[2], last[2], corner, k, ahead = 0;

    *out = *inside;
    for (corner = 0; corner < 4; corner++) {
        float a = corner & 1 ? s->half_a : -s->half_a, b = corner & 2 ? s->half_b : -s->half_b;
        float p[4] = { s->x + a * s->ax - b * s->az, s->y, s->z + a * s->az + b * s->ax, 1 }, clip[4] = { 0 }, at[2];

        for (k = 0; k < 16; k++)
            clip[k / 4] += rows[k] * p[k % 4];
        if (clip[3] < 0.05f)
            continue;
        ahead++;
        at[0] = vp->x + (clip[0] / clip[3] * 0.5f + 0.5f) * vp->width;
        at[1] = vp->y + (clip[1] / clip[3] * 0.5f + 0.5f) * vp->height;
        for (k = 0; k < 2; k++) {
            lo[k] = fminf(lo[k], at[k]);
            hi[k] = fmaxf(hi[k], at[k]);
        }
    }
    if (eye[1] < s->y) {                /* seen from below only in it: the shader asks where the eye is */
        float dx = (float)eye[0] - s->x, dz = (float)eye[2] - s->z;
        return fabsf(dx * s->ax + dz * s->az) <= s->half_a && fabsf(dz * s->ax - dx * s->az) <= s->half_b;
    }
    if (!ahead)
        return 0;
    if (ahead < 4)
        return 1;
    first[0] = inside->offset.x;
    first[1] = inside->offset.y;
    last[0] = first[0] + (int)inside->extent.width;
    last[1] = first[1] + (int)inside->extent.height;
    for (k = 0; k < 2; k++) {
        if (lo[k] > first[k]) first[k] = lo[k] - 2 > last[k] ? last[k] : (int)fmaxf(lo[k] - 2, (float)first[k]);
        if (hi[k] < last[k]) last[k] = hi[k] + 2 < first[k] ? first[k] : (int)fminf(hi[k] + 2, (float)last[k]);
        if (last[k] <= first[k])
            return 0;
    }
    out->offset.x = first[0];
    out->offset.y = first[1];
    out->extent.width = (uint32_t)(last[0] - first[0]);
    out->extent.height = (uint32_t)(last[1] - first[1]);
    return 1;
}

static double water_seconds(void)
{
    struct timespec now_is;

    if (water_clock >= 0)
        return water_clock;
    timespec_get(&now_is, TIME_UTC);
    return (double)(now_is.tv_sec % 3600) + now_is.tv_nsec / 1e9;
}

/* Over everything solid in this view of `t`. */
static void draw_water(Target *t, const SceneryCamera *camera, const VkViewport *vp, const VkRect2D *inside)
{
    WaterRoom room;
    VkRect2D part, all = { { 0, 0 }, { 0, 0 } };
    VkDescriptorSet set;
    VkImageCopy copy;
    double eye[3];
    uint32_t offset;
    int i, k, count = 0;

    if (!track_water.count || water.failed)
        return;
    GroundCamera_Eye(camera->rows, eye);
    memset(&room, 0, sizeof room);
    for (i = 0; i < track_water.count; i++) {
        const WaterSheet *s = &track_water.sheet[i];
        float *to = room.sheet[count];

        if (!water_reach(camera->rows, vp, inside, s, eye, &part))
            continue;
        to[0] = (float)(s->x - eye[0]);
        to[1] = (float)(s->y - eye[1]);
        to[2] = (float)(s->z - eye[2]);
        memcpy(to + 3, &s->ax, 8 * sizeof(float));      /* ax az half_a half_b red green blue murk */
        if (!count++) {
            all = part;
        } else {
            int right = all.offset.x + (int)all.extent.width, bottom = all.offset.y + (int)all.extent.height;
            int r = part.offset.x + (int)part.extent.width, b = part.offset.y + (int)part.extent.height;
            if (part.offset.x < all.offset.x) all.offset.x = part.offset.x;
            if (part.offset.y < all.offset.y) all.offset.y = part.offset.y;
            all.extent.width = (uint32_t)((r > right ? r : right) - all.offset.x);
            all.extent.height = (uint32_t)((b > bottom ? b : bottom) - all.offset.y);
        }
    }
    if (!count)
        return;
    if (!water.layout)
        make_water();
    if (water.failed || !(set = passing_set(water.slots)))
        return;
    for (i = 0; i < 4; i++) {
        double sum = camera->rows[i * 4 + 3];
        for (k = 0; k < 3; k++) {
            room.rows[i * 4 + k] = camera->rows[i * 4 + k];
            sum += camera->rows[i * 4 + k] * eye[k];
        }
        room.rows[i * 4 + 3] = (float)sum;
    }
    room.view[0] = vp->x;
    room.view[1] = vp->y;
    room.view[2] = vp->width;
    room.view[3] = vp->height;
    memcpy(room.fog, camera->fog, sizeof camera->fog);
    room.fog[3] = (float)t->height / t->width;
    memcpy(room.fog_colour, camera->fog_colour, sizeof camera->fog_colour);
    memcpy(room.ambient, camera->ambient, sizeof camera->ambient);
    memcpy(room.light, camera->sun, sizeof camera->sun);
    room.light[3] = (float)water_seconds();
    memcpy(room.sun, sun_way, sizeof sun_way);
    room.sun[3] = (float)count;
    for (k = 0; k < 3; k++)
        room.eye[k] = (float)eye[k];
    room.eye[3] = (float)t->width;
    room.inside[0] = (float)inside->offset.x;
    room.inside[1] = (float)inside->offset.y;
    room.inside[2] = room.inside[0] + inside->extent.width;
    room.inside[3] = room.inside[1] + inside->extent.height;
    offset = uniform_room(sizeof room);
    memcpy(now->uniforms.at + offset, &room, sizeof room);

    if (water.width != t->width || water.height != t->height) {
        if (water.width)
            discard_image(&water.below);
        end_pass();
        make_image(&water.below, t->width, t->height, 1, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        change_layout(water.below.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
        water.width = t->width;
        water.height = t->height;
    }
    end_pass();
    wait_for_earlier();
    memset(&copy, 0, sizeof copy);
    copy.srcSubresource.aspectMask = copy.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = copy.dstSubresource.layerCount = 1;
    copy.srcOffset.x = copy.dstOffset.x = inside->offset.x;     /* all of the view: it is mirrored from anywhere */
    copy.srcOffset.y = copy.dstOffset.y = inside->offset.y;
    copy.extent.width = inside->extent.width;
    copy.extent.height = inside->extent.height;
    copy.extent.depth = 1;
    vkCmdCopyImage(now->cb, t->color.image, VK_IMAGE_LAYOUT_GENERAL, water.below.image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    wait_for_earlier();

    {
        VkDescriptorBufferInfo constants = { now->uniforms.buffer, 0, sizeof room };
        VkDescriptorImageInfo image = { VK_NULL_HANDLE, water.below.view, VK_IMAGE_LAYOUT_GENERAL };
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
    vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, water.layout, 0, 1, &set, 1, &offset);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, water.over);
    vkCmdDraw(now->cb, 3, 1, 0, 0);
    end_over(t);
}
