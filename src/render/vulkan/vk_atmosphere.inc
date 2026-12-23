/* The optional atmosphere pass (docs\vulkan.md, "Atmosphere"), drawn by
 * vk_renderer.c, which includes this. Off unless QPR2_ATMOSPHERE is 1 (subtle)
 * or 2 (rich); then nothing here runs and every frame is the game's own.
 *
 * It is a picture-space effect on the finished frame, so it cannot touch the
 * game's logic, and it leaves the game's own picture alone: the result goes to
 * a copy that the window and the screenshot show, while the game's effects keep
 * sampling the untouched original.
 *
 * What it knows of a view: its camera (the matrix the game draws the ground
 * with: depth in the depth buffer is a + b / w, with w the distance along the
 * view), the fog the game set for the ground, and the depth buffer. From these
 * it rebuilds each pixel's distance and direction, and then
 *   1. adds a soft haze that starts well before the game's fog and thins
 *      upwards, in the game's fog colour, warmed toward the sun;
 *   2. at level 2, lets bright sky be seen through gaps as light shafts.
 * The sun is found, per view, from the sky itself: a small pass looks over the
 * view's sky pixels (those the depth buffer never took) for where it is
 * brightest. No bright sky in view, no sun and no shafts.
 *
 * Water is not treated: nothing in a recorded draw tells water from other see-
 * through surfaces yet. */

#define ATMO_VIEWS 4

typedef struct {
    uint32_t area[4];                   /* in the game's 640x480 */
    float rows[4][4];                   /* camera: clip x, y, z, w */
    float a, b;                         /* depth = a + b / w */
    int fog;
    int approx;                         /* no direction known */
    float fog_start, fog_end, colour[3];
    int lit;                            /* the track's own light is on it */
} AtmoView;

/* A custom track's light: what its scene is multiplied by (light_scene); its sky besides; and what the game draws with
 * light of its own painted on, trees above all, against the track it is made from (shade_of). */
static float track_light[3] = { 1.0f, 1.0f, 1.0f }, sky_light[3] = { 1.0f, 1.0f, 1.0f }, paint_light[3] = { 1.0f, 1.0f, 1.0f };

/* What the colour of a draw that the game does not light is multiplied by, or NULL. Its shader has it in c101.
 *  - The sky dome, centred on the camera and scaled up. It is tinted as it is drawn: once the scene is done, what
 *    has no depth behind it need not be sky. Leaves are drawn see-through and write none, and
 *    those before the sky went dark with it, to a sharp line at the skyline.
 *  - Trees, plants and the like: their light is painted on their corners for the track they were made for, and
 *    drawn twice as bright (c101 is 1.99). At night they stood there as by day. */
static const float *shade_of(const CaptureDraw *d, int world, int lit, const float (*constants)[4])
{
    const float *w = constants[99], *shade = NULL;

    if (!world || lit || d->target.width != 640 || d->target.height != 480 || !d->depth_test)
        return NULL;
    if (!d->depth_write && w[0] * w[0] + w[1] * w[1] + w[2] * w[2] > 100.0f)
        shade = sky_light;
    else if (constants[101][0] > 1.5f)
        shade = paint_light;
    return shade && (shade[0] != 1.0f || shade[1] != 1.0f || shade[2] != 1.0f) ? shade : NULL;
}

static struct {
    int shown_log, logged, found;
    /* The view whose sky was drawn last, until its camera is known: where it is, whether it has its light already, the
     * first camera that may be its own, and its fog. */
    Target *sky_target;
    uint32_t sky_area[4];
    int sky_lit, may, fogged;
    float may_rows[16], fog_from, fog_to, fog_colour[3];
    int level;                          /* 0 off, 1 subtle, 2 rich; -1 not read yet */
    int bloom, grade, fxaa, sharp, sky_look, active;    /* the other options; any of them on */
    int log, failed;
    AtmoView views[ATMO_VIEWS];
    int count, sky, open;               /* views seen this frame; sky seen; fog wanted */
    Target *target;
    VkRenderPass pass;
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;
    VkDescriptorSet set[IN_FLIGHT];
    VkSampler sampler;
    Image out[IN_FLIGHT], scene[IN_FLIGHT], sun;
    VkFramebuffer out_fb[IN_FLIGHT], sun_fb;
    uint32_t out_width, out_height;
    int snapped;                        /* how many views' scenes were copied before their display was drawn */
    VkPipelineLayout light_layout;
    VkPipeline light;
    int light_failed;
    const Target *shown;                /* whose picture the latest frame's copy is */
    int shown_slot;
} atmo = { .level = -1 };

static const char atmo_vertex[] =
"float4 main(uint id : SV_VertexID) : SV_Position {\n"
"  float2 p = float2((id << 1) & 2, id & 2);\n"
"  return float4(p * 2 - 1, 0, 1);\n"
"}\n";

/* Push constants, as float4s:
 *  0: mode (0 sun position, 1 sun strength, 2 sky colour, 3 picture), a, b, shaft strength
 *  1: the view in pixels: x, y, width, height
 *  2: fog colour, haze strength        3: fog start, fog end, picture width, height
 *  4, 5, 6: camera rows 0, 1, 3        7: view number, level */
static const char atmo_pixels[] =
"Texture2D<float4> colour : register(t0);\n"
"Texture2D<float> depth : register(t1);\n"
"Texture2D<float4> sun : register(t2);\n"
"Texture2D<float4> shown : register(t3);\n"
"SamplerState linear_clamp : register(s0);\n"
"[[vk::push_constant]] cbuffer P { float4 p0; float4 rect; float4 fogc; float4 fogr;\n"
"                                   float4 r0; float4 r1; float4 r3; float4 p7; };\n"
"float luma(float3 c) { return dot(c, float3(0.299, 0.587, 0.114)); }\n"
"bool is_sky(float2 q) { return depth.Load(int3(q, 0)) > 0.99999; }\n"
"/* the sky's glow at q: how far over a bright sky it is */\n"
"float glow(float2 q) {\n"
"  float2 lo = rect.xy, hi = rect.xy + rect.zw;\n"
"  if (q.x < lo.x || q.y < lo.y || q.x >= hi.x || q.y >= hi.y || !is_sky(q)) return 0;\n"
"  float l = luma(colour.Load(int3(q, 0)).rgb);\n"
"  float g = saturate((l - 0.55) / 0.45);\n"
"  return g * g;\n"
"}\n"
"float3 ray(float2 px) {            /* world direction through a pixel, w = 1 along the view */\n"
"  float2 n = (px - rect.xy) / rect.zw * 2 - 1;  n.y = -n.y;\n"
"  float3 d = cross(r0.xyz - n.x * r3.xyz, r1.xyz - n.y * r3.xyz);\n"
"  float s = dot(d, r3.xyz);\n"
"  return abs(s) > 1e-9 ? d / s : float3(0, 0, 1);\n"
"}\n"
"float4 main(float4 pos : SV_Position) : SV_Target {\n"
"  int mode = (int)p0.x;\n"
"  if (mode < 3) {\n"
"    float sw = 0, sx = 0, sy = 0, kw = 0, sk = 0;\n"
"    float3 kc = 0;\n"
"    for (int j = 0; j < 12; j++) for (int i = 0; i < 16; i++) {\n"
"      float2 f = float2((i + 0.5) / 16, (j + 0.5) / 12);\n"
"      float2 q = rect.xy + f * rect.zw;\n"
"      float g = glow(q);\n"
"      sw += g; sx += g * f.x; sy += g * f.y;\n"
"      if (is_sky(q)) { float k = 0.3 + f.y; kc += colour.Load(int3(q, 0)).rgb * k; kw += k; sk += 1; }\n"
"    }\n"
"    if (mode == 2) return float4(kw > 0 ? kc / kw : 0.5, sk / 192.0);\n"
"    if (mode == 1) return float4(saturate(sw / 192.0 * 6.0), 0, 0, 1);\n"
"    float u = sw > 0 ? sx / sw : 0.5, v = sw > 0 ? sy / sw : 0.5;\n"
"    float uh = floor(u * 65535 + 0.5), vh = floor(v * 65535 + 0.5);\n"
"    return float4(floor(uh / 256), fmod(uh, 256), floor(vh / 256), fmod(vh, 256)) / 255.0;\n"
"  }\n"
"  float2 px = pos.xy;\n"
"  float2 size = fogr.zw;\n"
"  float3 c = colour.SampleLevel(linear_clamp, px / size, 0).rgb;\n"
"  if (r0.w > 0) {                                /* edges: soften where brightness jumps */\n"
"    float2 t = 1.0 / size;\n"
"    float3 cn = colour.SampleLevel(linear_clamp, (px + float2(0, -1)) / size, 0).rgb;\n"
"    float3 cs = colour.SampleLevel(linear_clamp, (px + float2(0, 1)) / size, 0).rgb;\n"
"    float3 ce = colour.SampleLevel(linear_clamp, (px + float2(1, 0)) / size, 0).rgb;\n"
"    float3 cw = colour.SampleLevel(linear_clamp, (px + float2(-1, 0)) / size, 0).rgb;\n"
"    float lc = luma(c), l1 = luma(cn), l2 = luma(cs), l3 = luma(ce), l4 = luma(cw);\n"
"    float lo = min(lc, min(min(l1, l2), min(l3, l4))), hi = max(lc, max(max(l1, l2), max(l3, l4)));\n"
"    float edge = saturate((hi - lo - max(0.08, hi * 0.2)) * 5.0);\n"
"    c = lerp(c, (c * 2 + cn + cs + ce + cw) / 6.0, edge * 0.85);\n"
"  }\n"
"  if (r1.w > 0) {                                /* sharpen: add back the detail a soft picture lacks */\n"
"    float3 sn = colour.SampleLevel(linear_clamp, (px + float2(0, -1)) / size, 0).rgb;\n"
"    float3 ss = colour.SampleLevel(linear_clamp, (px + float2(0, 1)) / size, 0).rgb;\n"
"    float3 se = colour.SampleLevel(linear_clamp, (px + float2(1, 0)) / size, 0).rgb;\n"
"    float3 sw = colour.SampleLevel(linear_clamp, (px + float2(-1, 0)) / size, 0).rgb;\n"
"    float3 detail = c - (sn + ss + se + sw) * 0.25;\n"
"    c += clamp(detail, -0.12, 0.12) * (r1.w > 1 ? 1.1 : 0.55);\n"
"  }\n"
"  float d = depth.Load(int3(px, 0));\n"
"  bool sky = d > 0.99999;\n"
"  if (r3.w > 0 && sky && c.b > c.r * 0.85 && c.b - c.r < 0.45 && luma(c) > 0.45) {     /* the sky: cloud contrast, colour, deeper blue upward */\n"
"    float g = r3.w > 1 ? 1.0 : 0.5, k = size.x / 640.0;\n"
"    float3 blur = 0;\n"
"    /* Wide rings only: the sky's own fine dither is left alone (a narrow ring made it grainy). */\n"
"    for (int j = 0; j < 2; j++) for (int i = 0; i < 8; i++) {\n"
"      float a = i * 0.7854 + j * 0.39;\n"
"      float2 tq = px + float2(cos(a), sin(a)) * (j ? 26.0 : 13.0) * k;\n"
"      blur += is_sky(tq) ? colour.SampleLevel(linear_clamp, tq / size, 0).rgb : c;   /* no halo at the skyline */\n"
"    }\n"
"    c += clamp(c - blur / 16.0, -0.07, 0.07) * 0.8 * g;\n"
"    float l = luma(c);\n"
"    c = lerp(float3(l, l, l), c, 1 + 0.3 * g);\n"
"    float up = saturate(1.0 - (px.y - rect.y) / (rect.w * 0.5));\n"
"    c = lerp(c, c * float3(0.82, 0.9, 1.05), up * 0.35 * g);\n"
"  }\n"
"  int view = (int)p7.x;\n"
"  float4 sa = sun.Load(int3(view * 3, 0, 0)) * 255, sb = sun.Load(int3(view * 3 + 1, 0, 0));\n"
"  float4 sc = sun.Load(int3(view * 3 + 2, 0, 0));\n"
"  float strength = sb.x;\n"
"  float2 sun_at = float2(sa.x * 256 + sa.y, sa.z * 256 + sa.w) / 65535.0;\n"
"  float2 sun_px = rect.xy + sun_at * rect.zw;\n"
"  float3 dir = ray(px);\n"
"  float3 sun_dir = normalize(ray(sun_px));\n"
"  float3 unit = normalize(dir);\n"
"  float toward = strength > 0 ? pow(saturate(dot(unit, sun_dir)), 5.0) * strength : 0;\n"
"  float elev = unit.y;                           /* the game's world is y up */\n"
"  /* the haze takes the sky's colour when enough sky is in view, else a pale blue */\n"
"  float3 fog = lerp(fogc.rgb, sc.rgb, saturate(sc.a * 12.0));\n"
"  float reach = max(fogr.y, 40.0);\n"
"  float w = p0.z / max(d - p0.y, 1e-7);          /* distance along the view */\n"
"  float dist = sky ? 1e6 : w * length(dir);\n"
"  float haze = fogc.a;\n"
"  float s = saturate((dist - 0.2 * reach) / (1.3 * reach));\n"
"  float amount = s * s * (3 - 2 * s) * saturate(1.0 - 1.6 * max(elev, 0));\n"
"  /* over the sky: only a glow at the horizon */\n"
"  if (sky) amount = exp(-abs(elev) * 7.0) * 0.5;\n"
"  float3 sun_tint = float3(1.0, 0.82, 0.55);\n"
"  float3 scatter = fog + sun_tint * toward * 0.55;\n"
"  c = lerp(c, scatter, saturate(amount * haze));\n"
"  if (p0.w > 0 && strength > 0) {\n"
"    float2 stride = (sun_px - px) / 24.0 * 0.85;\n"
"    float2 q = px; float acc = 0, wt = 1;\n"
"    for (int i = 0; i < 24; i++) { q += stride; acc += glow(q) * wt; wt *= 0.955; }\n"
"    float close = saturate(1.0 - length(sun_px - px) / (rect.z * 0.9));\n"
"    c += min(sun_tint * (acc / 24.0) * p0.w * strength * (0.35 + 0.65 * close) * 0.8, 0.25);\n"
"  }\n"
"  if (p7.z > 0) {                                /* bloom: bright parts glow */\n"
"    float k = size.x / 640.0, wsum = 0;\n"
"    float3 glow_sum = 0;\n"
"    for (int i = 0; i < 20; i++) {\n"
"      float a = i * 2.39996, r = (2.0 + 11.0 * sqrt((i + 0.5) / 20.0)) * k;\n"
"      float2 tq = px + float2(cos(a), sin(a)) * r;\n"
"      float3 tap = colour.SampleLevel(linear_clamp, tq / size, 0).rgb;\n"
"      float b = is_sky(tq) ? 0 : saturate((luma(tap) - 0.80) * 2.5);   /* the sky does not glow */\n"
"      glow_sum += tap * b; wsum += 1;\n"
"    }\n"
"    c += min(glow_sum / wsum * (p7.z > 1 ? 0.45 : 0.25), 0.2);      /* never blows out */\n"
"  }\n"
"  if (p7.w > 0) {                                /* grade: contrast, colour, vignette */\n"
"    float g = p7.w > 1 ? 1.0 : 0.5;\n"
"    c = lerp(c, c * c * (3 - 2 * c), 0.35 * g);\n"
"    float l = luma(c);\n"
"    c = lerp(float3(l, l, l), c, 1 + 0.14 * g);\n"
"    float2 off = (px - (rect.xy + rect.zw * 0.5)) / (rect.zw * 0.5);\n"
"    c *= 1.0 - 0.22 * g * saturate(dot(off, off) - 0.35);\n"
"  }\n"
"  /* what the game drew over the scene (the display) is added back as it was */\n"
"  float3 drawn = shown.Load(int3(px, 0)).rgb;\n"
"  float3 over = drawn - colour.Load(int3(px, 0)).rgb;\n"
/* where the display was drawn, keep it as the game drew it: the grade is for the scene, not the menus */
"  float hud = smoothstep(0.3, 0.7, max(abs(over.r), max(abs(over.g), abs(over.b))));\n"      /* lettering and dials keep their colour; soft panels blend with the lit scene */
"  return float4(lerp(saturate(saturate(c) + over), drawn, hud), 1);\n"
"}\n";

/* The light on what a view shows: half of what the pixel is multiplied by, as the blend doubles it. */
static const char light_pixels[] =
"[[vk::push_constant]] cbuffer P { float4 scene; };\n"
"float4 main(float4 pos : SV_Position) : SV_Target { return float4(scene.rgb * 0.5, 1); }\n";

static int track_lit(void)
{
    int i;

    for (i = 0; i < 3; i++)
        if (track_light[i] != 1.0f)
            return 1;
    return 0;
}

static int atmo_on(void)
{
    return atmo.active || track_lit();
}

static int atmo_option(const char *name, int most)
{
    const char *want = getenv(name);
    int n = want ? atoi(want) : 0;

    return n < 0 ? 0 : n > most ? most : n;
}

static void atmo_level(void)
{
    const char *want;

    if (atmo.level >= 0)
        return;
    want = getenv("QPR2_ATMOSPHERE");
    atmo.level = want ? atoi(want) : 0;
    if (atmo.level < 0 || atmo.level > 2)
        atmo.level = 0;
    atmo.bloom = atmo_option("QPR2_BLOOM", 2);
    atmo.grade = atmo_option("QPR2_GRADE", 2);
    atmo.fxaa = atmo_option("QPR2_FXAA", 1);
    atmo.sharp = atmo_option("QPR2_SHARPEN", 2);
    atmo.sky_look = atmo_option("QPR2_SKY", 2);
    atmo.active = atmo.level || atmo.sky_look || atmo.sharp || atmo.bloom || atmo.grade || atmo.fxaa;
    atmo.log = getenv("QPR2_ATMOSPHERE_LOG") != NULL;
}

/* From the in-game options screen: one of the look options, now. what: atmosphere, bloom, grade, fxaa, sharpen, sky. */
void VkRenderer_SetLook(const char *what, int value)
{
    atmo_level();
    if (!strcmp(what, "atmosphere"))
        atmo.level = value < 0 ? 0 : value > 2 ? 2 : value;
    else if (!strcmp(what, "bloom"))
        atmo.bloom = value < 0 ? 0 : value > 2 ? 2 : value;
    else if (!strcmp(what, "grade"))
        atmo.grade = value < 0 ? 0 : value > 2 ? 2 : value;
    else if (!strcmp(what, "fxaa"))
        atmo.fxaa = value < 0 ? 0 : value > 1 ? 1 : value;
    else if (!strcmp(what, "sharpen"))
        atmo.sharp = value < 0 ? 0 : value > 2 ? 2 : value;
    else if (!strcmp(what, "sky"))
        atmo.sky_look = value < 0 ? 0 : value > 2 ? 2 : value;
    atmo.active = atmo.level || atmo.sky_look || atmo.sharp || atmo.bloom || atmo.grade || atmo.fxaa;
}

/* A new frame's recording begins. */
static void atmo_begin(void)
{
    atmo_level();
    atmo.fogged = atmo.may = atmo.sky_lit = 0;
    atmo.count = atmo.sky = atmo.open = atmo.shown_log = atmo.snapped = 0;
    atmo.target = NULL;
}

static void atmo_fog(AtmoView *v)
{
    if (v->fog || !atmo.fogged)
        return;
    v->fog = 1;
    v->fog_start = atmo.fog_from;
    v->fog_end = atmo.fog_to;
    memcpy(v->colour, atmo.fog_colour, sizeof v->colour);
}

/* Fills a view from a camera matrix (a draw's c96..c99): depth is a + b / w. */
static AtmoView *atmo_open(const uint32_t area[4], Target *target, const float (*rows)[4], int exact)
{
    const float *w = rows[3], *z = rows[2];
    int k = 0, i;
    AtmoView *v = &atmo.views[atmo.count];

    memset(v, 0, sizeof *v);
    for (i = 1; i < 3; i++)
        if (fabsf(w[i]) > fabsf(w[k]))
            k = i;
    v->a = fabsf(w[k]) > 1e-6f ? z[k] / w[k] : 0;
    v->b = z[3] - v->a * w[3];
    if (atmo.log && atmo.logged < 50)
        fprintf(stderr, "[ATMO] camera a %.6f b %.4f exact %d\n", v->a, v->b, exact);
    if (v->b >= 0 || v->a < 0.5f || v->a > 1.5f)    /* not a perspective view's */
        return NULL;
    if (exact)
        memcpy(v->rows, rows, sizeof v->rows);
    v->approx = !exact;                 /* rows 0: no direction, so no sun or elevation */
    memcpy(v->area, area, sizeof v->area);
    if (exact) {
        v->lit = atmo.sky_lit;
        atmo_fog(v);
    }
    atmo.target = target;
    atmo.count++;
    atmo.open = 1;
    return v;
}

static void make_light(void)
{
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPushConstantRange push = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 16 };
    VkShaderModule vs = make_module(atmo_vertex, 0), ps = make_module(light_pixels, 1);

    if (!vs || !ps) {
        fprintf(stderr, "[ATMO] the light's shader would not build: maps keep the game's light alone\n");
        atmo.light_failed = 1;
        return;
    }
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &atmo.light_layout));
    /* twice what is there times ours, so that it can brighten too */
    atmo.light = over_pipeline(atmo.light_layout, vs, ps, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_SRC_COLOR);
}

/* Puts the track's light on the view that is open, once, when its scene is done and nothing
 * of the display is drawn yet: that goes over it in its own colours, see-through parts and
 * all. Only a view with the game's sky: the menus' models, the loading and result screens
 * have none, and it used to be put on the whole finished picture, them included. */
static void light_area(Target *t, const uint32_t area[4])
{
    VkViewport vp = { 0 };
    VkRect2D inside;
    float push[4] = { 0 }, x, y;

    if (!t || !track_lit() || atmo.light_failed)
        return;
    if (!atmo.light)
        make_light();
    if (atmo.light_failed)
        return;
    x = (float)t->width / 640;
    y = (float)t->height / 480;
    vp.width = (float)t->width;
    vp.height = (float)t->height;
    vp.maxDepth = 1;
    inside.offset.x = (int32_t)(area[0] * x + 0.5f);
    inside.offset.y = (int32_t)(area[1] * y + 0.5f);
    inside.extent.width = (uint32_t)((area[0] + area[2]) * x + 0.5f) - (uint32_t)inside.offset.x;
    inside.extent.height = (uint32_t)((area[1] + area[3]) * y + 0.5f) - (uint32_t)inside.offset.y;
    memcpy(push, track_light, sizeof track_light);
    begin_over(t, &vp, &inside);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, atmo.light);
    vkCmdPushConstants(now->cb, atmo.light_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, push);
    vkCmdDraw(now->cb, 3, 1, 0, 0);
    end_over(t);
    memset(&bound, 0, sizeof bound);    /* the game's draws bind theirs again */
}

/* The view whose sky was drawn, once its camera is known: the one its ground is drawn with (scenery.c), which knows a camera from
 * the matrix of a quad or a rider. Those are drawn at their own size too, and with nothing else in sight, high in the air
 * on a large map, they were the first after the sky: the haze was then worked out from how the quad
 * lay, and the ground went pale. `last`: nothing more will show it. */
static int known_view(int last)
{
    int k;

    if (!atmo.sky || atmo.open || atmo.count >= ATMO_VIEWS || !extra.camera.known || extra.target != atmo.sky_target)
        return 0;
    if (last && !atmo.fogged && extra.camera.fog[0] < 0) {
        atmo.fogged = 1;
        atmo.fog_from = (1 - extra.camera.fog[1]) / extra.camera.fog[0];
        atmo.fog_to = -extra.camera.fog[1] / extra.camera.fog[0];
        for (k = 0; k < 3; k++)
            atmo.fog_colour[k] = extra.camera.fog_colour[k];
    }
    if (!atmo_open(atmo.sky_area, atmo.sky_target, (const float (*)[4])extra.camera.rows, 1))
        return 0;
    atmo.sky = 0;
    return 1;
}

/* The scene of the view is all drawn: if no draw showed its camera, just put back on the track or high up, it is the one our
 * ground was drawn with, or else the first that may have been. Without one the picture went without the track's light and
 * all the effects, by day for a moment at night. */
static void atmo_last_chance(void)
{
    int found;

    if (!atmo.sky || atmo.open)
        return;
    found = known_view(1);
    if (!found && atmo.may && atmo.count < ATMO_VIEWS
        && atmo_open(atmo.sky_area, atmo.sky_target, (const float (*)[4])atmo.may_rows, 1)) {
        atmo.sky = 0;
        found = 2;
    }
    if (atmo.log && atmo.found++ < 200)
        fprintf(stderr, "[ATMO] no draw showed the camera: %s (%d)\n",
                found == 1 ? "that of our ground" : found ? "the first that may be it" : "none, the light alone", atmo.found);
}

static void light_scene(void)
{
    atmo_last_chance();
    if (atmo.open && atmo.count) {
        AtmoView *v = &atmo.views[atmo.count - 1];
        if (!v->lit && !v->approx) {
            v->lit = 1;
            light_area(atmo.target, v->area);
        }
    } else if (atmo.sky && !atmo.sky_lit) {
        atmo.sky_lit = 1;
        light_area(atmo.sky_target, atmo.sky_area);
    }
}

/* The screen is cleared: a new view begins. */
static void atmo_clear(void)
{
    light_scene();
    atmo.sky = atmo.open = atmo.fogged = 0;
}

static void atmo_images(uint32_t width, uint32_t height);
static void atmo_make(void);

/* Copies the screen target as it is now: all of it, then of further views (split screen)
 * their own part, as the first's display is on the rest by then. Ends the game's render pass; the next draw
 * begins it again. */
static void atmo_snapshot(Target *r)
{
    VkImageCopy copy;

    if (!atmo.pipeline)                 /* the images are drawn into with its render pass */
        atmo_make();
    if (atmo.failed)
        return;
    end_pass();                         /* first: the images' layouts cannot be set inside it */
    atmo_images(r->width, r->height);
    wait_for_earlier();
    memset(&copy, 0, sizeof copy);
    copy.srcSubresource.aspectMask = copy.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = copy.dstSubresource.layerCount = 1;
    copy.extent.width = r->width;
    copy.extent.height = r->height;
    copy.extent.depth = 1;
    if (atmo.snapped) {
        const uint32_t *area = atmo.views[atmo.count - 1].area;
        copy.srcOffset.x = copy.dstOffset.x = (int32_t)(area[0] * r->width / 640);
        copy.srcOffset.y = copy.dstOffset.y = (int32_t)(area[1] * r->height / 480);
        copy.extent.width = area[2] * r->width / 640;
        copy.extent.height = area[3] * r->height / 480;
    }
    vkCmdCopyImage(now->cb, r->color.image, VK_IMAGE_LAYOUT_GENERAL, atmo.scene[frame_slot].image,
                   VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    wait_for_earlier();
    atmo.snapped = atmo.count;
}

/* Before each of the game's draws to the screen (as scenery_before does): finds
 * each view's camera. Normally that is the first ground draw after the sky. A
 * view with no sky (a cave, say) gets the first unit-matrix depth-writing draw
 * instead, which gives the distance of every pixel but not its direction. */
static void atmo_note(const CaptureDraw *d, Target *target, const float (*constants)[4], int world)
{
    const float *w = constants[99];
    float length = w[0] * w[0] + w[1] * w[1] + w[2] * w[2];

    /* The first draw of a view's on-screen display (it ignores depth and blends, or is
     * placed without perspective): the scene is finished. The track's light goes on it. It is
     * copied now so the effects are made from the scene alone and the display, drawn after,
     * is added back unchanged. */
    if (atmo_on() && d->target.width == 640 && d->target.height == 480
        && ((d->blend && !d->depth_write && (!d->depth_test || (d->depth_func == 0x207 && length <= 100.0f)))
            || (world && length < 1e-6f && w[3] != 0))
        && (atmo.open ? atmo.count && target == atmo.target : atmo.sky && target == atmo.sky_target)) {
        light_scene();
        if (atmo.open && atmo.active && !atmo.failed && atmo.snapped < atmo.count)
            atmo_snapshot(target);
    }
    if (atmo.log && atmo_on() && atmo.logged < 50 && d->target.width == 640 && d->target.height == 480) {
        atmo.logged++;
        fprintf(stderr, "[ATMO] draw %d world %d test %u write %u blend %u wlen %.2f open %d count %d\n",
                atmo.logged, world, (unsigned)d->depth_test, (unsigned)d->depth_write,
                (unsigned)d->blend, length, atmo.open, atmo.count);
    }
    if (!atmo_on() || !world || d->target.width != 640 || d->target.height != 480
        || !d->depth_test)
        return;
    if (!d->depth_write && !d->blend && length > 100.0f) {
        light_scene();                  /* the view before, if it had no display and no clear came between */
        if (atmo.open && atmo.count && atmo.views[atmo.count - 1].approx)
            atmo.count--;               /* it had a sky after all: the ground has the camera */
        atmo.sky = 1;                   /* the sky: the next camera is a new view's */
        atmo.open = atmo.sky_lit = atmo.may = atmo.fogged = 0;
        atmo.sky_target = target;
        Draw_Area(&d->target, d->viewport, atmo.sky_area);
        return;
    }
    if (d->fog_enable && d->fog_mode == 3 && !atmo.fogged && length <= 100.0f) {   /* only a linear fog in the state is usable */
        uint32_t colour = d->fog_color;

        memcpy(&atmo.fog_from, &d->fog_start, 4);
        memcpy(&atmo.fog_to, &d->fog_end, 4);
        atmo.fogged = 1;
        atmo.fog_colour[0] = ((colour >> 16) & 255) / 255.0f;
        atmo.fog_colour[1] = ((colour >> 8) & 255) / 255.0f;
        atmo.fog_colour[2] = (colour & 255) / 255.0f;
    }
    if (!atmo.open && atmo.count < ATMO_VIEWS && fabsf(length - 1.0f) < 0.02f) {
        uint32_t area[4];

        Draw_Area(&d->target, d->viewport, area);
        if (atmo.sky) {
            if (!known_view(0) && !atmo.may) {
                atmo.may = 1;
                memcpy(atmo.may_rows, constants + 96, sizeof atmo.may_rows);
            }
        } else if (d->depth_write && d->viewport[2] >= 300 && d->viewport[3] >= 220)
            atmo_open(area, target, constants + 96, 0);
    }
    if (atmo.open && atmo.count)
        atmo_fog(&atmo.views[atmo.count - 1]);
}

static void atmo_make(void)
{
    VkAttachmentDescription attachment;
    VkAttachmentReference colour = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkSubpassDescription subpass;
    VkRenderPassCreateInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkDescriptorSetLayoutBinding slots[5];
    VkDescriptorSetLayoutCreateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPushConstantRange push = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128 };
    VkDescriptorPoolSize sizes[2] = { { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 4 * IN_FLIGHT },
                                      { VK_DESCRIPTOR_TYPE_SAMPLER, IN_FLIGHT } };
    VkDescriptorPoolCreateInfo pool = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo sets_of = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorSetLayout same[IN_FLIGHT];
    VkSamplerCreateInfo sampler = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkGraphicsPipelineCreateInfo info = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkPipelineShaderStageCreateInfo stages[2];
    VkPipelineVertexInputStateCreateInfo input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo assembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkPipelineViewportStateCreateInfo viewport = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo samples = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState blend_one;
    VkPipelineColorBlendStateCreateInfo blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkDynamicState moving[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
    VkPipelineDynamicStateCreateInfo dynamic = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    int i;

    memset(&attachment, 0, sizeof attachment);
    attachment.format = VK_FORMAT_R8G8B8A8_UNORM;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    attachment.initialLayout = attachment.finalLayout = VK_IMAGE_LAYOUT_GENERAL;
    memset(&subpass, 0, sizeof subpass);
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colour;
    pass.attachmentCount = 1;
    pass.pAttachments = &attachment;
    pass.subpassCount = 1;
    pass.pSubpasses = &subpass;
    CHECK(vkCreateRenderPass(device, &pass, NULL, &atmo.pass));

    memset(slots, 0, sizeof slots);
    for (i = 0; i < 4; i++) {           /* the shader's t0 to t3 */
        slots[i].binding = SLOT_TEXTURES + i;
        slots[i].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        slots[i].descriptorCount = 1;
        slots[i].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    slots[4].binding = SLOT_SAMPLERS;
    slots[4].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    slots[4].descriptorCount = 1;
    slots[4].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    set.bindingCount = 5;
    set.pBindings = slots;
    CHECK(vkCreateDescriptorSetLayout(device, &set, NULL, &atmo.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &atmo.slots;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &push;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &atmo.layout));
    pool.maxSets = IN_FLIGHT;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = sizes;
    CHECK(vkCreateDescriptorPool(device, &pool, NULL, &atmo.pool));
    for (i = 0; i < IN_FLIGHT; i++)
        same[i] = atmo.slots;
    sets_of.descriptorPool = atmo.pool;
    sets_of.descriptorSetCount = IN_FLIGHT;
    sets_of.pSetLayouts = same;
    CHECK(vkAllocateDescriptorSets(device, &sets_of, atmo.set));
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    CHECK(vkCreateSampler(device, &sampler, NULL, &atmo.sampler));

    memset(stages, 0, sizeof stages);
    for (i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = make_module(i ? atmo_pixels : atmo_vertex, i);
        stages[i].pName = "main";
        if (!stages[i].module) {
            atmo.failed = 1;
            return;
        }
    }
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    viewport.viewportCount = viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    memset(&blend_one, 0, sizeof blend_one);
    blend_one.colorWriteMask = 0xF;
    blend.attachmentCount = 1;
    blend.pAttachments = &blend_one;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = moving;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &samples;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = atmo.layout;
    info.renderPass = atmo.pass;
    CHECK(vkCreateGraphicsPipelines(device, pipeline_cache, 1, &info, NULL, &atmo.pipeline));
}

static VkFramebuffer atmo_framebuffer(const Image *image, uint32_t width, uint32_t height)
{
    VkFramebufferCreateInfo info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkFramebuffer made;

    info.renderPass = atmo.pass;
    info.attachmentCount = 1;
    info.pAttachments = &image->view;
    info.width = width;
    info.height = height;
    info.layers = 1;
    CHECK(vkCreateFramebuffer(device, &info, NULL, &made));
    return made;
}

/* Our images, for a picture of this size. */
static void atmo_images(uint32_t width, uint32_t height)
{
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
                                  | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    int i;

    if (atmo.out_width == width && atmo.out_height == height)
        return;
    if (atmo.out_width) {               /* the card may still be reading them */
        CHECK(vkDeviceWaitIdle(device));
        for (i = 0; i < IN_FLIGHT; i++) {
            vkDestroyFramebuffer(device, atmo.out_fb[i], NULL);
            free_image(&atmo.out[i]);
            free_image(&atmo.scene[i]);
        }
        vkDestroyFramebuffer(device, atmo.sun_fb, NULL);
        free_image(&atmo.sun);
    }
    for (i = 0; i < IN_FLIGHT; i++) {
        make_image(&atmo.out[i], width, height, 1, VK_FORMAT_R8G8B8A8_UNORM, usage,
                   VK_IMAGE_ASPECT_COLOR_BIT);
        change_layout(atmo.out[i].image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                      VK_IMAGE_LAYOUT_GENERAL);
        atmo.out_fb[i] = atmo_framebuffer(&atmo.out[i], width, height);
        make_image(&atmo.scene[i], width, height, 1, VK_FORMAT_R8G8B8A8_UNORM, usage,
                   VK_IMAGE_ASPECT_COLOR_BIT);
        change_layout(atmo.scene[i].image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                      VK_IMAGE_LAYOUT_GENERAL);
    }
    make_image(&atmo.sun, 3 * ATMO_VIEWS, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, usage, VK_IMAGE_ASPECT_COLOR_BIT);
    change_layout(atmo.sun.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                  VK_IMAGE_LAYOUT_GENERAL);
    atmo.sun_fb = atmo_framebuffer(&atmo.sun, 3 * ATMO_VIEWS, 1);
    atmo.out_width = width;
    atmo.out_height = height;
}

static void atmo_box(float x, float y, float w, float h, float *vp, VkRect2D *inside)
{
    vp[0] = x; vp[1] = y; vp[2] = w; vp[3] = h;
    inside->offset.x = (int32_t)x;
    inside->offset.y = (int32_t)y;
    inside->extent.width = (uint32_t)w;
    inside->extent.height = (uint32_t)h;
}

static void atmo_draw(float whole_w, float whole_h, float x, float y, float w, float h,
                      const float push[8][4])
{
    VkViewport vp;
    VkRect2D inside;
    float box[4];

    atmo_box(x, y, w, h, box, &inside);
    vp.x = 0; vp.y = 0; vp.width = whole_w; vp.height = whole_h;
    vp.minDepth = 0; vp.maxDepth = 1;
    if (whole_w < 0) {                  /* the sun's pixels: a viewport of their own */
        vp.x = x; vp.y = y; vp.width = w; vp.height = h;
    }
    vkCmdSetViewport(now->cb, 0, 1, &vp);
    vkCmdSetScissor(now->cb, 0, 1, &inside);
    vkCmdPushConstants(now->cb, atmo.layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128, push);
    vkCmdDraw(now->cb, 3, 1, 0, 0);
}

/* After the game's last draw of the frame: makes the picture with the effect. */
static void atmo_apply(void)
{
    Target *r = atmo.target;
    VkWriteDescriptorSet write[5];
    VkDescriptorImageInfo images[5];
    VkRenderPassBeginInfo begin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkImageCopy copy;
    float push[8][4], scale_x, scale_y;
    int i, slot = frame_slot;

    atmo.shown = NULL;
    if (!atmo.active || atmo.failed || !atmo.count || !r)
        return;
    if (!atmo.pipeline) {
        atmo_make();
        if (atmo.failed)
            return;
    }
    atmo_images(r->width, r->height);
    scale_x = (float)r->width / 640;
    scale_y = (float)r->height / 480;

    wait_for_earlier();
    change_layout(r->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
                  VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    memset(&copy, 0, sizeof copy);
    copy.srcSubresource.aspectMask = copy.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = copy.dstSubresource.layerCount = 1;
    copy.extent.width = r->width;
    copy.extent.height = r->height;
    copy.extent.depth = 1;
    vkCmdCopyImage(now->cb, r->color.image, VK_IMAGE_LAYOUT_GENERAL, atmo.out[slot].image,
                   VK_IMAGE_LAYOUT_GENERAL, 1, &copy);

    memset(images, 0, sizeof images);
    memset(write, 0, sizeof write);
    /* t0: the scene (as it was before the display was drawn, when we saw that moment);
     * t3: the finished frame. The display is added back at the end, as drawn. */
    images[0].imageView = atmo.snapped ? atmo.scene[slot].view : r->color.view;
    images[0].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    images[3].imageView = r->color.view;
    images[3].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    images[1].imageView = r->depth.view;
    images[1].imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    images[2].imageView = atmo.sun.view;
    images[2].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    images[4].sampler = atmo.sampler;
    for (i = 0; i < 5; i++) {
        write[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write[i].dstSet = atmo.set[slot];
        write[i].dstBinding = i < 4 ? SLOT_TEXTURES + i : SLOT_SAMPLERS;
        write[i].descriptorCount = 1;
        write[i].descriptorType = i < 4 ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
        write[i].pImageInfo = &images[i];
    }
    vkUpdateDescriptorSets(device, 5, write, 0, NULL);

    /* where the sun is, in each view */
    begin.renderPass = atmo.pass;
    begin.framebuffer = atmo.sun_fb;
    begin.renderArea.extent.width = 3 * ATMO_VIEWS;
    begin.renderArea.extent.height = 1;
    wait_for_earlier();
    vkCmdBeginRenderPass(now->cb, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, atmo.pipeline);
    vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, atmo.layout, 0, 1,
                            &atmo.set[slot], 0, NULL);
    for (i = 0; i < ATMO_VIEWS; i++) {
        const AtmoView *v = &atmo.views[i < atmo.count ? i : 0];
        int mode;

        for (mode = 0; mode < 3; mode++) {
            memset(push, 0, sizeof push);
            push[0][0] = (float)mode;
            push[1][0] = v->area[0] * scale_x;
            push[1][1] = v->area[1] * scale_y;
            push[1][2] = v->area[2] * scale_x;
            push[1][3] = v->area[3] * scale_y;
            if (i >= atmo.count)
                push[1][2] = push[1][3] = 0;        /* no view: no sun */
            push[3][2] = (float)r->width;
            push[3][3] = (float)r->height;
            atmo_draw(-1, -1, (float)(3 * i + mode), 0, 1, 1, push);
        }
    }
    vkCmdEndRenderPass(now->cb);
    wait_for_earlier();

    /* the picture */
    begin.framebuffer = atmo.out_fb[slot];
    begin.renderArea.extent.width = r->width;
    begin.renderArea.extent.height = r->height;
    vkCmdBeginRenderPass(now->cb, &begin, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, atmo.pipeline);
    vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, atmo.layout, 0, 1,
                            &atmo.set[slot], 0, NULL);
    for (i = 0; i < atmo.count; i++) {
        const AtmoView *v = &atmo.views[i];
        float reach = v->fog ? v->fog_end : v->a > 1.0f ? 0.55f * v->b / (1.0f - v->a) : 400.0f;

        memset(push, 0, sizeof push);
        push[0][0] = 3;
        push[0][1] = v->a;
        push[0][2] = v->b;
        push[0][3] = atmo.level >= 2 ? 0.9f : 0.0f;                 /* shafts */
        push[1][0] = v->area[0] * scale_x;
        push[1][1] = v->area[1] * scale_y;
        push[1][2] = v->area[2] * scale_x;
        push[1][3] = v->area[3] * scale_y;
        if (v->fog) {
            push[2][0] = v->colour[0]; push[2][1] = v->colour[1]; push[2][2] = v->colour[2];
        } else {
            push[2][0] = 0.70f; push[2][1] = 0.76f; push[2][2] = 0.84f;
        }
        push[2][3] = atmo.level >= 2 ? 0.50f : atmo.level ? 0.30f : 0.0f;              /* haze */
        push[3][0] = v->fog ? v->fog_start : 0;
        push[3][1] = reach;
        push[3][2] = (float)r->width;
        push[3][3] = (float)r->height;
        memcpy(push[4], v->rows[0], 12);
        memcpy(push[5], v->rows[1], 12);
        memcpy(push[6], v->rows[3], 12);
        push[7][0] = (float)i;
        push[7][1] = (float)atmo.level;
        push[7][2] = (float)atmo.bloom;
        push[7][3] = (float)atmo.grade;
        push[4][3] = (float)atmo.fxaa;
        push[5][3] = (float)atmo.sharp;
        push[6][3] = (float)atmo.sky_look;
        atmo_draw((float)r->width, (float)r->height, push[1][0], push[1][1], push[1][2], push[1][3], push);
    }
    vkCmdEndRenderPass(now->cb);
    change_layout(r->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL,
                  VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    wait_for_earlier();
    atmo.shown = r;
    atmo.shown_slot = slot;
}

/* The picture to show for the game's screen target `r`: ours when it was made
 * this frame. */
static VkImage atmo_source(const Target *r)
{
    return atmo.shown && atmo.shown == r ? atmo.out[atmo.shown_slot].image : r->color.image;
}
