/* Our own objects and ground in the game's scene (../scenery.h), drawn by
 * vk_renderer.c, which includes this. Our shaders put the game's points where
 * its matrix does, so ours only need that matrix, the viewport of the view and
 * its depth buffer. Each view of a split screen gets them.
 *
 * The ground is shaded as the game shades what it lights, as far as that was read
 * off its draws: a texture times the track's ambient light and, where nothing is in
 * the sun's way (the baked shadows, the quads: vk_quad_shadows.inc), its sun; then
 * linear fog over the distance along the view. Its textures are the disc's, one for each
 * kind of surface, laid down in shifted patches so that no repeat shows. */

#include "../ground_camera.h"
#include "vk_quad_shadows.inc"

#define SCENERY_STRUCTS \
    "[[vk::push_constant]] cbuffer Frame { float4 row0; float4 row1; float4 row2; float4 row3;\n" \
    "    float4 fog; float4 fog_colour; float4 ambient; float4 sun; };\n" \
    "struct Out { float4 position : SV_Position; float3 colour : TEXCOORD0; float3 world : TEXCOORD1;\n" \
    "    float3 normal : TEXCOORD2; float depth : TEXCOORD3; float ground : TEXCOORD4;\n" \
    "    float3 more : TEXCOORD5; float4 e0 : TEXCOORD6; float4 e1 : TEXCOORD7; };\n"

static const char scenery_code[] =
"struct Vertex { float3 position; float snow; float3 normal; float mud; float3 colour; float tinted;\n"
"    float4 e0; float4 e1; };\n"
"struct Instance { float3 position; float height; float yaw; float red; float green; float blue; };\n"
"StructuredBuffer<Instance> instances : register(t0);\n"
"StructuredBuffer<Vertex> mesh : register(t1);\n"
SCENERY_STRUCTS
"Out main(uint v : SV_VertexID, uint i : SV_InstanceID) {\n"
"  Vertex m = mesh[v]; Instance at = instances[i];\n"
"  float s = sin(at.yaw), c = cos(at.yaw);\n"
"  float3 p = m.position * at.height;\n"
"  p = float3(c * p.x + s * p.z, p.y, c * p.z - s * p.x) + at.position;\n"
"  float3 n = float3(c * m.normal.x + s * m.normal.z, m.normal.y, c * m.normal.z - s * m.normal.x);\n"
"  float4 q = float4(p, 1);\n"
"  Out o;\n"
"  o.position = float4(dot(row0, q), dot(row1, q), dot(row2, q), dot(row3, q));\n"
"  o.world = p;\n"
"  o.normal = n;\n"
"  o.depth = o.position.w;\n"
"  o.ground = m.tinted > 1.5 ? 1 : 0;\n"
"  o.more = float3(m.snow, m.mud, m.tinted - 2);\n"      /* ground: SCENERY_TEXTURED + tarmac */
"  o.e0 = m.e0; o.e1 = m.e1;\n"
"  o.colour = m.tinted > 1.5 ? m.colour : m.tinted > 0 ? float3(at.red, at.green, at.blue) : m.colour;\n"
"  return o;\n"
"}\n";

/* A tiled ground's corner (GroundVertex): on its way to the next coarser level, by how far it is from the camera
 * (ground_mesh.h: GroundMesh_Fade is this). The camera's place is what is left of the constants. */
static const char ground_code[] =
"struct Vertex { float x; float y; float z; float later; uint normal; uint later_normal;\n"
"    uint fade; uint unused; uint4 share; uint4 later_share; };\n"
"StructuredBuffer<Vertex> mesh : register(t1);\n"
SCENERY_STRUCTS
"float3 upward(uint n) {\n"
"  float2 a = float2((int2)uint2(n << 16, n) >> 16) / 32767.0;\n"
"  return float3(a.x, sqrt(max(0, 1 - dot(a, a))), a.y);\n"
"}\n"
"float4 four(uint u) { return float4(u & 255, u >> 8 & 255, u >> 16 & 255, u >> 24) / 255.0; }\n"
"Out main(uint v : SV_VertexID) {\n"
"  Vertex m = mesh[v];\n"
"  float2 off = abs(float2(m.x - fog_colour.w, m.z - sun.w));\n"
"  float from = m.fade & 0xFFFF, to = m.fade >> 16;\n"
"  float part = from >= to ? 0 : saturate((4 * max(off.x, off.y) - from) / (to - from));\n"
"  float4 q = float4(m.x, lerp(m.y, m.later, part), m.z, 1);\n"
"  float4 s0 = lerp(four(m.share.x), four(m.later_share.x), part), s1 = lerp(four(m.share.y), four(m.later_share.y), part);\n"
"  float4 s2 = lerp(four(m.share.z), four(m.later_share.z), part), s3 = lerp(four(m.share.w), four(m.later_share.w), part);\n"
"  Out o;\n"
"  o.position = float4(dot(row0, q), dot(row1, q), dot(row2, q), dot(row3, q));\n"
"  o.world = q.xyz;\n"
"  o.normal = lerp(upward(m.normal), upward(m.later_normal), part);\n"
"  o.depth = o.position.w;\n"
"  o.ground = 1;\n"
"  o.colour = s0.xyz;\n"
"  o.more = float3(s0.w, s1.x, s1.y);\n"
"  o.e0 = float4(s1.zw, s2.xy); o.e1 = float4(s2.zw, s3.xy);\n"
"  return o;\n"
"}\n";

static const char scenery_pixels[] =
SCENERY_STRUCTS
SHADE_STRUCTS
SHADE_CODE
"Texture2D sand : register(t2);\n"
"Texture2D grass : register(t3);\n"
"Texture2D dirt : register(t4);\n"
"Texture2D rock : register(t5);\n"
"Texture2D snow : register(t6);\n"
"Texture2D mud : register(t7);\n"
"Texture2D tarmac : register(t8);\n"
"Texture2D sand_trail : register(t9);\n"
"Texture2D dirt_trail : register(t10);\n"
"Texture2D gravel_trail : register(t11);\n"
"Texture2D snow_trail : register(t12);\n"
"Texture2D mud_trail : register(t13);\n"
"Texture2D tarmac_trail : register(t14);\n"
"Texture2D ice : register(t15);\n"
"Texture2D wood : register(t16);\n"
"Texture2D sand_bank : register(t17);\n"
"Texture2D rock_face : register(t18);\n"
"Texture2D moss : register(t19);\n"
"Texture2D gravel : register(t20);\n"
"Texture2D concrete : register(t21);\n"
"Texture2D rocky_snow : register(t22);\n"
"Texture2D shade : register(t23);\n"       /* the ground's shadows; fog.zw and ambient.w place it */
"SamplerState repeating : register(s20);\n"          /* clear of the textures' bindings */
"struct Segment { float2 a; float2 b; float along; float half; float half_b; float run; uint kind; uint road; };\n"
"[[vk::binding(30, 0)]] StructuredBuffer<Segment> pieces;\n"
"[[vk::binding(31, 0)]] StructuredBuffer<uint> squares;\n"
/* a random number for each whole point of a plane: nothing repeats */
"float chance(int2 p) {\n"
"  uint h = ((uint)p.x * 0x8da6b343u) ^ ((uint)p.y * 0xd8163841u);\n"
"  h ^= h >> 13; h *= 0x7f4a7c15u; h ^= h >> 16;\n"
"  return (float)(h & 0xFFFFu) / 65535.0;\n"
"}\n"
"float noise(float2 p) {\n"
"  int2 i = (int2)floor(p);\n"
"  float2 f = p - floor(p);\n"
"  f = f * f * (3 - 2 * f);\n"
"  return lerp(lerp(chance(i), chance(i + int2(1, 0)), f.x),\n"
"              lerp(chance(i + int2(0, 1)), chance(i + int2(1, 1)), f.x), f.y);\n"
"}\n"
"float2 shift(int2 p) { return float2(chance(p), chance(p + int2(5711, 937))); }\n"
/* The picture cut into a triangle grid of patches, each corner of the grid
 * taking it from somewhere else, and the three round a point blended. */
"float3 patches(Texture2D image, float2 uv, float2 dx, float2 dy) {\n"
"  float2 q = float2(uv.x - 0.57735 * uv.y, 1.1547 * uv.y) * 1.3;\n"
"  int2 cell = (int2)floor(q);\n"
"  float2 f = q - floor(q);\n"
"  bool low = f.x + f.y < 1;\n"
"  int2 a = low ? cell : cell + int2(1, 1);\n"
"  int2 b = cell + (low ? int2(1, 0) : int2(0, 1));\n"
"  int2 c = cell + (low ? int2(0, 1) : int2(1, 0));\n"
"  float3 w = low ? float3(1 - f.x - f.y, f.x, f.y) : float3(f.x + f.y - 1, 1 - f.x, 1 - f.y);\n"
"  w *= w; w *= w;\n"
"  w /= w.x + w.y + w.z;\n"
"  return image.SampleGrad(repeating, uv + shift(a), dx, dy).rgb * w.x\n"
"       + image.SampleGrad(repeating, uv + shift(b), dx, dy).rgb * w.y\n"
"       + image.SampleGrad(repeating, uv + shift(c), dx, dy).rgb * w.z;\n"
"}\n"
/* the surfaces round a point on one plane; the pictures are twice as wide as
 * high, `metres` being their width on the ground */
"float3 surfaces(float2 at, float2 dx, float2 dy, float4 share, float3 more, float4 e0, float4 e1) {\n"
"  float3 c = 0;\n"
"  if (share.x > 0.004) { float2 k = 1 / float2(9, 4.5); c += share.x * patches(sand, at * k, dx * k, dy * k); }\n"
"  if (share.y > 0.004) { float2 k = 1 / float2(7, 3.5); c += share.y * patches(grass, at * k, dx * k, dy * k); }\n"
"  if (share.z > 0.004) { float2 k = 1 / float2(8, 4); c += share.z * patches(dirt, at * k, dx * k, dy * k); }\n"
"  if (share.w > 0.004) { float2 k = 1 / float2(12, 6); c += share.w * patches(rock, at * k, dx * k, dy * k); }\n"
"  if (more.x > 0.004) { float2 k = 1 / float2(9, 9); c += more.x * patches(snow, at * k, dx * k, dy * k); }\n"
"  if (more.y > 0.004) { float2 k = 1 / float2(8, 8); c += more.y * patches(mud, at * k, dx * k, dy * k); }\n"
"  if (more.z > 0.004) { float2 k = 1 / float2(10, 10); c += more.z * patches(tarmac, at * k, dx * k, dy * k); }\n"
"  if (e0.x > 0.004) { float2 k = 1 / float2(9, 9); c += e0.x * patches(ice, at * k, dx * k, dy * k); }\n"
"  if (e0.y > 0.004) { float2 k = 1 / float2(6, 3); c += e0.y * patches(wood, at * k, dx * k, dy * k); }\n"
"  if (e0.z > 0.004) { float2 k = 1 / float2(9, 4.5); c += e0.z * patches(sand_bank, at * k, dx * k, dy * k); }\n"
"  if (e0.w > 0.004) { float2 k = 1 / float2(12, 6); c += e0.w * patches(rock_face, at * k, dx * k, dy * k); }\n"
"  if (e1.x > 0.004) { float2 k = 1 / float2(6, 6); c += e1.x * patches(moss, at * k, dx * k, dy * k); }\n"
"  if (e1.y > 0.004) { float2 k = 1 / float2(6, 6); c += e1.y * patches(gravel, at * k, dx * k, dy * k); }\n"
"  if (e1.z > 0.004) { float2 k = 1 / float2(8, 8); c += e1.z * patches(concrete, at * k, dx * k, dy * k); }\n"
"  if (e1.w > 0.004) { float2 k = 1 / float2(12, 6); c += e1.w * patches(rocky_snow, at * k, dx * k, dy * k); }\n"
"  return c;\n"
"}\n"
/* The trails (roads.h) over the colour so far. A trail's pieces follow one
 * another in a square's list, so the nearest of each is found and laid on in
 * turn: a later trail goes over an earlier one. Its picture runs along it,
 * twice as long as wide (the square mud picture as long as wide, turned). */
"float3 along_trail(uint kind, float2 uv, float2 dx, float2 dy) {\n"
"  if (kind == 0) return sand_trail.SampleGrad(repeating, uv, dx, dy).rgb;\n"
"  if (kind == 1) return dirt_trail.SampleGrad(repeating, uv, dx, dy).rgb;\n"
"  if (kind == 2) return gravel_trail.SampleGrad(repeating, uv, dx, dy).rgb;\n"
"  if (kind == 3) return snow_trail.SampleGrad(repeating, uv, dx, dy).rgb;\n"
"  if (kind == 4) return mud_trail.SampleGrad(repeating, uv.yx, dx.yx, dy.yx).rgb;\n"
"  return tarmac_trail.SampleGrad(repeating, uv, dx, dy).rgb;\n"
"}\n"
"float3 trails(float3 c, float2 at, float2 dx, float2 dy) {\n"
"  float2 origin = asfloat(uint2(squares[0], squares[1]));\n"
"  float side = asfloat(squares[2]);\n"
"  uint columns = squares[3], rows = squares[4];\n"
"  float2 q = (at - origin) / max(side, 1);\n"
"  if (columns == 0 || q.x < 0 || q.y < 0 || q.x >= columns || q.y >= rows) return c;\n"
"  uint square = 5 + (uint)q.y * columns + (uint)q.x, list = 6 + columns * rows;\n"
"  uint first = squares[square], end = squares[square + 1];\n"
"  float ragged = (noise(at / 1.7) - 0.5) * 0.3;\n"
"  Segment near = (Segment)0; float best = 1e9, best_t = 0;\n"
"  for (uint n = first; n <= end; n++) {\n"
"    Segment s = (Segment)0;\n"
"    if (n < end) s = pieces[squares[list + n]];\n"
"    if (best < 1e9 && (n == end || s.road != near.road)) {\n"
"      float2 way = near.b - near.a; float span = length(way); way /= max(span, 0.001);\n"
"      float2 across = float2(-way.y, way.x), off = at - near.a - way * (best_t * span);\n"
"      float half = lerp(near.half, near.half_b, best_t);\n"
"      float cover = 1 - smoothstep(0.68, 1.0, best / half + ragged);\n"
"      if (cover > 0.004) {\n"
"        float width = 2 * half, run = near.run;\n"
"        float2 uv = float2((near.along + best_t * span) / run,\n"
"                           clamp(0.5 + dot(off, across) / width, 0.02, 0.98));\n"
"        float2 gx = float2(dot(dx, way) / run, dot(dx, across) / width);\n"
"        float2 gy = float2(dot(dy, way) / run, dot(dy, across) / width);\n"
"        c = lerp(c, along_trail(near.kind, uv, gx, gy), cover);\n"
"      }\n"
"      best = 1e9;\n"
"    }\n"
"    if (n == end) break;\n"
"    float2 d = s.b - s.a;\n"
"    float t = saturate(dot(at - s.a, d) / max(dot(d, d), 0.001));\n"
"    float away = length(at - s.a - d * t);\n"
"    if (away < best && away < lerp(s.half, s.half_b, t) * 1.2) { best = away; best_t = t; near = s; }\n"
"  }\n"
"  return c;\n"
"}\n"
"float4 main(Out i) : SV_Target {\n"
"  float3 c = i.colour;\n"
"  float3 dx = ddx(i.world), dy = ddy(i.world);\n"
"  float dark = 0;\n"                         /* how much of the sun is taken away */
"  float3 n = normalize(i.normal);\n"
"  if (i.ground > 0.5) {\n"
"    float3 more = saturate(i.more);\n"
"    float4 e0 = saturate(i.e0), e1 = saturate(i.e1);\n"
"    float4 share = saturate(float4(i.colour, 1 - dot(i.colour, 1) - dot(more, 1) - dot(e0, 1) - dot(e1, 1)));\n"    /* the rest is rock */
"    float all = max(dot(share, 1) + dot(more, 1) + dot(e0, 1) + dot(e1, 1), 0.001);\n"
"    share /= all; more /= all; e0 /= all; e1 /= all;\n"
"    float3 w = n * n; w *= w;\n"               /* from above, and from the sides where steep */
"    w /= w.x + w.y + w.z;\n"
"    c = 0;\n"
"    if (w.y > 0.02) c += w.y * surfaces(i.world.xz, dx.xz, dy.xz, share, more, e0, e1);\n"
"    if (w.x > 0.02) c += w.x * surfaces(i.world.zy, dx.zy, dy.zy, share, more, e0, e1);\n"
"    if (w.z > 0.02) c += w.z * surfaces(i.world.xy, dx.xy, dy.xy, share, more, e0, e1);\n"
"    c /= (w.y > 0.02 ? w.y : 0) + (w.x > 0.02 ? w.x : 0) + (w.z > 0.02 ? w.z : 0);\n"
"    c = trails(c, i.world.xz, dx.xz, dy.xz);\n"
/* lighter and darker stretches, so that far ground is not one tone */
"    c *= 1 + 0.16 * (noise(i.world.xz / 23) - 0.5) + 0.22 * (noise(i.world.xz / 157) - 0.5);\n"
"    float2 at = (i.world.xz - fog.zw) * ambient.w;\n"
"    if (ambient.w > 0 && max(abs(at.x - 0.5), abs(at.y - 0.5)) <= 0.5) dark = shade.Sample(repeating, at).r;\n"
"  }\n"
/* A baked shadow and a quad's are both the sun being gone: where they meet it is gone once.
 * 1.0633 is flat ground's light on most of the disc's tracks (ambient .4 .4 .5, sun .8 .8 .7):
 * there it comes out as bright as its texture, and under another sun as much brighter or
 * darker as the quads on it do. */
"  float facing = saturate(dot(n, to_sun.xyz));\n"
"  if (facing > 0) dark = max(dark, taken(i.world - eye.xyz));\n"
"  c = saturate(c * (ambient.rgb + sun.rgb * (facing * (1 - dark))) / 1.0633);\n"
"  return float4(lerp(fog_colour.rgb, c, saturate(i.depth * fog.x + fog.y)), 1);\n"
"}\n";

/* from the runtime: where a file of the disc is, a custom track's first */
#ifdef _WIN32
typedef wchar_t HostPath;
#else
typedef char HostPath;
#endif
int xbox_translate_path(const char *xbox_path, HostPath *host_path, uint32_t size);

#define GROUND_PICTURES 21
#define ROAD_BINDING 30      /* as the pixel shader declares them */

static const Scenery *scenery;
static struct {
    SceneryCamera camera;
    int drawn;                          /* in this view */
    Target *target;                     /* where the view is */
    uint32_t area[4];
    VkDescriptorSetLayout slots;
    VkPipelineLayout layout;
    VkPipeline pipeline, tiles;         /* what is made of SceneryVertex, and of GroundVertex */
    VkDescriptorPool pool;
    /* For each frame in flight: one being drawn cannot have its sets changed. The
     * objects', then a ground for each view. */
    VkDescriptorSet sets[IN_FLIGHT][5];
    char stale[IN_FLIGHT][5];
    Buffer instances, shape, identity, pieces, squares;
    /* Each view's ground, and the one that is to take its place: a large one is some
     * 15 MB, put there a part each picture so that none of them waits for it. */
    struct { Buffer buffer; size_t room; uint32_t vertices, indices, version, retired, map; int near_x, near_z; } heights[4][2];
    int shown[4];                       /* which of the two is drawn */
    size_t copied[4];                   /* and how far the other has got */
    struct { float middle[2], behind[2]; double eye[2]; uint32_t made; int cut; } fade[4];   /* what distances on the ground
                                         * are counted from (fade_from) */
    Texture pictures[GROUND_PICTURES];  /* sand, grass, dirt, rock, snow, mud, tarmac; the trails' six; the eight of SceneryVertex's extra */
    Texture shadow;                     /* one dark pixel short of the ground's shadows until it has them */
    uint32_t shadow_version;
    VkSampler repeating;
    uint32_t count, shape_vertices, shared, used_in;
    uint32_t ground_used_in[4];
    int failed;
} extra;

/* The disc's picture `name` (a .bog holding a DDS), or one plain colour. */
static void ground_picture(Texture *t, const char *name, uint32_t plain)
{
    HostPath path[1024];
    uint8_t head[168], *data = NULL;
    uint32_t *pixels = NULL;
    char wanted[256];
    TextureInfo info;
    FILE *f = NULL;

    snprintf(wanted, sizeof wanted, "D:\\ATV\\Levels\\%s.bog", name);
    memset(&info, 0, sizeof info);
    if (xbox_translate_path(wanted, path, 1024))
#ifdef _WIN32
        f = _wfopen(path, L"rb");
#else
        f = fopen(path, "rb");
#endif
    if (f && fread(head, 1, sizeof head, f) == sizeof head && !memcmp(head + 40, "DDS ", 4)) {
        memcpy(&info.height, head + 52, 4);
        memcpy(&info.width, head + 56, 4);
        info.format = !memcmp(head + 124, "DXT1", 4) ? 0x0C : !memcmp(head + 124, "DXT3", 4) ? 0x0E
                    : !memcmp(head + 124, "DXT5", 4) ? 0x0F : 0;
        if (info.format && info.width - 1 < 2048 && info.height - 1 < 2048) {
            uint32_t bytes = Texture_Bytes(&info);
            data = malloc(bytes);
            pixels = malloc((size_t)info.width * info.height * 4);
            if (!data || !pixels || fread(data, 1, bytes, f) != bytes
                || !Texture_Decode(&info, data, NULL, pixels)) {
                free(pixels);
                pixels = NULL;
            }
        }
    }
    if (f)
        fclose(f);
    if (pixels) {
        set_texture(t, info.width, info.height, VK_FORMAT_R8G8B8A8_UNORM, pixels);
    } else {
        fprintf(stderr, "[WORLD] ground texture %s not read: plain colour\n", name);
        set_texture(t, 1, 1, VK_FORMAT_R8G8B8A8_UNORM, &plain);
    }
    free(pixels);
    free(data);
}

static void make_ground_pictures(const VkDescriptorSet *set, int count)
{
    static const struct { const char *name; uint32_t plain; } of[GROUND_PICTURES] = {  /* plain: ABGR */
        { "Dunes\\Textures\\DU_sand_smooth", 0xFF9CC1DAu },
        { "Forest\\Textures\\FO_grass1", 0xFF5A8286u },
        { "Swamp\\Textures\\Dry_Mud_track", 0xFF8697A0u },
        { "Dunes\\Textures\\DU_newRock_plain", 0xFF6D7A7Eu },
        { "Glacier\\Textures\\GL_snow_flat_01", 0xFFF0ECE8u },
        { "Swamp\\Textures\\Big_Tracks_Mud", 0xFF3E4A4Au },
        { "Stadium\\Textures\\ST_asphalt", 0xFF706E6Cu },
        { "Dunes\\Textures\\DU_sand_tracks", 0xFF98BCD6u },
        { "Industrial\\Textures\\IN_tracks_05", 0xFF608098u },
        { "Forest\\Textures\\FO_track2", 0xFF98AAAEu },
        { "Glacier\\Textures\\GL_snow_tracks", 0xFFE0DCDAu },
        { "Swamp\\Textures\\Big_Tracks_Mud", 0xFF3E4A4Au },
        { "Industrial\\Textures\\IN_track_asphalt", 0xFF706E6Cu },
        { "Glacier\\Textures\\GL_snow_ice_black", 0xFF807060u },
        { "Stadium\\Textures\\ST_wood_plank2", 0xFF406890u },
        { "Dunes\\Textures\\DU_sand_grass2", 0xFF70A0A0u },
        { "Forest\\Textures\\FO_rockface", 0xFF606870u },
        { "Forest\\Textures\\FO_moss", 0xFF306850u },
        { "Forest\\Textures\\FO_gravel", 0xFF708088u },
        { "Stadium\\Textures\\ST_concrete_001", 0xFFA0A0A0u },
        { "Glacier\\Textures\\GL_rocks_snow_01", 0xFFD0C8C0u },
    };
    VkSamplerCreateInfo sampler = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkDescriptorImageInfo image[GROUND_PICTURES + 1];
    VkWriteDescriptorSet write[GROUND_PICTURES + 1];
    int i, k;

    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler.maxLod = VK_LOD_CLAMP_NONE;
    if (anisotropy > 1.0f) {
        sampler.anisotropyEnable = VK_TRUE;
        sampler.maxAnisotropy = anisotropy;
    }
    CHECK(vkCreateSampler(device, &sampler, NULL, &extra.repeating));
    memset(image, 0, sizeof image);
    memset(write, 0, sizeof write);
    for (i = 0; i < GROUND_PICTURES; i++) {
        ground_picture(&extra.pictures[i], of[i].name, of[i].plain);
        image[i].imageView = extra.pictures[i].image.view;
        image[i].imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    }
    image[GROUND_PICTURES].sampler = extra.repeating;
    for (k = 0; k < count; k++) {
        for (i = 0; i <= GROUND_PICTURES; i++) {
            write[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            write[i].dstSet = set[k];
            write[i].dstBinding = i < GROUND_PICTURES ? SLOT_TEXTURES + 2 + i : SLOT_SAMPLERS + 20;
            write[i].descriptorCount = 1;
            write[i].descriptorType = i < GROUND_PICTURES ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
            write[i].pImageInfo = &image[i];
        }
        vkUpdateDescriptorSets(device, GROUND_PICTURES + 1, write, 0, NULL);
    }
}

static void all_stale(void)
{
    memset(extra.stale, 1, sizeof extra.stale);
}

/* The baked shadows' texture, or with none a single lit pixel. */
static void set_shadow(const uint8_t *shadow, unsigned side)
{
    static const uint8_t lit[4];

    set_texture(&extra.shadow, side ? side : 1, side ? side : 1, VK_FORMAT_R8_UNORM,
                (const uint32_t *)(const void *)(side ? shadow : lit));
    all_stale();
}

static void make_scenery_pipeline(void)
{
    VkDescriptorSetLayoutBinding binding[GROUND_PICTURES + 9];
    VkDescriptorSetLayoutCreateInfo slots = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPushConstantRange frame = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 128 };
    enum { SETS = 5 * IN_FLIGHT };      /* the objects' and four views' ground */
    VkDescriptorPoolSize sizes[4] = { { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 * SETS },
                                      { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, SETS * (GROUND_PICTURES + 2) },
                                      { VK_DESCRIPTOR_TYPE_SAMPLER, 2 * SETS },
                                      { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, SETS } };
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
    VkDescriptorSetLayout all[SETS];
    VkDescriptorSet made[SETS];
    int i;

    memset(binding, 0, sizeof binding);
    for (i = 0; i < 2; i++) {           /* the vertex shader's t0 and t1 */
        binding[i].binding = SLOT_VERTEX_DATA + i;
        binding[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        binding[i].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    }
    for (i = 0; i <= GROUND_PICTURES; i++) {    /* the pixel shader's t2 to t22 and s20 */
        VkDescriptorSetLayoutBinding *at = &binding[2 + i];
        at->binding = i < GROUND_PICTURES ? SLOT_TEXTURES + 2 + i : SLOT_SAMPLERS + 20;
        at->descriptorType = i < GROUND_PICTURES ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_SAMPLER;
        at->stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    for (i = 0; i < 2; i++) {           /* the trails' pieces and squares */
        VkDescriptorSetLayoutBinding *at = &binding[GROUND_PICTURES + 3 + i];
        at->binding = ROAD_BINDING + i;
        at->descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        at->stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }
    binding[GROUND_PICTURES + 5].binding = SLOT_TEXTURES + 2 + GROUND_PICTURES;   /* the shadows */
    binding[GROUND_PICTURES + 5].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    binding[GROUND_PICTURES + 5].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    for (i = 0; i < GROUND_PICTURES + 6; i++)
        binding[i].descriptorCount = 1;
    make_under();
    shade_bindings(&binding[GROUND_PICTURES + 6]);
    slots.bindingCount = GROUND_PICTURES + 9;
    slots.pBindings = binding;
    CHECK(vkCreateDescriptorSetLayout(device, &slots, NULL, &extra.slots));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &extra.slots;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &frame;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &extra.layout));
    pool.maxSets = SETS;
    pool.poolSizeCount = 4;
    pool.pPoolSizes = sizes;
    CHECK(vkCreateDescriptorPool(device, &pool, NULL, &extra.pool));
    for (i = 0; i < SETS; i++)
        all[i] = extra.slots;
    sets_of.descriptorPool = extra.pool;
    sets_of.descriptorSetCount = SETS;
    sets_of.pSetLayouts = all;
    CHECK(vkAllocateDescriptorSets(device, &sets_of, made));
    memcpy(extra.sets, made, sizeof extra.sets);
    make_ground_pictures(made, SETS);
    for (i = 0; i < SETS; i++)
        write_shade(made[i], i / 5);
    set_shadow(NULL, 0);

    memset(stages, 0, sizeof stages);
    for (i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = make_module(i ? scenery_pixels : scenery_code, i);
        stages[i].pName = "main";
        if (!stages[i].module) {
            fprintf(stderr, "[WORLD] a shader would not build: no ground of our own is drawn\n");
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
    if ((stages[0].module = make_module(ground_code, 0)))
        CHECK(vkCreateGraphicsPipelines(device, pipeline_cache, 1, &info, NULL, &extra.tiles));
    else
        fprintf(stderr, "[WORLD] a shader would not build: no large map's ground is drawn\n");
}

static void share_buffer(const Buffer *b, VkDescriptorSet set, int binding)
{
    VkDescriptorBufferInfo whole = { VK_NULL_HANDLE, 0, VK_WHOLE_SIZE };
    VkWriteDescriptorSet write = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };

    whole.buffer = b->buffer;
    write.dstSet = set;
    write.dstBinding = binding;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write.pBufferInfo = &whole;
    vkUpdateDescriptorSets(device, 1, &write, 0, NULL);
}

/* The card may still be reading the old one: it goes when this frame's turn is round again. */
static void scenery_buffer(Buffer *b, const void *data, size_t bytes)
{
    if (b->buffer)
        discard_buffer(b);
    make_buffer(b, bytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    memcpy(b->at, data, bytes);
    all_stale();
}

/* What this frame's set draws from, if that has changed since it last did: the objects (0), or view n - 1's ground. */
static void refresh_set(int n)
{
    int slot = (int)(now - frames);
    VkDescriptorSet set = extra.sets[slot][n];
    const Buffer *mesh = n ? &extra.heights[n - 1][extra.shown[n - 1]].buffer : &extra.shape;

    if (!extra.stale[slot][n])
        return;
    extra.stale[slot][n] = 0;
    share_buffer(&extra.pieces, set, ROAD_BINDING);
    share_buffer(&extra.squares, set, ROAD_BINDING + 1);
    share_buffer(n ? &extra.identity : &extra.instances, set, SLOT_VERTEX_DATA);
    share_buffer(mesh, set, SLOT_VERTEX_DATA + 1);
    show_depth(set, SLOT_TEXTURES + 2 + GROUND_PICTURES, extra.shadow.image.view);     /* any image: not a depth */
}

#define GROUND_A_PICTURE (6u << 20)     /* bytes of ground put on the card for one picture */

/* View n's ground as it is now wanted. The one on the card is drawn until the new one is
 * all there, unless it is of somewhere else: full detail reaches a tile past the camera's. */
static void bring_ground(const SceneryData *data, unsigned n)
{
    int away, old = extra.shown[n], next = !old;
    size_t bytes = data->ground_indices ? data->ground_vertices * sizeof(GroundVertex) + data->ground_indices * sizeof(uint32_t)
                                        : data->ground_vertices * sizeof(SceneryVertex), part;

    if (data->ground_version == extra.heights[n][old].version || extra.ground_used_in[n] == s_frame)
        return;
    away = abs(data->near_x - extra.heights[n][old].near_x) > 1 || abs(data->near_z - extra.heights[n][old].near_z) > 1
           || !extra.heights[n][old].vertices || !bytes || data->map != extra.heights[n][old].map;
    if (extra.heights[n][next].version != data->ground_version) {      /* another one: from its start */
        extra.heights[n][next].version = data->ground_version;
        extra.heights[n][next].vertices = data->ground_vertices;
        extra.heights[n][next].indices = data->ground_indices;
        extra.heights[n][next].near_x = data->near_x;
        extra.heights[n][next].near_z = data->near_z;
        extra.heights[n][next].map = data->map;
        extra.copied[n] = 0;
    }
    if (bytes > extra.heights[n][next].room || (away && s_frame - extra.heights[n][next].retired < IN_FLIGHT)) {
        if (extra.heights[n][next].buffer.buffer)
            discard_buffer(&extra.heights[n][next].buffer);
        extra.heights[n][next].room = bytes + bytes / 4 + sizeof(SceneryVertex);
        make_buffer(&extra.heights[n][next].buffer, extra.heights[n][next].room,
                    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        extra.copied[n] = 0;
    } else if (s_frame - extra.heights[n][next].retired < IN_FLIGHT) {
        return;                         /* a picture on its way is still being drawn from it */
    }
    part = bytes - extra.copied[n];
    if (!away && part > GROUND_A_PICTURE)
        part = GROUND_A_PICTURE;
    if (part)
        memcpy(extra.heights[n][next].buffer.at + extra.copied[n], (const uint8_t *)data->ground + extra.copied[n], part);
    extra.copied[n] += part;
    if (extra.copied[n] < bytes)
        return;
    extra.heights[n][old].retired = s_frame;
    extra.shown[n] = next;
    for (int slot = 0; slot < IN_FLIGHT; slot++)
        extra.stale[slot][n + 1] = 1;
}

/* What the ground's levels are told apart from: the camera, but never off the tile the ground that is drawn was made
 * round, as a new one comes some pictures after the camera is over another tile. When it does, the camera is some way
 * into that tile already; the difference is made up over the next pictures, so that nothing jumps. The edge between two
 * tiles is good for both. */
static void fade_from(const SceneryData *data, unsigned n)
{
    int tile_at[2] = { extra.heights[n][extra.shown[n]].near_x, extra.heights[n][extra.shown[n]].near_z };
    float corner[2] = { data->shadow_x0, data->shadow_z0 }, side = data->tile_side;
    double eye[3], went = 0;
    int over = 1;                       /* the camera is over that tile */

    GroundCamera_Eye(extra.camera.rows, eye);
    for (int k = 0; k < 2; k++)
        went = fmax(went, fabs(eye[2 * k] - extra.fade[n].eye[k]));
    if (went > 20)                      /* the view cut to another place: nothing to make up, now or as its ground comes */
        extra.fade[n].cut = 1;
    for (int k = 0; k < 2; k++) {
        float low = corner[k] + tile_at[k] * side, at = fminf(fmaxf((float)eye[2 * k], low), low + side);

        if (extra.fade[n].cut)
            extra.fade[n].behind[k] = 0;
        else if (extra.fade[n].made != extra.heights[n][extra.shown[n]].version)
            extra.fade[n].behind[k] = extra.fade[n].middle[k] - at;
        else
            extra.fade[n].behind[k] *= 0.85f;
        over &= at == (float)eye[2 * k];
        extra.fade[n].middle[k] = fminf(fmaxf(at + extra.fade[n].behind[k], low), low + side);
        extra.fade[n].eye[k] = eye[2 * k];
    }
    if (over)
        extra.fade[n].cut = 0;
    extra.fade[n].made = extra.heights[n][extra.shown[n]].version;
}

#include "vk_lamps.inc"
#include "vk_beams.inc"
#include "vk_water.inc"
#include "vk_hidden.inc"

/* Draws ours into the current view, if it can by now. If no draw has brought
 * the camera it is made out from the sky and the game's own camera: ours cannot
 * wait for a later draw, which may be the display. */
/* Where the view is in its target. */
static void view_in_target(VkViewport *vp, VkRect2D *inside)
{
    float x = (float)extra.target->width / 640, y = (float)extra.target->height / 480;

    vp->x = extra.area[0] * x;
    vp->y = (extra.area[1] + extra.area[3]) * y;
    vp->width = extra.area[2] * x;
    vp->height = -(float)extra.area[3] * y;
    vp->minDepth = 0;
    vp->maxDepth = 1;
    inside->offset.x = (int32_t)(extra.area[0] * x);
    inside->offset.y = (int32_t)(extra.area[1] * y);
    inside->extent.width = (uint32_t)(extra.area[2] * x);
    inside->extent.height = (uint32_t)(extra.area[3] * y);
}

/* Draws ours into the current view, if it can by now: the shadows of the quads over
 * what the game has drawn, then our objects and ground, which shade themselves. A map
 * whose ground the game draws has only the shadows. */
static void draw_scenery(void)
{
    const float *w = extra.camera.rows + 12;
    SceneryData data;
    VkViewport vp;
    VkRect2D inside;
    float frame[32];
    uint32_t shade;
    unsigned n;
    int have, lit, slot = (int)(now - frames);

    if (!extra.target || extra.failed)
        return;
    have = scenery->data(&extra.camera, &data, 1);
    lit = extra.camera.sky ? find_beams() : 0;    /* not over the menus' models */
    /* The matrix is there whether a draw brought it or, with no ground of ours to
     * draw, the question above had it worked out (ground_camera.h). */
    if (!(w[0] * w[0] + w[1] * w[1] + w[2] * w[2] > 0.5f) || (!have && !frame_quad_count && !lamp_count && !lit && !track_water.count))
        return;
    if (have && !extra.pipeline)
        make_scenery_pipeline();
    if (extra.failed)
        have = 0;
    n = have ? data.view : 0;
    /* What all views share, then this view's own ground. */
    if (have && data.shared != extra.shared) {
        if (extra.used_in == s_frame)
            return;                     /* drawn from already; the next picture has it */
        extra.shared = data.shared;
        if (data.shadow_version != extra.shadow_version) {
            extra.shadow_version = data.shadow_version;
            set_shadow(data.shadow, data.shadow_side);
        }
        extra.count = data.count;
        extra.shape_vertices = data.shape_vertices;
        scenery_buffer(&extra.pieces, data.road_segments, data.road_segment_bytes);
        scenery_buffer(&extra.squares, data.road_cells, data.road_cell_bytes);
        scenery_buffer(&extra.identity, data.identity, sizeof *data.identity);
        if (data.count) {
            scenery_buffer(&extra.instances, data.instances, (size_t)data.count * sizeof *data.instances);
            scenery_buffer(&extra.shape, data.shape, (size_t)data.shape_vertices * sizeof *data.shape);
        }
    }
    if (have)
        bring_ground(&data, n);
    view_in_target(&vp, &inside);
    shade = light_view(extra.target, &extra.camera, extra.area, &vp, &inside);
    if (have) {
        begin_pass(extra.target);
        vkCmdSetViewport(now->cb, 0, 1, &vp);
        vkCmdSetScissor(now->cb, 0, 1, &inside);
        vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, extra.pipeline);
        memset(frame, 0, sizeof frame);
        memcpy(frame, extra.camera.rows, 64);
        memcpy(frame + 16, extra.camera.fog, 8);
        memcpy(frame + 20, extra.camera.fog_colour, 12);
        memcpy(frame + 24, extra.camera.ambient, 12);
        memcpy(frame + 28, extra.camera.sun, 12);
        frame[18] = data.shadow_x0;
        frame[19] = data.shadow_z0;
        frame[27] = data.shadow_per;
        vkCmdPushConstants(now->cb, extra.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                           0, sizeof frame, frame);
        if (extra.count) {
            refresh_set(0);
            vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, extra.layout, 0, 1,
                                    &extra.sets[slot][0], 1, &shade);
            vkCmdDraw(now->cb, extra.shape_vertices, extra.count, 0, 0);
        }
        if (extra.heights[n][extra.shown[n]].vertices) {
            refresh_set((int)n + 1);
            vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, extra.layout, 0, 1,
                                    &extra.sets[slot][n + 1], 1, &shade);
            if (!extra.heights[n][extra.shown[n]].indices)
                vkCmdDraw(now->cb, extra.heights[n][extra.shown[n]].vertices, 1, 0, 0);
            else if (extra.tiles) {
                fade_from(&data, n);
                frame[23] = extra.fade[n].middle[0];
                frame[31] = extra.fade[n].middle[1];
                vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, extra.tiles);
                vkCmdPushConstants(now->cb, extra.layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                   0, sizeof frame, frame);
                vkCmdBindIndexBuffer(now->cb, extra.heights[n][extra.shown[n]].buffer.buffer,
                                     extra.heights[n][extra.shown[n]].vertices * sizeof(GroundVertex), VK_INDEX_TYPE_UINT32);
                vkCmdDrawIndexed(now->cb, extra.heights[n][extra.shown[n]].indices, 1, 0, 0, 0);
                /* The game's own again: it is bound once a picture, and all the game draws by index after the ground (leaves,
                 * riders just put back, the display) was drawn from ours, which is to say not at all (tests 11 to 16). */
                vkCmdBindIndexBuffer(now->cb, index_buffer.buffer, 0, VK_INDEX_TYPE_UINT16);
            }
            extra.ground_used_in[n] = s_frame;
        }
        extra.used_in = s_frame;
    }
    draw_lamps(extra.target, extra.camera.rows, &vp, &inside);
    draw_beams(extra.target, extra.camera.rows, &vp, &inside, lit);
    if (have || extra.camera.sky)       /* not over the menus' models */
        draw_water(extra.target, &extra.camera, &vp, &inside);
    extra.drawn = 1;
    memset(&bound, 0, sizeof bound);    /* the game's draws bind theirs again */
}

/* A view is over: at a clear of the screen, and at the end of a frame. */
static void atmo_last_chance(void);      /* vk_atmosphere.inc */

static void scenery_view_end(void)
{
    if (!scenery)
        return;
    if (!extra.drawn)
        draw_scenery();
    atmo_last_chance();                 /* while its camera is still here */
    memset(&extra.camera, 0, sizeof extra.camera);
    extra.drawn = 0;
    extra.target = NULL;
}

/* Before each of the game's draws to the screen. Ours go just ahead of the
 * first see-through effect, so that dust goes over them. */
static void scenery_before(const CaptureDraw *d, Target *target, const float (*constants)[4],
                           int world, int lit)
{
    if (!scenery || extra.drawn || d->target.width != 640 || d->target.height != 480)
        return;
    /* The camera first: a see-through effect may be the draw that brings it,
     * and the ground still has to go in underneath that effect. */
    if (d->depth_test) {
        int knew = extra.camera.known, saw = extra.camera.sky;
        extra.camera.place = (d->viewport[0] > 0) | (d->viewport[1] > 0) << 1;
        extra.camera.split = d->viewport[2] < d->target.width * 3 / 4 || d->viewport[3] < d->target.height * 3 / 4;
        scenery->look(&extra.camera, constants, world, lit, d->depth_write != 0, d->blend != 0,
                      d->fog_enable ? &d->fog_color : NULL);
        if ((extra.camera.known && !knew) || (extra.camera.sky && !saw)) {
            extra.target = target;
            Draw_Area(&d->target, d->viewport, extra.area);
        }
    }
    /* Before the first see-through draw: an effect, or else the display, which
     * the game draws depth-tested as well. Ground put in after the display
     * covers it (the speedometer went in the air, where no draw of the game's
     * brought the camera and ours waited for one to the end of the view). The sheet of a boost is see-through
     * too, though it writes its depth: nothing put in after it would be seen. */
    if (!d->depth_test || (d->blend && (!d->depth_write || is_flat(d, constants))))
        draw_scenery();
}
