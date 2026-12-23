/* Our renderer on Vulkan 1.1. It follows renderer.c (Direct3D 11) step for step
 * so that both draw alike; the shader source and the values the shaders get are
 * the same ones (draw_common.c). Only the making of the window's surface is
 * different from one system to the next.
 *
 * Two frames are in flight. Model data is written straight into memory the card
 * reads, so the part sent again every frame exists once per frame. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#ifdef _WIN32
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#include <vulkan/vulkan.h>
#ifndef _WIN32
#include <SDL.h>
#include <SDL_vulkan.h>
#endif
#include "../draw_common.h"
#include "../replacements.h"
#include "../scenery.h"
#include "../texture_format.h"
#include "../water.h"
#include "vk_renderer.h"
#include "vk_shaders.h"
#include "spans.h"

#define IN_FLIGHT     2
#define MAX_TARGETS   512
#define CAST_BIT      0x40000000u        /* addresses of our own targets: out of the game's memory */
#define MAX_SAMPLERS  64
#define MAX_PIPELINES 4096                 /* a power of two */
#define MAX_SETS      4096                 /* a power of two */
#define QUERIES       64
#define MAX_IMAGES    8                    /* of the window's swapchain */
#define UNIFORM_ROOM  (64u << 20)
#define STAGING_ROOM  (64u << 20)

#define CHECK(call) do { VkResult r_ = (call); if (r_ != VK_SUCCESS) { \
    fprintf(stderr, "[VULKAN] failed %d at line %d\n", (int)r_, __LINE__); s_fail(); } } while (0)

typedef struct { VkBuffer buffer; VkDeviceMemory memory; uint8_t *at; } Buffer;
/* `block`: the shared block holding it, or -1 when the memory is its own. */
typedef struct {
    VkImage image; VkDeviceMemory memory; VkImageView view;
    uint64_t at, size;
    int block;
} Image;

typedef struct {
    VkCommandPool pool;
    VkCommandBuffer cb;
    VkFence fence;
    int submitted;
    VkDescriptorPool descriptors;
    Buffer uniforms, staging;
    uint32_t uniform_used, staging_used;
    Buffer *old_buffers;                    /* freed when the card is done */
    Image *old_images;
    int old_buffer_count, old_buffer_room, old_image_count, old_image_room;
    VkQueryPool occlusion, stamps;
    uint32_t test_of[QUERIES], group_of[QUERIES];
    int queries_used;
} Frame;

static VkInstance instance;
static VkDebugUtilsMessengerEXT messenger;
static VkPhysicalDevice physical;
static VkPhysicalDeviceMemoryProperties memories;
static VkPhysicalDeviceProperties properties;
static VkDevice device;
static VkQueue queue;
static uint32_t family;
static int precise_queries;
static VkRenderPass render_pass;
static VkDescriptorSetLayout set_layout;
static VkPipelineLayout pipeline_layout;
static VkPipelineCache pipeline_cache;
static char cache_file[1024];

static Frame frames[IN_FLIGHT], *now;
static int frame_slot;
static void (*s_fail)(void);
static unsigned scale, s_frame, s_order, complaints, query_group;
static double gpu_ms = -1;
static RendererStats s_stats;
static volatile long answers[CAPTURE_TESTS];    /* pixels + 1; 0: none yet */

typedef struct {
    uint32_t handle, words, length, generation;
    uint32_t program[544], declaration[64];
    VkShaderModule module;
    int broken;
    int world;                  /* places points with the matrix in c96..c99 */
    int lit;                    /* and lights them with c101..c103 */
    int bends;                  /* and picks constants by the vertex: a model with bones */
    int places;                 /* does nothing else to them (vk_hidden.inc) */
} Shader;
static Shader shaders[MAX_SHADERS];
static int shader_count;

typedef struct {
    uint32_t handle, definition[60], generation;
    VkShaderModule module;
} Pixel;
static Pixel pixels_of[MAX_SHADERS], plain_pixel;
static int pixel_count;

typedef struct {
    uint64_t key;
    Image color, depth;
    VkFramebuffer framebuffer;
    VkFramebuffer colour_only;              /* its colour alone, for vk_quad_shadows.inc */
    uint32_t width, height, data;           /* scaled size */
    uint32_t base_width, base_height;       /* the game's */
    uint32_t frame, order;
    double used_ms;                         /* when it was last drawn into or shown (frame_ms) */
    int overwritten;                        /* its memory holds a texture now */
    unsigned sampled;                       /* the last frame it was shown as a texture */
} Target;
static int drawing_a_rider;                 /* a picture of one for a card: CAPTURE_VIEW */
static double clock_ms(void);
static double frame_ms;                     /* when this frame was begun */
static Target targets[MAX_TARGETS], *in_pass;
static int target_count;

/* Where in its list something named by a number was last found. The lists are long and their
 * records large, and every draw looks in all three: too slow one by one. */
#define SEEN_ROOM 1024                      /* a power of two */
static uint16_t shader_seen[SEEN_ROOM], pixel_seen[SEEN_ROOM], target_seen[SEEN_ROOM];

static uint16_t *seen_at(uint16_t *seen, uint32_t number)
{
    return &seen[(number * 2654435761u) >> 22];
}

static int find_shader(uint32_t handle)
{
    uint16_t *seen = seen_at(shader_seen, handle);
    int i;

    if (*seen < shader_count && shaders[*seen].handle == handle)
        return *seen;
    for (i = 0; i < shader_count; i++)
        if (shaders[i].handle == handle) {
            *seen = (uint16_t)i;
            return i;
        }
    return -1;
}

static int find_pixel_shader(uint32_t handle)
{
    uint16_t *seen = seen_at(pixel_seen, handle);
    int i;

    if (*seen < pixel_count && pixels_of[*seen].handle == handle)
        return *seen;
    for (i = 0; i < pixel_count; i++)
        if (pixels_of[i].handle == handle) {
            *seen = (uint16_t)i;
            return i;
        }
    return -1;
}

typedef struct { const uint8_t *data; uint32_t at, bytes, placed; } Blob;
static Blob kept[BLOB_IDS], passing[BLOB_IDS], missing;
static Buffer vertex_buffer, index_buffer;
static uint32_t vertex_kept, vertex_passing, index_kept, index_passing;

typedef struct {
    uint32_t have, version, data, format_word, size_word;
    uint32_t width, height, levels;
    VkFormat format;
    Image image;
} Texture;
static Texture textures[TEXTURE_IDS];
static Image blank;

static struct { Image image; uint32_t width, height, base_width, base_height; } previous;

static struct { uint64_t key; VkSampler sampler; } samplers[MAX_SAMPLERS];
static int sampler_count;

typedef struct {
    uint32_t vs, vs_generation, ps, ps_generation;
    uint32_t depth_test, depth_write, depth_func, cull;
    uint32_t blend, blend_source, blend_dest, blend_op, write, strip;
} PipelineKey;
static struct { PipelineKey key; VkPipeline pipeline; } pipelines[MAX_PIPELINES];
static int pipeline_count;

typedef struct { VkImageView view[4]; VkImageLayout layout[4]; VkSampler sampler[4]; } SetKey;
static struct { SetKey key; VkDescriptorSet set; uint32_t frame; } sets[MAX_SETS];
static uint32_t set_stamp;
static int set_count;

/* What the command buffer has bound, so it is not bound again. */
static struct {
    VkPipeline pipeline;
    uint32_t constants, constants_at, viewport[4], area[4];
    const float *shade;                 /* what their colour was multiplied by */
    int have_constants, have_area;
} bound;

static int test_open, query_active, test_first;

/* the pipeline cache is written once new pipelines stop appearing */
static int cache_stale;
static unsigned cache_changed_at;

/* the window, where there is one */
static int can_present;                     /* the instance and the card can */
static VkSurfaceKHR surface;
static VkSwapchainKHR swapchain;
static VkSurfaceFormatKHR window_format;
static VkPresentModeKHR window_mode;
static VkExtent2D window_size;
static VkImage window_images[MAX_IMAGES];
static VkSemaphore drawn[MAX_IMAGES], free_image_ready;
static uint32_t window_image_count;
static VkCommandPool show_pool;
static VkCommandBuffer show_cb;
static VkFence show_fence;
static int show_pending, window_stale;
static Image panel_image;
static Buffer panel_buffer;
static unsigned panel_width, panel_height;

/* ---- memory, buffers, images ------------------------------------------ */

static uint32_t memory_type(uint32_t allowed, VkMemoryPropertyFlags wanted,
                            VkMemoryPropertyFlags preferred)
{
    uint32_t i, pass;

    for (pass = 0; pass < 2; pass++) {
        VkMemoryPropertyFlags need = wanted | (pass ? 0 : preferred);
        for (i = 0; i < memories.memoryTypeCount; i++)
            if ((allowed >> i & 1) && (memories.memoryTypes[i].propertyFlags & need) == need)
                return i;
    }
    fprintf(stderr, "[VULKAN] no suitable memory\n");
    s_fail();
    return 0;
}

/* Memory the processor writes and the card reads, left mapped. */
static void make_buffer(Buffer *b, VkDeviceSize bytes, VkBufferUsageFlags usage,
                        VkMemoryPropertyFlags preferred)
{
    VkBufferCreateInfo info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryAllocateInfo alloc = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkMemoryRequirements need;
    void *at;

    info.size = bytes;
    info.usage = usage;
    CHECK(vkCreateBuffer(device, &info, NULL, &b->buffer));
    vkGetBufferMemoryRequirements(device, b->buffer, &need);
    alloc.allocationSize = need.size;
    alloc.memoryTypeIndex = memory_type(need.memoryTypeBits,
        VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, preferred);
    CHECK(vkAllocateMemory(device, &alloc, NULL, &b->memory));
    CHECK(vkBindBufferMemory(device, b->buffer, b->memory, 0));
    CHECK(vkMapMemory(device, b->memory, 0, VK_WHOLE_SIZE, 0, &at));
    b->at = at;
}

static void free_buffer(Buffer *b)
{
    vkDestroyBuffer(device, b->buffer, NULL);
    vkFreeMemory(device, b->memory, NULL);
}

/* Drivers limit how many pieces of memory there can be (often 4096), and a long
 * session can load nearly that many textures. So images share large blocks; only
 * a very large one gets memory of its own. Blocks are kept for reuse. */
#define BLOCK_BYTES (64u << 20)
#define BLOCKS_MOST 128

static struct { VkDeviceMemory memory; uint32_t type; Spans spans; } *blocks[BLOCKS_MOST];

static void image_memory(Image *out, const VkMemoryRequirements *need)
{
    VkMemoryAllocateInfo alloc = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    int i;

    alloc.memoryTypeIndex = memory_type(need->memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0);
    out->size = need->size;
    if (need->size <= BLOCK_BYTES / 4)
        for (i = 0; i < BLOCKS_MOST; i++) {
            if (!blocks[i]) {
                blocks[i] = malloc(sizeof *blocks[i]);
                if (!blocks[i])
                    break;
                alloc.allocationSize = BLOCK_BYTES;
                CHECK(vkAllocateMemory(device, &alloc, NULL, &blocks[i]->memory));
                blocks[i]->type = alloc.memoryTypeIndex;
                Spans_Start(&blocks[i]->spans, BLOCK_BYTES);
            }
            if (blocks[i]->type == alloc.memoryTypeIndex
                && Spans_Take(&blocks[i]->spans, need->size, need->alignment, &out->at)) {
                out->memory = blocks[i]->memory;
                out->block = i;
                return;
            }
        }
    alloc.allocationSize = need->size;
    CHECK(vkAllocateMemory(device, &alloc, NULL, &out->memory));
    out->at = 0;
    out->block = -1;
}

static void make_image(Image *out, uint32_t width, uint32_t height, uint32_t levels,
                       VkFormat format, VkImageUsageFlags usage, VkImageAspectFlags aspect)
{
    VkImageCreateInfo info = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkImageViewCreateInfo view = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkMemoryRequirements need;

    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent.width = width;
    info.extent.height = height;
    info.extent.depth = 1;
    info.mipLevels = levels;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.usage = usage;
    CHECK(vkCreateImage(device, &info, NULL, &out->image));
    vkGetImageMemoryRequirements(device, out->image, &need);
    image_memory(out, &need);
    CHECK(vkBindImageMemory(device, out->image, out->memory, out->at));
    view.image = out->image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange.aspectMask = aspect;
    view.subresourceRange.levelCount = levels;
    view.subresourceRange.layerCount = 1;
    CHECK(vkCreateImageView(device, &view, NULL, &out->view));
}

static void free_image(Image *i)
{
    vkDestroyImageView(device, i->view, NULL);
    vkDestroyImage(device, i->image, NULL);
    if (i->block < 0)
        vkFreeMemory(device, i->memory, NULL);
    else
        Spans_Give(&blocks[i->block]->spans, i->at, i->size);
}

static void *grow(void *list, int *room, int count, size_t each)
{
    if (count < *room)
        return list;
    *room = *room ? *room * 2 : 16;
    list = realloc(list, (size_t)*room * each);
    if (!list)
        s_fail();
    return list;
}

static void discard_image(const Image *i)
{
    now->old_images = grow(now->old_images, &now->old_image_room, now->old_image_count,
                           sizeof *i);
    now->old_images[now->old_image_count++] = *i;
}

static void discard_buffer(const Buffer *b)
{
    now->old_buffers = grow(now->old_buffers, &now->old_buffer_room, now->old_buffer_count,
                            sizeof *b);
    now->old_buffers[now->old_buffer_count++] = *b;
}

/* Everything before is finished with before anything after. Plain, and cheap on
 * a desktop card at the few places it is used. */
static void wait_for_earlier(void)
{
    VkMemoryBarrier b = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    vkCmdPipelineBarrier(now->cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &b, 0, NULL, 0, NULL);
}

static void change_layout(VkImage image, VkImageAspectFlags aspect, uint32_t level,
                          uint32_t levels, VkImageLayout from, VkImageLayout to)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange.aspectMask = aspect;
    b.subresourceRange.baseMipLevel = level;
    b.subresourceRange.levelCount = levels;
    b.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(now->cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}

/* ---- passes and the command buffer ------------------------------------ */

static void end_query(void)
{
    if (query_active >= 0) {
        vkCmdEndQuery(now->cb, now->occlusion, (uint32_t)query_active);
        query_active = -1;
    }
}

static void end_pass(void)
{
    if (!in_pass)
        return;
    end_query();
    vkCmdEndRenderPass(now->cb);
    wait_for_earlier();
    in_pass = NULL;
}

static void begin_pass(Target *t)
{
    VkRenderPassBeginInfo info = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };

    if (in_pass == t)
        return;
    end_pass();
    info.renderPass = render_pass;
    info.framebuffer = t->framebuffer;
    info.renderArea.extent.width = t->width;
    info.renderArea.extent.height = t->height;
    vkCmdBeginRenderPass(now->cb, &info, VK_SUBPASS_CONTENTS_INLINE);
    in_pass = t;
    bound.have_area = 0;
}

static void begin_commands(void)
{
    VkCommandBufferBeginInfo info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CHECK(vkResetCommandPool(device, now->pool, 0));
    CHECK(vkBeginCommandBuffer(now->cb, &info));
    memset(&bound, 0, sizeof bound);
    if (index_buffer.buffer)
        vkCmdBindIndexBuffer(now->cb, index_buffer.buffer, 0, VK_INDEX_TYPE_UINT16);
    /* Every picture is its own submission, and nothing else orders it after the one
     * before: they share the screen, the shadow targets and the textures. Without
     * this the card may start a picture while the last is still being drawn, which
     * at the shorter gaps of 120 and 144 a second shows as things jumping about. */
    wait_for_earlier();
}

static void submit(void)
{
    VkSubmitInfo info = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    CHECK(vkEndCommandBuffer(now->cb));
    info.commandBufferCount = 1;
    info.pCommandBuffers = &now->cb;
    CHECK(vkQueueSubmit(queue, 1, &info, now->fence));
    now->submitted = 1;
    {   /* QPR2_VK_SYNC=1 (a test): the card finishes each picture before the next begins */
        static int wait = -1;
        if (wait < 0)
            wait = getenv("QPR2_VK_SYNC") != NULL;
        if (wait)
            CHECK(vkQueueWaitIdle(queue));
    }
}

static void wait_frame(Frame *f)
{
    if (!f->submitted)
        return;
    CHECK(vkWaitForFences(device, 1, &f->fence, VK_TRUE, UINT64_MAX));
    CHECK(vkResetFences(device, 1, &f->fence));
    f->submitted = 0;
}

/* Has the card do everything so far, then carries on with the same frame. */
static void finish_now(void)
{
    int i;

    end_pass();
    submit();
    for (i = 0; i < IN_FLIGHT; i++)
        if (&frames[i] != now && frames[i].submitted)
            CHECK(vkWaitForFences(device, 1, &frames[i].fence, VK_TRUE, UINT64_MAX));
    wait_frame(now);
    begin_commands();
}

/* ---- targets ----------------------------------------------------------- */

static Target *target_of(const CaptureTarget *t)
{
    uint64_t key = (uint64_t)t->color << 32 | t->depth;
    VkFramebufferCreateInfo info = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkClearColorValue black = { { 0, 0, 0, 0 } };
    VkClearDepthStencilValue far_away = { 1.0f, 0 };
    VkImageView views[2];
    Target *r;
    int i;

    uint16_t *seen = seen_at(target_seen, t->color ^ t->depth * 31);

    if (*seen < target_count && targets[*seen].key == key)
        i = *seen;
    else
        for (i = 0; i < target_count; i++)
            if (targets[i].key == key)
                break;
    *seen = (uint16_t)i;
    if (i == MAX_TARGETS) {
        fprintf(stderr, "[VULKAN] too many targets\n");
        s_fail();
    }
    r = &targets[i];
    if (i < target_count) {
        if (r->base_width == t->width && r->base_height == t->height)
            return r;
        finish_now();                       /* the card may still use it */
        vkDestroyFramebuffer(device, r->framebuffer, NULL);
        vkDestroyFramebuffer(device, r->colour_only, NULL);
        r->colour_only = VK_NULL_HANDLE;
        free_image(&r->color);
        free_image(&r->depth);
    } else {
        target_count++;
        memset(r, 0, sizeof *r);
        r->key = key;
    }
    end_pass();
    r->base_width = t->width;
    r->base_height = t->height;
    /* the quads' cast is large as it is */
    r->width = t->width * (t->width > 640 && (t->color & CAST_BIT) && scale > 2 ? 2 : scale);
    r->height = t->height * (t->width > 640 && (t->color & CAST_BIT) && scale > 2 ? 2 : scale);
    r->data = t->color;
    make_image(&r->color, r->width, r->height, 1, VK_FORMAT_R8G8B8A8_UNORM,
               VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT
               | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
               VK_IMAGE_ASPECT_COLOR_BIT);
    make_image(&r->depth, r->width, r->height, 1, VK_FORMAT_D32_SFLOAT,
               VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT
               | VK_IMAGE_USAGE_SAMPLED_BIT,         /* the atmosphere pass reads it */
               VK_IMAGE_ASPECT_DEPTH_BIT);
    change_layout(r->color.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                  VK_IMAGE_LAYOUT_GENERAL);
    vkCmdClearColorImage(now->cb, r->color.image, VK_IMAGE_LAYOUT_GENERAL, &black, 1, &range);
    change_layout(r->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    range.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    vkCmdClearDepthStencilImage(now->cb, r->depth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                &far_away, 1, &range);
    change_layout(r->depth.image, VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                  VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    views[0] = r->color.view;
    views[1] = r->depth.view;
    info.renderPass = render_pass;
    info.attachmentCount = 2;
    info.pAttachments = views;
    info.width = r->width;
    info.height = r->height;
    info.layers = 1;
    CHECK(vkCreateFramebuffer(device, &info, NULL, &r->framebuffer));
    return r;
}

/* QPR2_FRAME_LOG=1: what small frames (a loading screen's) draw and where. */
static struct { char line[4][160]; int draws, clears, missing, screens, count; uint32_t colour[4]; unsigned width[4]; } dbg;

/* QPR2_VK_SKIP=<words>: leaves out one kind of draw, to find which one makes a
 * wrong-looking spot. The launcher's Advanced page sets QPR2_VK_SKIP_<WORD>=1
 * for each word, or list them comma separated in QPR2_VK_SKIP.
 *   add       blended draws that add light to what is there
 *   blend     every blended draw
 *   nodepth   draws without a depth test
 *   nowrite   draws that do not write depth
 *   adddepth  added light that is depth tested (part of the world)
 *   addflat   added light with no depth test (drawn over the picture)
 *   addone    added light, source factor one (additive sprites, glow)
 *   addalpha  added light, source factor alpha
 *   addother  added light, any other source factor (for example one minus destination alpha)
 * QPR2_VK_ADDLOG=1 lists, every 5 s, the kinds of added-light draw and how many. */
/* QPR2_VK_ADDLOG=1: draws that use the picture's alpha as a mask: a blend factor that reads the
 * alpha already in the picture (4 destination alpha, 5 one minus it), or a colour write mask that
 * writes alpha apart from the colours. Printed with the added light every 3000 draws. */
static void alpha_log(const CaptureDraw *d)
{
    static struct { uint32_t key[9]; unsigned draws, biggest; } kinds[48];
    static int used;
    static unsigned long long last;
    uint32_t src = d->blend_source, dst = d->blend_dest;
    int reads = d->blend && (src == 0x304 || src == 0x305 || dst == 0x304 || dst == 0x305);
    int apart = (d->color_write & 0x01000000) && (d->color_write & 0x00010101) != 0x00010101;
    int only = d->color_write == 0x01000000;
    uint32_t key[9] = { d->blend ? src : 0, d->blend ? dst : 0, d->color_write, d->depth_test, d->depth_write,
                        d->pixel_shader, d->vertex_shader, d->texture[0], d->alpha_test };
    int i;

    if (reads || apart || only) {
        for (i = 0; i < used && memcmp(kinds[i].key, key, sizeof key); i++)
            ;
        if (i == used && used < 48) {
            memcpy(kinds[used].key, key, sizeof key);
            kinds[used].draws = kinds[used].biggest = 0;
            used++;
        }
        if (i < used) {
            kinds[i].draws++;
            if (d->count > kinds[i].biggest)
                kinds[i].biggest = d->count;
        }
    }
    if (++last % 3000 == 0 && used) {
        fprintf(stderr, "[ALPHALOG] draws using picture alpha as a mask (per 3000 draws):\n");
        for (i = 0; i < used; i++)
            fprintf(stderr, "[ALPHALOG]  blend %X/%X write %08X depth %u/%u alpha test %u ps %u vs %u tex %u: %u draws, largest %u\n",
                    kinds[i].key[0], kinds[i].key[1], kinds[i].key[2], kinds[i].key[3], kinds[i].key[4], kinds[i].key[8],
                    kinds[i].key[5], kinds[i].key[6], kinds[i].key[7], kinds[i].draws, kinds[i].biggest);
        used = 0;
    }
}

static int is_added(const CaptureDraw *d)
{
    return d->blend && d->blend_dest != 0 && d->blend_dest != 0x303 && d->blend_dest != 0x301
        && d->blend_dest != 0x305 && d->blend_dest != 0x307;
}

/* QPR2_VK_ADDLOG also counts how draws set the colour write mask, for alpha. */
static void write_log(const CaptureDraw *d)
{
    static struct { uint32_t mask, blend, test; unsigned n; } seen[24];
    static int used;
    static unsigned long long count;
    int i;

    for (i = 0; i < used && !(seen[i].mask == d->color_write && seen[i].blend == (uint32_t)!!d->blend
                              && seen[i].test == (uint32_t)!!d->alpha_test); i++)
        ;
    if (i == used && used < 24) {
        seen[used].mask = d->color_write;
        seen[used].blend = !!d->blend;
        seen[used].test = !!d->alpha_test;
        seen[used++].n = 0;
    }
    if (i < used)
        seen[i].n++;
    if (++count % 6000 == 0) {
        for (i = 0; i < used; i++)
            fprintf(stderr, "[WRITELOG] colour write %08X blend %u alpha test %u: %u draws\n",
                    seen[i].mask, seen[i].blend, seen[i].test, seen[i].n);
        used = 0;
    }
}

static void add_log(const CaptureDraw *d)
{
    static struct { uint32_t key[8]; unsigned draws, biggest; } kinds[48];
    static int used;
    static unsigned long long last;
    uint32_t key[8] = { d->blend_source, d->blend_dest, d->depth_test, d->depth_write,
                        d->pixel_shader, d->vertex_shader, d->texture[0], 0 };
    int i;

    if (is_added(d)) {
        for (i = 0; i < used && memcmp(kinds[i].key, key, sizeof key); i++)
            ;
        if (i == used && used < 48) {
            memcpy(kinds[used].key, key, sizeof key);
            kinds[used++].draws = 0;
        }
        if (i < used) {
            kinds[i].draws++;
            if (d->count > kinds[i].biggest)
                kinds[i].biggest = d->count;
        }
    }
    if (++last % 3000 == 0 && used) {
        fprintf(stderr, "[ADDLOG] kinds of added light drawn (per 3000 draws):\n");
        for (i = 0; i < used; i++) {
            uint32_t id = kinds[i].key[6];
            const Texture *tx = id && id < TEXTURE_IDS ? &textures[id] : NULL;
            char about[120] = "no texture";
            if (tx && tx->have) {
                TextureInfo info = Texture_Describe(tx->format_word, tx->size_word);
                int k, from_target = 0;
                for (k = 0; k < target_count; k++)
                    from_target |= targets[k].data == tx->data && targets[k].base_width == info.width
                                   && targets[k].base_height == info.height;
                snprintf(about, sizeof about, "%ux%u format %u%s%s%s", info.width, info.height, info.format,
                         info.linear ? " linear" : "", from_target ? " IS A RENDER TARGET" : "",
                         info.linear && previous.image.view && info.width == previous.base_width
                             && info.height == previous.base_height ? " SAME SIZE AS SCREEN" : "");
            } else if (tx) {
                snprintf(about, sizeof about, "not loaded");
            }
            fprintf(stderr, "[ADDLOG]  src %X dst %X depth test %u write %u ps %u vs %u tex %u (%s): %u draws, largest %u vertices\n",
                    kinds[i].key[0], kinds[i].key[1], kinds[i].key[2], kinds[i].key[3],
                    kinds[i].key[4], kinds[i].key[5], id, about, kinds[i].draws, kinds[i].biggest);
        }
        used = 0;
    }
}

/* `word` as a whole comma separated item of `list` */
static int has_word(const char *list, const char *word)
{
    size_t n = strlen(word);
    while (list && *list) {
        const char *end = strchr(list, ',');
        size_t len = end ? (size_t)(end - list) : strlen(list);
        if (len == n && !strncmp(list, word, n))
            return 1;
        list = end ? end + 1 : NULL;
    }
    return 0;
}

static int skip_kind(const CaptureDraw *d)
{
    static int words = -1, log = 0;
    static const char *const each[] = { "ADD", "BLEND", "NODEPTH", "NOWRITE", "ADDDEPTH", "ADDFLAT",
                                        "ADDONE", "ADDALPHA", "ADDOTHER" };
    static const char *const word[] = { "add", "blend", "nodepth", "nowrite", "adddepth", "addflat",
                                        "addone", "addalpha", "addother" };
    enum { ADD = 1, BLEND = 2, NODEPTH = 4, NOWRITE = 8, ADDDEPTH = 16, ADDFLAT = 32, ADDONE = 64,
           ADDALPHA = 128, ADDOTHER = 256 };

    if (words < 0) {
        const char *text = getenv("QPR2_VK_SKIP"), *l = getenv("QPR2_VK_ADDLOG");
        int i;

        words = 0;
        log = l && *l == '1';
        for (i = 0; i < 9; i++) {
            char name[32];
            const char *on;
            snprintf(name, sizeof name, "QPR2_VK_SKIP_%s", each[i]);
            on = getenv(name);
            if ((on && *on == '1') || has_word(text, word[i]))
                words |= 1 << i;
        }
        if (words)
            fprintf(stderr, "[VULKAN] leaving out draws: mask %d (add=1 blend=2 nodepth=4 nowrite=8 "
                            "adddepth=16 addflat=32 addone=64 addalpha=128 addother=256)\n", words);
        if (log)
            fprintf(stderr, "[VULKAN] listing added-light draws (QPR2_VK_ADDLOG)\n");
    }
    if (log) {
        add_log(d);
        alpha_log(d);
        write_log(d);
    }
    if (!words)
        return 0;
    if (d->blend && (words & BLEND))
        return 1;
    if (is_added(d)) {
        if (words & ADD)
            return 1;
        if ((words & ADDDEPTH) && d->depth_test)
            return 1;
        if ((words & ADDFLAT) && !d->depth_test)
            return 1;
        if ((words & ADDONE) && (d->blend_source == 1 || d->blend_source == 0))
            return 1;
        if ((words & ADDALPHA) && d->blend_source == 0x302)
            return 1;
        if ((words & ADDOTHER) && d->blend_source != 0 && d->blend_source != 1 && d->blend_source != 0x302)
            return 1;
    }
    if (!d->depth_test && (words & NODEPTH))
        return 1;
    if (!d->depth_write && (words & NOWRITE))
        return 1;
    return 0;
}

/* QPR2_VK_DEPTHLOG=1: for every kind of model drawn (vertex count, first texture),
 * the nearest and farthest camera depth it was drawn at and how often. A part
 * that stops at a shorter depth than the rest of its vehicle is being left out
 * at a distance. The depth is the w of the model's origin (constants 96 to 99). */
static void depth_log(const CaptureDraw *d, const float (*k)[4])
{
    typedef struct { uint32_t key[3]; float nearest, farthest; unsigned draws, bins[6]; } DepthKind;
    static DepthKind kinds[600];
    static int used;
    static unsigned long long count;
    uint32_t key[3] = { d->count, d->texture[0], d->vertex_shader };
    float depth = k[99][3];
    int i;

    for (i = 0; i < used && memcmp(kinds[i].key, key, sizeof key); i++)
        ;
    if (i == used && used < 600) {
        memcpy(kinds[used].key, key, sizeof key);
        kinds[used].nearest = 1e9f;
        kinds[used].farthest = -1e9f;
        memset(kinds[used].bins, 0, sizeof kinds[used].bins);
        kinds[used++].draws = 0;
    }
    if (i < used && depth > 0.0f) {
        kinds[i].draws++;
        kinds[i].bins[depth < 10 ? 0 : depth < 20 ? 1 : depth < 40 ? 2 : depth < 80 ? 3 : depth < 160 ? 4 : 5]++;
        if (depth < kinds[i].nearest)
            kinds[i].nearest = depth;
        if (depth > kinds[i].farthest)
            kinds[i].farthest = depth;
    }
    if (++count % 120000 == 0) {
        int a, b;
        fprintf(stderr, "[DEPTHLOG] model kinds drawn so far, by farthest depth (vertices tex vs: near far draws; "
                        "draws under 10, 20, 40, 80, 160 and farther)\n");
        for (a = 0; a < used; a++)
            for (b = a + 1; b < used; b++)
                if (kinds[b].farthest < kinds[a].farthest) {
                    DepthKind swap = kinds[a];
                    kinds[a] = kinds[b];
                    kinds[b] = swap;
                }
        for (a = 0; a < used; a++)
            if (kinds[a].draws >= 30)
                fprintf(stderr, "[DEPTHLOG] %5u v tex %4u vs %9u: %7.1f %7.1f %6u | %u %u %u %u %u %u\n",
                        kinds[a].key[0], kinds[a].key[1], kinds[a].key[2], kinds[a].nearest, kinds[a].farthest,
                        kinds[a].draws, kinds[a].bins[0], kinds[a].bins[1], kinds[a].bins[2],
                        kinds[a].bins[3], kinds[a].bins[4], kinds[a].bins[5]);
    }
}

static int frame_log(void)
{
    static int on = -1;

    if (on < 0)
        on = getenv("QPR2_FRAME_LOG") != NULL;
    return on;
}

static Target *use_target(const CaptureTarget *t)
{
    Target *target;
    int k;

    for (k = 0; k < dbg.count && dbg.colour[k] != t->color; k++)
        ;
    if (k == dbg.count && k < 4) {
        dbg.colour[k] = t->color;
        dbg.width[k] = t->width;
        dbg.count++;
    }

    if (!t->width || !t->height || t->width > 4096 || t->height > 4096)
        return NULL;
    target = target_of(t);
    target->frame = s_frame;
    target->used_ms = frame_ms;
    target->overwritten = 0;
    target->order = ++s_order;
    return target;
}

static Target *screen_target(void)
{
    static Target *last;
    Target *best = NULL;
    int i;

    for (i = 0; i < target_count; i++) {
        Target *r = &targets[i];
        if (r->frame != s_frame || (r->data & CAST_BIT))
            continue;
        if (!best || r->width * r->height > best->width * best->height
            || (r->width * r->height == best->width * best->height && r->order > best->order))
            best = r;
    }
    if (best)
        last = best;
    return last;
}

/* The last finished picture of the screen, which the game samples for effects. */
static void keep_screen(void)
{
    Target *r = screen_target();
    VkImageCopy copy;

    if (!r)
        return;
    if (previous.width != r->width || previous.height != r->height) {
        if (previous.image.image)
            discard_image(&previous.image);
        previous.width = r->width;
        previous.height = r->height;
        make_image(&previous.image, r->width, r->height, 1, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                   VK_IMAGE_ASPECT_COLOR_BIT);
        change_layout(previous.image.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                      VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    }
    previous.base_width = r->base_width;
    previous.base_height = r->base_height;
    memset(&copy, 0, sizeof copy);
    copy.srcSubresource.aspectMask = copy.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = copy.dstSubresource.layerCount = 1;
    copy.extent.width = r->width;
    copy.extent.height = r->height;
    copy.extent.depth = 1;
    wait_for_earlier();
    vkCmdCopyImage(now->cb, r->color.image, VK_IMAGE_LAYOUT_GENERAL, previous.image.image,
                   VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    wait_for_earlier();
}

/* ---- the picture laid over the next one ----
 * In a boost the game lays the last finished picture over the whole screen as a see-through sheet, for a blur. That
 * picture has the display on it, so the display was seen twice. The sheet is given the scene instead, copied as the display
 * begins (or as the sheet is drawn, if the picture before had none). */
static struct {
    Image image;
    uint32_t width, height;
    struct { uint32_t area[4], frame; } part[4];    /* the views in it: split screen has several */
} scenes[2];                                        /* this frame's and the last one's */
static uint32_t sheet_area[4];
static Target *sheet_on;                            /* a sheet was laid, and the scene is still to be copied */

/* Drawn flat on the screen: placed by a matrix without perspective, so not a thing of the track. */
static int is_flat(const CaptureDraw *d, const float (*constants)[4])
{
    const float *w = constants[99];
    return d->target.width == 640 && d->target.height == 480
           && w[0] * w[0] + w[1] * w[1] + w[2] * w[2] < 1e-6f && w[3] != 0;
}

static void copy_scene(int which, Target *r, const uint32_t area[4])
{
    VkImageCopy copy;
    int i, slot = 0;

    end_pass();
    if (scenes[which].width != r->width || scenes[which].height != r->height) {
        if (scenes[which].image.image)
            discard_image(&scenes[which].image);
        memset(&scenes[which], 0, sizeof scenes[which]);
        scenes[which].width = r->width;
        scenes[which].height = r->height;
        make_image(&scenes[which].image, r->width, r->height, 1, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        change_layout(scenes[which].image.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                      VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL);
    }
    memset(&copy, 0, sizeof copy);
    copy.srcSubresource.aspectMask = copy.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.srcSubresource.layerCount = copy.dstSubresource.layerCount = 1;
    copy.srcOffset.x = copy.dstOffset.x = (int32_t)(area[0] * r->width / 640);
    copy.srcOffset.y = copy.dstOffset.y = (int32_t)(area[1] * r->height / 480);
    copy.extent.width = area[2] * r->width / 640;
    copy.extent.height = area[3] * r->height / 480;
    copy.extent.depth = 1;
    wait_for_earlier();
    vkCmdCopyImage(now->cb, r->color.image, VK_IMAGE_LAYOUT_GENERAL, scenes[which].image.image,
                   VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    wait_for_earlier();
    for (i = 0; i < 4; i++) {
        if (!memcmp(scenes[which].part[i].area, area, sizeof scenes[which].part[i].area)) {
            slot = i;
            break;
        }
        if (scenes[which].part[i].frame < scenes[which].part[slot].frame)
            slot = i;
    }
    memcpy(scenes[which].part[slot].area, area, sizeof scenes[which].part[slot].area);
    scenes[which].part[slot].frame = s_frame;
}

/* What the sheet `d` shows. */
static VkImageView scene_for(const CaptureDraw *d, Target *target)
{
    int which = (s_frame - 1) & 1, i;
    uint32_t area[4];

    Draw_Area(&d->target, d->viewport, area);
    memcpy(sheet_area, area, sizeof area);
    sheet_on = target;
    for (i = 0; i < 4; i++)         /* the frame before's, or this one's if that had none */
        if (scenes[which].width == target->width && scenes[which].height == target->height && scenes[which].part[i].frame
            && s_frame - scenes[which].part[i].frame < 2 && !memcmp(scenes[which].part[i].area, area, sizeof area))
            return scenes[which].image.view;
    copy_scene(which, target, area);
    return scenes[which].image.view;
}

/* The first draw after a sheet that is on the screen too, or the end of the frame: the scene is finished. */
static void scene_done(void)
{
    Target *r = sheet_on;

    sheet_on = NULL;
    if (r)
        copy_scene(s_frame & 1, r, sheet_area);
}

/* ---- model data and textures ------------------------------------------ */

static Blob *blob_of(uint32_t id)
{
    uint32_t n = id & ~BLOB_PASSING;
    if (!id || n >= BLOB_IDS)
        return &missing;
    return id & BLOB_PASSING ? &passing[n] : &kept[n];
}

static void take_blob(const CaptureBlob *head, uint32_t bytes)
{
    Blob *b = blob_of(head->id);
    int passes = !!(head->id & BLOB_PASSING);
    uint32_t room, *used, start;
    Buffer *buffer;

    if (b == &missing)
        return;
    b->data = (const uint8_t *)(head + 1);
    b->bytes = bytes;
    if (head->kind == BLOB_DATA) {
        b->placed = 1;
        return;
    }
    if (!passes && b->placed)
        return;
    if (head->kind == BLOB_VERTICES) {
        buffer = &vertex_buffer;
        used = passes ? &vertex_passing : &vertex_kept;
        room = passes ? VERTEX_PASSING : VERTEX_KEPT;
        start = passes ? frame_slot * VERTEX_PASSING : IN_FLIGHT * VERTEX_PASSING;
    } else {
        buffer = &index_buffer;
        used = passes ? &index_passing : &index_kept;
        room = passes ? INDEX_PASSING : INDEX_KEPT;
        start = passes ? frame_slot * INDEX_PASSING : IN_FLIGHT * INDEX_PASSING;
    }
    b->placed = 0;
    if (*used + ((bytes + 15) & ~15u) > room)
        return;                         /* draws using it are skipped */
    b->at = start + *used;
    *used += (bytes + 15) & ~15u;
    memcpy(buffer->at + b->at, b->data, bytes);
    s_stats.uploads++;
    s_stats.upload_bytes += bytes;
    b->placed = 1;
}

/* Room for `bytes` on their way to an image. */
static VkBuffer stage(const void *data, uint32_t bytes, VkDeviceSize *at)
{
    uint32_t used = (now->staging_used + 15) & ~15u;
    Buffer extra;

    if (used + bytes <= STAGING_ROOM) {
        memcpy(now->staging.at + used, data, bytes);
        now->staging_used = used + bytes;
        *at = used;
        return now->staging.buffer;
    }
    make_buffer(&extra, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0);
    memcpy(extra.at, data, bytes);
    discard_buffer(&extra);
    *at = 0;
    return extra.buffer;
}

static void fill_level0(VkImage image, uint32_t width, uint32_t height, const void *pixels,
                        uint32_t each)     /* bytes in a pixel */
{
    VkBufferImageCopy copy;
    VkBuffer from;

    memset(&copy, 0, sizeof copy);
    from = stage(pixels, width * height * each, &copy.bufferOffset);
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = width;
    copy.imageExtent.height = height;
    copy.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(now->cb, from, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
}

/* A texture with all its smaller sizes, each halved from the one above. */
static void set_texture(Texture *t, uint32_t width, uint32_t height, VkFormat format,
                        const uint32_t *pixels)
{
    uint32_t level, w = width, h = height;

    end_pass();
    if (!t->image.image || t->width != width || t->height != height || t->format != format) {
        if (t->image.image)
            discard_image(&t->image);
        t->width = width;
        t->height = height;
        t->format = format;
        for (t->levels = 1; (width | height) >> t->levels; t->levels++)
            ;
        make_image(&t->image, width, height, t->levels, format,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                   | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    }
    change_layout(t->image.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, t->levels,
                  VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    fill_level0(t->image.image, width, height, pixels, format == VK_FORMAT_R8_UNORM ? 1 : 4);
    for (level = 1; level < t->levels; level++) {
        VkImageBlit blit;
        memset(&blit, 0, sizeof blit);
        change_layout(t->image.image, VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 1,
                      VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        blit.srcSubresource.aspectMask = blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        blit.srcSubresource.layerCount = blit.dstSubresource.layerCount = 1;
        blit.srcSubresource.mipLevel = level - 1;
        blit.dstSubresource.mipLevel = level;
        blit.srcOffsets[1].x = (int32_t)w;
        blit.srcOffsets[1].y = (int32_t)h;
        blit.srcOffsets[1].z = 1;
        w = w > 1 ? w / 2 : 1;
        h = h > 1 ? h / 2 : 1;
        blit.dstOffsets[1].x = (int32_t)w;
        blit.dstOffsets[1].y = (int32_t)h;
        blit.dstOffsets[1].z = 1;
        vkCmdBlitImage(now->cb, t->image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       t->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit,
                       VK_FILTER_LINEAR);
    }
    if (t->levels > 1)
        change_layout(t->image.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, t->levels - 1,
                      VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    change_layout(t->image.image, VK_IMAGE_ASPECT_COLOR_BIT, t->levels - 1, 1,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

static void take_texture(const CaptureTexture *r)
{
    static uint32_t *decoded;
    static size_t decoded_room;
    Texture *t;
    TextureInfo info;
    const Blob *source, *palette;
    const uint32_t *own;
    unsigned width, height;
    size_t need;

    if (r->id >= TEXTURE_IDS)
        return;
    t = &textures[r->id];
    if (t->have && t->version == r->version && t->data == r->data
        && t->format_word == r->format_word && t->size_word == r->size_word)
        return;
    /* The game has put something else where a picture it drew earlier was (a
     * race's TV screen, then a menu's picture): show the new contents. The time is looked at too:
     * at 144 pictures a second, eight are not four of the game's frames, and a quad's shadow whose
     * turn to be drawn was yet to come showed what its memory had held before. */
    for (need = 0; need < (size_t)target_count; need++)
        if (targets[need].data == r->data && s_frame - targets[need].frame > 8
            && s_frame - targets[need].sampled > 8 && frame_ms - targets[need].used_ms > 130) {
            /* A texture of nothing but zeros is where the card drew a picture for
             * the game to use (a loading screen's panels): that picture stays. */
            const Blob *b = blob_of(r->pixel_blob);
            unsigned nonzero = 0, j;
            for (j = 0; b->data && j < b->bytes && j < 4096; j++)
                nonzero += b->data[j] != 0;
            if (nonzero)
                targets[need].overwritten = 1;
        }
    t->have = 0;
    source = blob_of(r->pixel_blob);
    if (!source->data)
        return;
    info = Texture_Describe(r->format_word, r->size_word);
    if ((info.format == 0x0C || info.format == 0x0E || info.format == 0x0F)
        && Replacements_Find(source->data, source->bytes, &width, &height, &own)) {
        set_texture(t, width, height, VK_FORMAT_B8G8R8A8_UNORM, own);
    } else {
        need = (size_t)info.width * info.height * 4;
        if (need > decoded_room) {
            free(decoded);
            decoded = malloc(need);
            decoded_room = decoded ? need : 0;
        }
        palette = r->palette_blob ? blob_of(r->palette_blob) : NULL;
        if (!decoded || !Texture_Decode(&info, source->data,
                                        palette ? (const uint32_t *)palette->data : NULL, decoded)) {
            fprintf(stderr, "[VULKAN] texture format %02X %ux%u not handled\n",
                    info.format, info.width, info.height);
            return;
        }
        set_texture(t, info.width, info.height, VK_FORMAT_R8G8B8A8_UNORM, decoded);
    }
    t->have = 1;
    t->version = r->version;
    t->data = r->data;
    t->format_word = r->format_word;
    t->size_word = r->size_word;
    s_stats.textures_made++;
}

/* What a draw samples; the rules are renderer.c's texture_of. */
static void texture_of(uint32_t id, const Target *drawing_into, float *uv, VkImageView *view,
                       VkImageLayout *layout)
{
    const Texture *t = id && id < TEXTURE_IDS ? &textures[id] : NULL;
    TextureInfo info;
    Target *last = NULL;
    int i, screen;

    uv[0] = uv[1] = 1;
    uv[2] = uv[3] = 0;
    *view = blank.view;
    *layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    if (!t || !t->have) {
        dbg.missing += id != 0;
        return;
    }
    info = Texture_Describe(t->format_word, t->size_word);
    if (info.linear) {                          /* coordinates count texels */
        uv[0] = 1.0f / info.width;
        uv[1] = 1.0f / info.height;
    }
    uv[2] = 1;
    screen = info.linear && previous.image.view && info.width == previous.base_width
                 && info.height == previous.base_height;
    static int no_targets = -1;
    if (no_targets < 0)
        no_targets = getenv("QPR2_NO_TARGET_TEXTURES") != NULL;
    /* Several pictures can have been drawn at one address: a race leaves one there
     * (with another depth buffer or size) and the menu later draws its rider or
     * ATV over the same memory. The one drawn last is what is there now. */
    for (i = 0; i < target_count && !no_targets; i++)
        if (targets[i].data == t->data && &targets[i] != drawing_into && !targets[i].overwritten
            && targets[i].base_width == info.width && targets[i].base_height == info.height
            && (!screen || targets[i].frame == s_frame) && (!last || targets[i].order > last->order))
            last = &targets[i];
    if (last) {
        last->sampled = s_frame;
        last->used_ms = frame_ms;
        *view = last->color.view;
        *layout = VK_IMAGE_LAYOUT_GENERAL;
        return;
    }
    if (screen) {
        dbg.screens++;
        *view = previous.image.view;
        *layout = VK_IMAGE_LAYOUT_GENERAL;
    } else {
        *view = t->image.view;
    }
}

/* ---- shaders, samplers, pipelines, descriptor sets --------------------- */

static void take_shader(const CaptureShader *r)
{
    const uint32_t *program = (const uint32_t *)(r + 1), *declaration = program + r->program_words;
    Shader *s;
    int i;

    if (r->program_words > 544 || r->declaration_words > 64)
        return;
    for (i = 0; i < shader_count; i++)
        if (shaders[i].handle == r->handle)
            break;
    if (i == MAX_SHADERS)
        return;                         /* its draws are left out, and counted: tell_left_out */
    s = &shaders[i];
    if (i == shader_count) {
        shader_count++;
    } else {
        if (s->words == r->program_words && s->length == r->declaration_words
            && !memcmp(s->program, program, 4 * s->words)
            && !memcmp(s->declaration, declaration, 4 * s->length))
            return;
        if (s->module)
            vkDestroyShaderModule(device, s->module, NULL);   /* pipelines keep their own */
        s->generation++;
    }
    s->handle = r->handle;
    s->words = r->program_words;
    s->length = r->declaration_words;
    memcpy(s->program, program, 4 * s->words);
    memcpy(s->declaration, declaration, 4 * s->length);
    s->module = VK_NULL_HANDLE;
    s->broken = 0;
}

static void take_pixel_shader(const CapturePixelShader *r)
{
    Pixel *p;
    int i;

    for (i = 0; i < pixel_count; i++)
        if (pixels_of[i].handle == r->handle)
            break;
    if (i == MAX_SHADERS)
        return;
    p = &pixels_of[i];
    if (i == pixel_count) {
        pixel_count++;
    } else {
        if (!memcmp(p->definition, r->definition, sizeof r->definition))
            return;
        if (p->module)
            vkDestroyShaderModule(device, p->module, NULL);
        p->generation++;
    }
    p->handle = r->handle;
    memcpy(p->definition, r->definition, sizeof r->definition);
    p->module = VK_NULL_HANDLE;
}

/* A shader or pipeline made in the middle of a race stalls that frame, so the
 * slow ones are logged. */
static double clock_ms(void)
{
    struct timespec t;
    timespec_get(&t, TIME_UTC);
    return t.tv_sec * 1000.0 + t.tv_nsec / 1e6;
}

static void note_slow(const char *what, double since)
{
    double ms = clock_ms() - since;
    if (ms > 4)
        fprintf(stderr, "[VULKAN] making a %s took %.1f ms (frame %u)\n", what, ms, (unsigned)s_frame);
}

static VkShaderModule make_module(const char *code, int pixel)
{
    VkShaderModuleCreateInfo info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    VkShaderModule module = VK_NULL_HANDLE;
    size_t bytes;
    double since = clock_ms();
    uint32_t *words = VkShaders_Build(code, pixel, &bytes);

    note_slow("shader", since);
    if (!words)
        return VK_NULL_HANDLE;
    info.codeSize = bytes;
    info.pCode = words;
    CHECK(vkCreateShaderModule(device, &info, NULL, &module));
    free(words);
    return module;
}

/* Anisotropic filtering (QPR2_ANISO = 2, 4, 8 or 16): textures stay sharp on
 * ground seen at a slant. Zero when off or the card cannot do it. */
static float anisotropy;

static VkSampler sampler_of(const uint32_t *stage_state)
{
    uint64_t key = (uint64_t)stage_state[0] << 32 | stage_state[1];
    VkSamplerCreateInfo info = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    VkSamplerAddressMode mode[2];
    int i;

    for (i = 0; i < sampler_count; i++)
        if (samplers[i].key == key)
            return samplers[i].sampler;
    if (sampler_count == MAX_SAMPLERS)
        return samplers[0].sampler;
    for (i = 0; i < 2; i++)
        mode[i] = stage_state[i] == 1 ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                : stage_state[i] == 2 ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT
                : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.magFilter = info.minFilter = VK_FILTER_LINEAR;
    info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    info.addressModeU = mode[0];
    info.addressModeV = mode[1];
    info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    info.maxLod = VK_LOD_CLAMP_NONE;
    if (anisotropy > 1.0f) {
        info.anisotropyEnable = VK_TRUE;
        info.maxAnisotropy = anisotropy;
    }
    samplers[sampler_count].key = key;
    CHECK(vkCreateSampler(device, &info, NULL, &samplers[sampler_count].sampler));
    return samplers[sampler_count++].sampler;
}

static VkBlendFactor blend_factor(uint32_t xbox, int alpha)
{
    switch (xbox) {
    case 0:     return VK_BLEND_FACTOR_ZERO;
    case 0x300: return alpha ? VK_BLEND_FACTOR_SRC_ALPHA : VK_BLEND_FACTOR_SRC_COLOR;
    case 0x301: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
    case 0x302: return VK_BLEND_FACTOR_SRC_ALPHA;
    case 0x303: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    case 0x304: return VK_BLEND_FACTOR_DST_ALPHA;
    case 0x305: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
    case 0x306: return alpha ? VK_BLEND_FACTOR_DST_ALPHA : VK_BLEND_FACTOR_DST_COLOR;
    case 0x307: return alpha ? VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA : VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
    default:    return VK_BLEND_FACTOR_ONE;
    }
}

static uint64_t hash_of(const void *data, size_t bytes)
{
    const uint8_t *p = data;
    uint64_t hash = 14695981039346656037ull;
    while (bytes--)
        hash = (hash ^ *p++) * 1099511628211ull;
    return hash;
}

static VkPipeline make_pipeline(const PipelineKey *k, VkShaderModule vs, VkShaderModule ps)
{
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
    VkPipeline pipeline;
    int i;

    memset(stages, 0, sizeof stages);
    for (i = 0; i < 2; i++) {
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = i ? ps : vs;
        stages[i].pName = "main";
    }
    assembly.topology = k->strip ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP
                                 : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    assembly.primitiveRestartEnable = k->strip;     /* index FFFF, as Direct3D does */
    viewport.viewportCount = viewport.scissorCount = 1;
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = k->cull == 0x901 ? VK_CULL_MODE_BACK_BIT
                    : k->cull == 0x900 ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
    raster.lineWidth = 1;
    samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    depth.depthTestEnable = k->depth_test;
    depth.depthWriteEnable = k->depth_write;
    depth.depthCompareOp = (VkCompareOp)k->depth_func;
    memset(&attachment, 0, sizeof attachment);
    attachment.blendEnable = k->blend;
    attachment.srcColorBlendFactor = blend_factor(k->blend_source, 0);
    attachment.dstColorBlendFactor = blend_factor(k->blend_dest, 0);
    attachment.srcAlphaBlendFactor = blend_factor(k->blend_source, 1);
    attachment.dstAlphaBlendFactor = blend_factor(k->blend_dest, 1);
    attachment.colorBlendOp = attachment.alphaBlendOp = (VkBlendOp)k->blend_op;
    attachment.colorWriteMask = k->write;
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
    info.layout = pipeline_layout;
    info.renderPass = render_pass;
    CHECK(vkCreateGraphicsPipelines(device, pipeline_cache, 1, &info, NULL, &pipeline));
    return pipeline;
}

static VkPipeline pipeline_of(const CaptureDraw *d, int vs_index, int ps_index)
{
    const Shader *vs = &shaders[vs_index];
    const Pixel *ps = ps_index < 0 ? &plain_pixel : &pixels_of[ps_index];
    PipelineKey k;
    uint32_t i;

    memset(&k, 0, sizeof k);
    k.vs = (uint32_t)vs_index;
    k.vs_generation = vs->generation;
    k.ps = (uint32_t)(ps_index + 1);
    k.ps_generation = ps->generation;
    k.depth_test = !!d->depth_test;
    k.depth_write = !!d->depth_write;
    k.depth_func = d->depth_func >= 0x200 && d->depth_func <= 0x207 ? d->depth_func - 0x200 : 3;
    k.cull = d->cull;
    k.blend = !!d->blend;
    k.blend_source = d->blend ? d->blend_source : 1;
    k.blend_dest = d->blend ? d->blend_dest : 0;
    k.blend_op = d->blend_op == 0x800A ? VK_BLEND_OP_SUBTRACT
               : d->blend_op == 0x800B ? VK_BLEND_OP_REVERSE_SUBTRACT
               : d->blend_op == 0x8007 ? VK_BLEND_OP_MIN
               : d->blend_op == 0x8008 ? VK_BLEND_OP_MAX : VK_BLEND_OP_ADD;
    k.write = (d->color_write & 0x00010000 ? VK_COLOR_COMPONENT_R_BIT : 0)
            | (d->color_write & 0x00000100 ? VK_COLOR_COMPONENT_G_BIT : 0)
            | (d->color_write & 0x00000001 ? VK_COLOR_COMPONENT_B_BIT : 0)
            | (d->color_write & 0x01000000 ? VK_COLOR_COMPONENT_A_BIT : 0);
    k.strip = d->primitive == 6 || d->primitive == 9;
    for (i = (uint32_t)hash_of(&k, sizeof k); ; i++) {
        i &= MAX_PIPELINES - 1;
        if (!pipelines[i].pipeline)
            break;
        if (!memcmp(&pipelines[i].key, &k, sizeof k))
            return pipelines[i].pipeline;
    }
    if (pipeline_count >= MAX_PIPELINES * 3 / 4) {
        fprintf(stderr, "[VULKAN] too many pipelines\n");
        s_fail();
    }
    pipelines[i].key = k;
    {
        double since = clock_ms();
        pipelines[i].pipeline = make_pipeline(&k, vs->module, ps->module);
        note_slow("pipeline", since);
    }
    pipeline_count++;
    cache_stale = 1;
    cache_changed_at = s_frame;
    return pipelines[i].pipeline;
}

/* One set for each combination of textures and samplers a frame uses. */
static VkDescriptorSet set_of(const SetKey *k)
{
    VkDescriptorSetAllocateInfo alloc = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorBufferInfo constants, draw, data;
    VkDescriptorImageInfo images[4], sampling[4];
    VkWriteDescriptorSet write[5];
    VkDescriptorSet set;
    uint32_t i;
    int n;

    for (i = (uint32_t)hash_of(k, sizeof *k); ; i++) {
        i &= MAX_SETS - 1;
        if (sets[i].frame != set_stamp)
            break;
        if (!memcmp(&sets[i].key, k, sizeof *k))
            return sets[i].set;
    }
    if (set_count >= MAX_SETS * 3 / 4)
        return VK_NULL_HANDLE;
    alloc.descriptorPool = now->descriptors;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &set_layout;
    CHECK(vkAllocateDescriptorSets(device, &alloc, &set));
    constants.buffer = draw.buffer = now->uniforms.buffer;
    constants.offset = draw.offset = 0;
    constants.range = CAPTURE_CONSTANTS;
    draw.range = sizeof(DrawConstants);
    data.buffer = vertex_buffer.buffer;
    data.offset = 0;
    data.range = IN_FLIGHT * VERTEX_PASSING + VERTEX_KEPT;
    if (data.range > properties.limits.maxStorageBufferRange)
        data.range = properties.limits.maxStorageBufferRange;
    for (n = 0; n < 4; n++) {
        images[n].sampler = VK_NULL_HANDLE;
        images[n].imageView = k->view[n];
        images[n].imageLayout = k->layout[n];
        sampling[n].sampler = k->sampler[n];
        sampling[n].imageView = VK_NULL_HANDLE;
        sampling[n].imageLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    }
    memset(write, 0, sizeof write);
    for (n = 0; n < 5; n++) {
        write[n].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write[n].dstSet = set;
        write[n].descriptorCount = n < 3 ? 1 : 4;
    }
    write[0].dstBinding = SLOT_VERTEX_CONSTANTS;
    write[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    write[0].pBufferInfo = &constants;
    write[1].dstBinding = SLOT_DRAW;
    write[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    write[1].pBufferInfo = &draw;
    write[2].dstBinding = SLOT_VERTEX_DATA;
    write[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    write[2].pBufferInfo = &data;
    write[3].dstBinding = SLOT_TEXTURES;
    write[3].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    write[3].pImageInfo = images;
    write[4].dstBinding = SLOT_SAMPLERS;
    write[4].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    write[4].pImageInfo = sampling;
    vkUpdateDescriptorSets(device, 5, write, 0, NULL);
    sets[i].key = *k;
    sets[i].set = set;
    sets[i].frame = set_stamp;
    set_count++;
    return set;
}

/* Room in this frame's constants; returns its offset. */
static uint32_t uniform_room(uint32_t bytes)
{
    uint32_t align = (uint32_t)properties.limits.minUniformBufferOffsetAlignment;
    uint32_t at = (now->uniform_used + align - 1) / align * align;
    now->uniform_used = at + bytes;
    return at;
}

#include "vk_scenery.inc"
#include "vk_atmosphere.inc"

/* ---- clears and draws ------------------------------------------------- */

static void clear(const CaptureClear *c, int has_viewport)
{
    Target *target = (dbg.clears++, use_target(&c->target));
    VkClearAttachment what[2];
    VkClearRect where;
    uint32_t area[4];
    int n = 0;

    if (!target || !(c->flags & 0xF1))
        return;
    if (c->target.width == 640 && c->target.height == 480) {
        static int log_clears = -1;
        if (log_clears < 0)
            log_clears = getenv("QPR2_VK_ADDLOG") != NULL;
        if (log_clears)
            fprintf(stderr, "[WRITELOG] clear flags %02X colour %08X\n", c->flags, c->colour);
    }
    if (c->target.width == 640 && c->target.height == 480)
        scenery_view_end();
    if (c->target.width == 640 && c->target.height == 480)
        atmo_clear();
    memset(what, 0, sizeof what);
    memset(&where, 0, sizeof where);
    where.layerCount = 1;
    where.rect.extent.width = target->width;
    where.rect.extent.height = target->height;
    begin_pass(target);
    if (c->flags & 0xF0) {
        VkClearRect part = where;
        VkClearAttachment colour;
        memset(&colour, 0, sizeof colour);
        colour.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        Draw_Colour(c->colour, colour.clearValue.color.float32);
        if (has_viewport) {
            float x = (float)target->width / c->target.width, y = (float)target->height / c->target.height;
            Draw_Area(&c->target, c->viewport, area);
            part.rect.offset.x = (int32_t)(area[0] * x);
            part.rect.offset.y = (int32_t)(area[1] * y);
            part.rect.extent.width = (uint32_t)((area[0] + area[2]) * x) - (uint32_t)part.rect.offset.x;
            part.rect.extent.height = (uint32_t)((area[1] + area[3]) * y) - (uint32_t)part.rect.offset.y;
        }
        vkCmdClearAttachments(now->cb, 1, &colour, 1, &part);
    }
    if (c->flags & 1) {
        what[n].aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        what[n].clearValue.depthStencil.depth = 1.0f;
        vkCmdClearAttachments(now->cb, 1, &what[n], 1, &where);
    }
}

/* Has the shader's module made, if it can be. */
static int build_vertex_shader(Shader *vs)
{
    static char code[256 * 1024];

    if (!vs->module && !vs->broken) {
        Draw_VertexShaderSource(code, sizeof code, vs->program, vs->words, vs->declaration);
        vs->module = make_module(code, 0);
        vs->broken = !vs->module;
        vs->world = strstr(code, "k[96]") && strstr(code, "k[99]");
        vs->lit = vs->world && strstr(code, "k[101]") && strstr(code, "k[102]") && strstr(code, "k[103]");
        vs->bends = strstr(code, " + a0)") != NULL;
        vs->places = only_places(vs);
    }
    return vs->module != VK_NULL_HANDLE;
}

/* Draws of the game's that could not be made, by reason: something is missing on the screen, and the log must say so. */
enum { NOT_KNOWN, NO_PROGRAM, NO_ROOM, MEANT, REASONS };
static unsigned left_out[REASONS];

static void tell_left_out(void)
{
    static unsigned frames_since;

    if (++frames_since < 600)
        return;
    if (left_out[NOT_KNOWN] || left_out[NO_PROGRAM] || left_out[NO_ROOM])
        fprintf(stderr, "[VULKAN] not drawn in the last %u pictures: %u draws whose data or program never came, %u whose program "
                "would not build, %u for want of room\n", frames_since, left_out[NOT_KNOWN], left_out[NO_PROGRAM], left_out[NO_ROOM]);
    memset(left_out, 0, sizeof left_out);
    frames_since = 0;
}

/* Whether a draw shows the last finished picture. */
static int shows_the_last(const CaptureDraw *d, const Target *target)
{
    float uv[4];
    VkImageView view;
    VkImageLayout layout;

    texture_of(d->texture[0], target, uv, &view, &layout);
    return previous.image.view && view == previous.image.view;
}

/* One draw. `over`, if given, stands for the draw's constants, and the draw is one of ours
 * (a quad's shadow: vk_quad_shadows.inc), not of the game's own picture. */
static void draw_one(const CaptureDraw *d, const float (*over)[4])
{
    Target *target = (dbg.draws++, use_target(&d->target));
    const Blob *constants = blob_of(d->constants_blob), *state = blob_of(d->stage_state_blob);
    Blob patched;
    const Blob *indices = d->index_blob ? blob_of(d->index_blob) : NULL;
    static char code[256 * 1024];
    int vs_index = -1, ps_index = -1, k, sheet;
    VkPipeline pipeline;
    VkDescriptorSet set;
    SetKey key;
    float uv[4][4];
    uint32_t area[4], stream_at[CAPTURE_STREAMS], offsets[2];
    Shader *vs;
    Pixel *ps;
    const float *shade;
    int why = NOT_KNOWN;

    if (over) {
        patched = *constants;
        patched.data = (const uint8_t *)over;
        constants = &patched;
        bound.have_constants = 0;                   /* not the ones the other draws share */
    }
    vs_index = find_shader(d->vertex_shader);
    if (!target || vs_index < 0 || d->primitive < 5 || !constants->data || !state->data
        || constants->bytes < CAPTURE_CONSTANTS || (indices && !indices->placed))
        goto skip;
    for (k = 0; k < CAPTURE_STREAMS; k++)
        if (d->stream_blob[k] && !blob_of(d->stream_blob[k])->placed)
            goto skip;
    why = NO_PROGRAM;
    vs = &shaders[vs_index];
    build_vertex_shader(vs);
    ps_index = find_pixel_shader(d->pixel_shader);
    ps = ps_index < 0 ? &plain_pixel : &pixels_of[ps_index];
    if (!ps->module) {
        Draw_PixelShaderSource(code, sizeof code, ps_index < 0 ? NULL : ps->definition);
        ps->module = make_module(code, 1);
    }
    if (!vs->module || !ps->module)
        goto skip;
    why = NO_ROOM;
    if (now->uniform_used + CAPTURE_CONSTANTS + sizeof(DrawConstants) + 1024 > UNIFORM_ROOM)
        goto skip;
    why = MEANT;
    if (skip_kind(d))
        goto skip;
    if (!over && !drawing_a_rider && is_hidden(d, vs, (const float (*)[4])constants->data)) {
        atmo_note(d, target, (const float (*)[4])constants->data, vs->world);     /* its fog is the view's */
        return;
    }
    /* Light drawn as source "one minus destination alpha", added: it brightens only where the
     * picture's alpha is low. The console's picture has no alpha to speak of (it reads as 1, so
     * this adds nothing); ours does, and the light spread white over half of Swamp1. Left out
     * unless QPR2_VK_KEEP_ALPHA_LIGHT=1. */
    if (d->blend && d->blend_source == 0x305 && d->blend_dest == 1) {
        static int keep = -1;
        if (keep < 0)
            keep = getenv("QPR2_VK_KEEP_ALPHA_LIGHT") && *getenv("QPR2_VK_KEEP_ALPHA_LIGHT") == '1';
        if (!keep)
            goto skip;
    }

    sheet = !over && !drawing_a_rider && d->blend && d->vertices > 6 && is_flat(d, (const float (*)[4])constants->data);
    if (sheet_on && !over && !(sheet && shows_the_last(d, target)) && (is_flat(d, (const float (*)[4])constants->data)
                                                              || (!d->depth_test && d->target.width == 640)))
        scene_done();
    memset(&key, 0, sizeof key);
    for (k = 0; k < 4; k++) {
        texture_of(d->texture[k], target, uv[k], &key.view[k], &key.layout[k]);
        if (sheet && previous.image.view && key.view[k] == previous.image.view)
            key.view[k] = scene_for(d, target);
        key.sampler[k] = sampler_of((const uint32_t *)state->data + 32 * k);
    }
    if (dbg.draws <= 4 && frame_log()) {
        const Texture *a = d->texture[0] && d->texture[0] < TEXTURE_IDS ? &textures[d->texture[0]] : NULL;
        snprintf(dbg.line[dbg.draws - 1], sizeof dbg.line[0], "  draw %d: indices %u tex0 id %u have %d data %08X size %08X blend %u depth %u",
                 dbg.draws, d->vertices, d->texture[0], a ? a->have : -1, a ? a->data : 0, a ? a->size_word : 0, d->blend, d->depth_test);
    }
    set = set_of(&key);
    why = NO_ROOM;
    if (!set)
        goto skip;
    pipeline = pipeline_of(d, vs_index, ps_index);
    {
        static int depth_on = -1;
        if (depth_on < 0)
            depth_on = getenv("QPR2_VK_DEPTHLOG") && *getenv("QPR2_VK_DEPTHLOG") == '1';
        if (depth_on && vs->world)
            depth_log(d, (const float (*)[4])constants->data);
    }
    if (!over && !drawing_a_rider) {
        scenery_before(d, target, (const float (*)[4])constants->data, vs->world, vs->lit);
        atmo_note(d, target, (const float (*)[4])constants->data, vs->world);
    }

    begin_pass(target);
    if (pipeline != bound.pipeline) {
        vkCmdBindPipeline(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        bound.pipeline = pipeline;
    }
    shade = over || drawing_a_rider ? NULL : shade_of(d, vs->world, vs->lit, (const float (*)[4])constants->data);
    if (!bound.have_constants || d->constants_blob != bound.constants || shade != bound.shade
        || memcmp(bound.viewport, d->viewport, sizeof bound.viewport)) {
        bound.have_constants = 1;
        bound.constants = d->constants_blob;
        memcpy(bound.viewport, d->viewport, sizeof bound.viewport);
        bound.constants_at = uniform_room(CAPTURE_CONSTANTS);
        Draw_VertexConstants(now->uniforms.at + bound.constants_at, constants->data, d->viewport);
        bound.shade = shade;
        for (k = 0; shade && k < 3; k++)
            ((float *)(now->uniforms.at + bound.constants_at))[101 * 4 + k] = ((const float *)constants->data)[101 * 4 + k] * shade[k];
        s_stats.constant_updates++;
    }
    /* nothing may spill outside the viewport */
    Draw_Area(&d->target, d->viewport, area);
    if (!bound.have_area || memcmp(bound.area, area, sizeof area)) {
        float x = (float)target->width / d->target.width, y = (float)target->height / d->target.height;
        VkViewport vp;
        VkRect2D inside;
        vp.x = area[0] * x;
        vp.y = (area[1] + area[3]) * y;      /* upwards, as Direct3D counts */
        vp.width = area[2] * x;
        vp.height = -(float)area[3] * y;
        vp.minDepth = 0;
        vp.maxDepth = 1;
        inside.offset.x = (int32_t)(area[0] * x);
        inside.offset.y = (int32_t)(area[1] * y);
        inside.extent.width = (uint32_t)(area[2] * x);
        inside.extent.height = (uint32_t)(area[3] * y);
        vkCmdSetViewport(now->cb, 0, 1, &vp);
        vkCmdSetScissor(now->cb, 0, 1, &inside);
        memcpy(bound.area, area, sizeof area);
        bound.have_area = 1;
    }
    for (k = 0; k < CAPTURE_STREAMS; k++)
        stream_at[k] = d->stream_blob[k] ? blob_of(d->stream_blob[k])->at : 0;
    offsets[0] = bound.constants_at;
    offsets[1] = uniform_room(sizeof(DrawConstants));
    Draw_Constants((DrawConstants *)(now->uniforms.at + offsets[1]), d, stream_at, area,
                   (const float (*)[4])uv);
    vkCmdBindDescriptorSets(now->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1,
                            &set, 2, offsets);
    if (test_open && query_active < 0 && now->queries_used < QUERIES) {
        query_active = now->queries_used++;
        now->group_of[query_active] = query_group;
        now->test_of[query_active] = CAPTURE_TESTS;     /* not yet known */
        vkCmdBeginQuery(now->cb, now->occlusion, (uint32_t)query_active,
                        precise_queries ? VK_QUERY_CONTROL_PRECISE_BIT : 0);
    }
    if (indices)
        vkCmdDrawIndexed(now->cb, d->count, 1, indices->at / 2, 0, 0);
    else
        vkCmdDraw(now->cb, d->count, 1, 0, 0);
    s_stats.draws++;
    s_stats.triangles += d->primitive == 5 ? d->count / 3 : d->count > 2 ? d->count - 2 : 0;
    return;
skip:
    s_stats.skipped += why != MEANT;
    left_out[why]++;
}

/* ---- visibility tests -------------------------------------------------- */

/* A test may need several queries, one for each pass it reaches into. */
static void visibility(const CaptureVisibility *v)
{
    int i;

    if (v->begins) {
        if (!test_open) {
            /* It asks how much of the sun can be seen, before the sun is drawn. Our ground must be there by then, or the
             * sun shines through the hills, and only until something see-through comes earlier (scenery_before). */
            if (scenery && !extra.drawn)
                draw_scenery();
            test_open = 1;
            test_first = now->queries_used;
            query_group++;
        }
    } else if (test_open) {
        end_query();
        for (i = test_first; i < now->queries_used; i++)
            now->test_of[i] = v->test % CAPTURE_TESTS;
        if (test_first == now->queries_used)
            answers[v->test % CAPTURE_TESTS] = 1;       /* drew nothing */
        test_open = 0;
    }
}

static void collect_answers(Frame *f)
{
    uint64_t pixels, sum = 0;
    int i;

    for (i = 0; i < f->queries_used; i++) {
        if (vkGetQueryPoolResults(device, f->occlusion, (uint32_t)i, 1, sizeof pixels, &pixels,
                                  sizeof pixels, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS)
            continue;
        sum += pixels;
        if (i + 1 == f->queries_used || f->group_of[i + 1] != f->group_of[i]) {
            if (f->test_of[i] < CAPTURE_TESTS)
                answers[f->test_of[i]] = (long)((sum + scale * scale / 2) / (scale * scale)) + 1;
            sum = 0;
        }
    }
}

long VkRenderer_Visibility(unsigned test)
{
    return answers[test % CAPTURE_TESTS] - 1;
}

/* ---- making it all ----------------------------------------------------- */

static VKAPI_ATTR VkBool32 VKAPI_CALL complain(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT type, const VkDebugUtilsMessengerCallbackDataEXT *data, void *unused)
{
    (void)severity; (void)type; (void)unused;
    if (++complaints <= 10)
        fprintf(stderr, "[VULKAN] %s\n", data->pMessage);
    return VK_FALSE;
}

static int has_instance_extension(const char *name)
{
    VkExtensionProperties list[64];
    uint32_t count = 64, i;

    vkEnumerateInstanceExtensionProperties(NULL, &count, list);
    for (i = 0; i < count; i++)
        if (!strcmp(list[i].extensionName, name))
            return 1;
    return 0;
}

static int has_device_extension(const char *name)
{
    uint32_t count = 0, i;
    VkExtensionProperties *list;
    int found = 0;

    vkEnumerateDeviceExtensionProperties(physical, NULL, &count, NULL);
    list = malloc(count * sizeof *list);
    if (!list)
        return 0;
    vkEnumerateDeviceExtensionProperties(physical, NULL, &count, list);
    for (i = 0; i < count; i++)
        found |= !strcmp(list[i].extensionName, name);
    free(list);
    return found;
}

static void make_device(void)
{
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkDeviceQueueCreateInfo one_queue = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo wanted = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkPhysicalDeviceFeatures have, use;
    VkPhysicalDevice cards[16];
    VkQueueFamilyProperties families[32];
    const char *layer = "VK_LAYER_KHRONOS_validation";
    const char *extensions[5];
    const char *swapchains = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    const char *validate = getenv("QPR2_VK_VALIDATE");
    uint32_t count = 16, n = 32, i;
    float priority = 1;

    app.apiVersion = VK_API_VERSION_1_1;
    info.pApplicationInfo = &app;
    if (validate && *validate == '1') {
        info.enabledLayerCount = 1;
        info.ppEnabledLayerNames = &layer;
        extensions[info.enabledExtensionCount++] = VK_EXT_DEBUG_UTILS_EXTENSION_NAME;
    }
#ifdef _WIN32
    if (has_instance_extension(VK_KHR_SURFACE_EXTENSION_NAME)
        && has_instance_extension(VK_KHR_WIN32_SURFACE_EXTENSION_NAME)) {
        extensions[info.enabledExtensionCount++] = VK_KHR_SURFACE_EXTENSION_NAME;
        extensions[info.enabledExtensionCount++] = VK_KHR_WIN32_SURFACE_EXTENSION_NAME;
        can_present = 1;
    }
#else
    /* Whichever kinds of window this system has; SDL makes the surface. */
    if (has_instance_extension(VK_KHR_SURFACE_EXTENSION_NAME)) {
        static const char *const kinds[] = { "VK_KHR_wayland_surface", "VK_KHR_xlib_surface",
                                             "VK_KHR_xcb_surface" };
        extensions[info.enabledExtensionCount++] = VK_KHR_SURFACE_EXTENSION_NAME;
        for (i = 0; i < 3; i++)
            if (has_instance_extension(kinds[i])) {
                extensions[info.enabledExtensionCount++] = kinds[i];
                can_present = 1;
            }
    }
#endif
    info.ppEnabledExtensionNames = extensions;
    CHECK(vkCreateInstance(&info, NULL, &instance));
    if (info.enabledLayerCount) {
        VkDebugUtilsMessengerCreateInfoEXT m = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
        PFN_vkCreateDebugUtilsMessengerEXT make = (PFN_vkCreateDebugUtilsMessengerEXT)
            vkGetInstanceProcAddr(instance, "vkCreateDebugUtilsMessengerEXT");
        m.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT
                          | VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT;
        m.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT;
        m.pfnUserCallback = complain;
        if (make)
            CHECK(make(instance, &m, NULL, &messenger));
    }
    vkEnumeratePhysicalDevices(instance, &count, cards);
    if (!count) {
        fprintf(stderr, "[VULKAN] no graphics card with Vulkan\n");
        s_fail();
    }
    physical = cards[0];
    for (i = 0; i < count; i++) {
        vkGetPhysicalDeviceProperties(cards[i], &properties);
        if (properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
            physical = cards[i];
            break;
        }
    }
    vkGetPhysicalDeviceProperties(physical, &properties);
    vkGetPhysicalDeviceMemoryProperties(physical, &memories);
    fprintf(stderr, "[VULKAN] drawing on %s\n", properties.deviceName);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &n, families);
    for (family = 0; family < n; family++)
        if (families[family].queueFlags & VK_QUEUE_GRAPHICS_BIT)
            break;
    vkGetPhysicalDeviceFeatures(physical, &have);
    memset(&use, 0, sizeof use);
    use.occlusionQueryPrecise = have.occlusionQueryPrecise;
    if (have.samplerAnisotropy && getenv("QPR2_ANISO")) {
        float asked = (float)atof(getenv("QPR2_ANISO"));
        use.samplerAnisotropy = VK_TRUE;
        anisotropy = asked > properties.limits.maxSamplerAnisotropy
                   ? properties.limits.maxSamplerAnisotropy : asked;
        fprintf(stderr, "[VULKAN] anisotropic filtering %.0fx\n", anisotropy);
    }
    precise_queries = have.occlusionQueryPrecise;
    one_queue.queueFamilyIndex = family;
    one_queue.queueCount = 1;
    one_queue.pQueuePriorities = &priority;
    wanted.queueCreateInfoCount = 1;
    wanted.pQueueCreateInfos = &one_queue;
    wanted.pEnabledFeatures = &use;
    can_present = can_present && has_device_extension(swapchains);
    if (can_present) {
        wanted.enabledExtensionCount = 1;
        wanted.ppEnabledExtensionNames = &swapchains;
    }
    CHECK(vkCreateDevice(physical, &wanted, NULL, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
}

static void make_layouts(void)
{
    VkAttachmentDescription attachments[2];
    VkAttachmentReference colour = { 0, VK_IMAGE_LAYOUT_GENERAL };
    VkAttachmentReference depth = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription subpass;
    VkRenderPassCreateInfo pass = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkDescriptorSetLayoutBinding slots[5];
    VkDescriptorSetLayoutCreateInfo set = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkPipelineLayoutCreateInfo layout = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    int i;

    memset(attachments, 0, sizeof attachments);
    for (i = 0; i < 2; i++) {
        attachments[i].format = i ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
        attachments[i].samples = VK_SAMPLE_COUNT_1_BIT;
        attachments[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        attachments[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[i].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        attachments[i].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        attachments[i].initialLayout = attachments[i].finalLayout =
            i ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_GENERAL;
    }
    memset(&subpass, 0, sizeof subpass);
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colour;
    subpass.pDepthStencilAttachment = &depth;
    pass.attachmentCount = 2;
    pass.pAttachments = attachments;
    pass.subpassCount = 1;
    pass.pSubpasses = &subpass;
    CHECK(vkCreateRenderPass(device, &pass, NULL, &render_pass));

    memset(slots, 0, sizeof slots);
    slots[0].binding = SLOT_VERTEX_CONSTANTS;
    slots[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    slots[0].descriptorCount = 1;
    slots[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    slots[1].binding = SLOT_DRAW;
    slots[1].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
    slots[1].descriptorCount = 1;
    slots[1].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    slots[2].binding = SLOT_VERTEX_DATA;
    slots[2].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    slots[2].descriptorCount = 1;
    slots[2].stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
    slots[3].binding = SLOT_TEXTURES;
    slots[3].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    slots[3].descriptorCount = 4;
    slots[3].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    slots[4].binding = SLOT_SAMPLERS;
    slots[4].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    slots[4].descriptorCount = 4;
    slots[4].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    set.bindingCount = 5;
    set.pBindings = slots;
    CHECK(vkCreateDescriptorSetLayout(device, &set, NULL, &set_layout));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &set_layout;
    CHECK(vkCreatePipelineLayout(device, &layout, NULL, &pipeline_layout));
}

static void make_frames(void)
{
    VkDescriptorPoolSize sizes[4] = {
        { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 2 * MAX_SETS },
        { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, MAX_SETS },
        { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 4 * MAX_SETS },
        { VK_DESCRIPTOR_TYPE_SAMPLER, 4 * MAX_SETS } };
    int i;

    for (i = 0; i < IN_FLIGHT; i++) {
        VkCommandPoolCreateInfo pool = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
        VkCommandBufferAllocateInfo cb = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
        VkFenceCreateInfo fence = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        VkDescriptorPoolCreateInfo descriptors = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
        VkQueryPoolCreateInfo query = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO };
        Frame *f = &frames[i];

        pool.queueFamilyIndex = family;
        CHECK(vkCreateCommandPool(device, &pool, NULL, &f->pool));
        cb.commandPool = f->pool;
        cb.commandBufferCount = 1;
        CHECK(vkAllocateCommandBuffers(device, &cb, &f->cb));
        CHECK(vkCreateFence(device, &fence, NULL, &f->fence));
        descriptors.maxSets = MAX_SETS;
        descriptors.poolSizeCount = 4;
        descriptors.pPoolSizes = sizes;
        CHECK(vkCreateDescriptorPool(device, &descriptors, NULL, &f->descriptors));
        make_buffer(&f->uniforms, UNIFORM_ROOM, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        make_buffer(&f->staging, STAGING_ROOM, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0);
        query.queryType = VK_QUERY_TYPE_OCCLUSION;
        query.queryCount = QUERIES;
        CHECK(vkCreateQueryPool(device, &query, NULL, &f->occlusion));
        query.queryType = VK_QUERY_TYPE_TIMESTAMP;
        query.queryCount = 2;
        CHECK(vkCreateQueryPool(device, &query, NULL, &f->stamps));
    }
}

static void open_pipeline_cache(const char *folder)
{
    VkPipelineCacheCreateInfo info = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
    void *data = NULL;
    FILE *f;

    snprintf(cache_file, sizeof cache_file, "%s/pipelines.bin", folder);
    f = fopen(cache_file, "rb");
    if (f) {
        long length;
        fseek(f, 0, SEEK_END);
        length = ftell(f);
        fseek(f, 0, SEEK_SET);
        if (length > 0 && (data = malloc((size_t)length)) != NULL
            && fread(data, 1, (size_t)length, f) == (size_t)length) {
            info.initialDataSize = (size_t)length;
            info.pInitialData = data;           /* the driver checks it fits */
        }
        fclose(f);
    }
    CHECK(vkCreatePipelineCache(device, &info, NULL, &pipeline_cache));
    free(data);
}

void VkRenderer_Create(unsigned size, const char *folder, void (*fail)(void))
{
    static const uint32_t white = 0xFFFFFFFFu;
    int i;

    scale = size ? size : 1;
    s_fail = fail;
    Replacements_Open();
    VkShaders_Open(folder);
    make_device();
    make_layouts();
    open_pipeline_cache(folder);
    make_frames();
    make_buffer(&vertex_buffer, IN_FLIGHT * VERTEX_PASSING + VERTEX_KEPT,
                VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    make_buffer(&index_buffer, IN_FLIGHT * INDEX_PASSING + INDEX_KEPT,
                VK_BUFFER_USAGE_INDEX_BUFFER_BIT, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);

    /* a texture for the slots a draw leaves empty */
    now = &frames[0];
    begin_commands();
    make_image(&blank, 1, 1, 1, VK_FORMAT_R8G8B8A8_UNORM,
               VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    change_layout(blank.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_UNDEFINED,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    fill_level0(blank.image, 1, 1, &white, 4);
    change_layout(blank.image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1,
                  VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    submit();
    for (i = 0; i < IN_FLIGHT; i++)
        wait_frame(&frames[i]);
}

/* ---- frames ------------------------------------------------------------ */

static void save_pipeline_cache(void);

void VkRenderer_BeginFrame(void)
{
    uint64_t stamps[2];
    int i;

    frame_slot = (frame_slot + 1) % IN_FLIGHT;
    now = &frames[frame_slot];
    if (now->submitted) {
        wait_frame(now);
        collect_answers(now);
        if (vkGetQueryPoolResults(device, now->stamps, 0, 2, sizeof stamps, stamps, sizeof stamps[0],
                                  VK_QUERY_RESULT_64_BIT) == VK_SUCCESS)
            gpu_ms = (double)(stamps[1] - stamps[0]) * properties.limits.timestampPeriod / 1e6;
    }
    for (i = 0; i < now->old_image_count; i++)
        free_image(&now->old_images[i]);
    for (i = 0; i < now->old_buffer_count; i++)
        free_buffer(&now->old_buffers[i]);
    now->old_image_count = now->old_buffer_count = 0;
    now->uniform_used = now->staging_used = 0;
    now->queries_used = 0;
    CHECK(vkResetDescriptorPool(device, now->descriptors, 0));
    set_stamp++;
    set_count = 0;
    test_open = 0;
    query_active = -1;
    in_pass = NULL;

    if (cache_stale && s_frame - cache_changed_at > 600) {
        save_pipeline_cache();
        cache_stale = 0;
    }
    begin_commands();
    vkCmdResetQueryPool(now->cb, now->occlusion, 0, QUERIES);
    vkCmdResetQueryPool(now->cb, now->stamps, 0, 2);
    vkCmdWriteTimestamp(now->cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, now->stamps, 0);
    keep_screen();
    atmo_begin();
    s_frame++;
    tell_left_out();
    frame_ms = clock_ms();
    drawing_a_rider = 0;
    hidden_begin();
    memset(&s_stats, 0, sizeof s_stats);
    vertex_passing = index_passing = 0;
}

static int taken_ahead;                 /* this frame's model data is on the card already */

static void reset_kept(void)
{
    uint32_t i;

    /* the kept data is written over next, so the card must be done with it */
    if (s_stats.draws) {
        finish_now();
    } else {
        for (i = 0; i < IN_FLIGHT; i++)
            if (frames[i].submitted)
                CHECK(vkWaitForFences(device, 1, &frames[i].fence, VK_TRUE, UINT64_MAX));
    }
    for (i = 0; i < BLOB_IDS; i++)
        kept[i].placed = 0;
    vertex_kept = index_kept = 0;
    forget_pieces();
}

static void forget_textures(void)
{
    for (int i = 0; i < (int)TEXTURE_IDS; i++)
        textures[i].have = 0;
}

/* The frame's quads come at its end, and are wanted from its first draws on. Where there
 * are any, so is everything that may be a part of one: their shadows are drawn before all
 * of the frame's own draws are. A frame of the game's own tracks has none, and is left be. */
void VkRenderer_TakeQuads(const uint8_t *records, size_t used)
{
    const float *view = NULL;
    size_t at;
    int cameras = 0;

    frame_quad_count = frame_lit_count = solid_draw_count = 0;
    taken_ahead = 0;
    for (at = 0; at + sizeof(CaptureRecord) <= used; ) {
        const CaptureRecord *r = (const CaptureRecord *)(records + at);

        if ((r->type == CAPTURE_QUADS || r->type == CAPTURE_RIDERS) && r->bytes / sizeof(QuadPlace) <= GAME_QUADS) {
            frame_lit_count = (int)(r->bytes / sizeof(QuadPlace));
            memcpy(frame_lit, r + 1, (size_t)frame_lit_count * sizeof(QuadPlace));
        }
        if (r->type == CAPTURE_QUADS && r->bytes / sizeof(QuadPlace) <= GAME_QUADS) {
            frame_quad_count = (int)(r->bytes / sizeof(QuadPlace));
            memcpy(frame_quads, r + 1, (size_t)frame_quad_count * sizeof(QuadPlace));
        } else if (r->type == CAPTURE_CAMERAS && r->bytes / sizeof(GameCamera) <= GAME_CAMERAS) {
            GameCamera there[GAME_CAMERAS];
            cameras = (int)(r->bytes / sizeof(GameCamera));
            memcpy(there, r + 1, (size_t)cameras * sizeof *there);
            Scenery_FrameCameras(there, cameras);
        }
        at += sizeof *r + r->bytes;
    }
    if (!cameras)
        Scenery_FrameCameras(NULL, 0);
    if (!frame_quad_count || !scenery)
        return;
    taken_ahead = 1;
    for (at = 0; at + sizeof(CaptureRecord) <= used; ) {
        const CaptureRecord *r = (const CaptureRecord *)(records + at);

        if (r->type == CAPTURE_RESET)
            reset_kept();
        else if (r->type == CAPTURE_BLOB)
            take_blob((const CaptureBlob *)(r + 1), r->bytes - (uint32_t)sizeof(CaptureBlob));
        else if (r->type == CAPTURE_SHADER && find_shader(((const CaptureShader *)(r + 1))->handle) < 0)
            take_shader((const CaptureShader *)(r + 1));
        else if (r->type == CAPTURE_DRAW)
            shadow_look((const CaptureDraw *)(r + 1), view);
        else if (r->type == CAPTURE_VIEW)
            view = (const float *)(r + 1);
        at += sizeof *r + r->bytes;
    }
}

void VkRenderer_Record(uint32_t type, const void *body, uint32_t bytes)
{
    switch (type) {
    case CAPTURE_BLOB:
        if (!taken_ahead)
            take_blob(body, bytes - sizeof(CaptureBlob));
        break;
    case CAPTURE_DRAW:
        draw_one(body, NULL);
        break;
    case CAPTURE_VIEW:
        drawing_a_rider = CAPTURE_IS_SEEN((const float *)body);
        break;
    case CAPTURE_CLEAR:
        clear(body, bytes >= sizeof(CaptureClear));
        break;
    case CAPTURE_VISIBILITY:
        visibility(body);
        break;
    case CAPTURE_TEXTURE:
        take_texture(body);
        break;
    case CAPTURE_SHADER:
        take_shader(body);
        break;
    case CAPTURE_PIXEL_SHADER:
        take_pixel_shader(body);
        break;
    case CAPTURE_RESET:
        if (!taken_ahead)
            reset_kept();
        forget_textures();
        break;
    }
}

void VkRenderer_SetScenery(const Scenery *ours)
{
    scenery = ours;
}

void VkRenderer_EndFrame(void)
{
    static int log = -1;

    scene_done();
    if (log < 0)
        log = getenv("QPR2_FRAME_LOG") != NULL;
    if (log && dbg.draws < 80 && s_frame > 100) {
        int k;
        fprintf(stderr, "[FRAME %u] draws %d clears %d missing %d screen %d targets", (unsigned)s_frame, dbg.draws,
                dbg.clears, dbg.missing, dbg.screens);
        for (k = 0; k < dbg.count; k++)
            fprintf(stderr, " %08X(%u)", dbg.colour[k], dbg.width[k]);
        fprintf(stderr, "\n");
        for (k = 0; k < dbg.draws && k < 4; k++)
            fprintf(stderr, "%s\n", dbg.line[k]);
    }
    memset(&dbg, 0, sizeof dbg);
    scenery_view_end();
    light_scene();                      /* a view without a display */
    end_pass();
    atmo_apply();
    vkCmdWriteTimestamp(now->cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, now->stamps, 1);
    submit();
}

double VkRenderer_GpuMs(void)
{
    return gpu_ms;
}

unsigned VkRenderer_Complaints(void)
{
    return complaints;
}

const RendererStats *VkRenderer_Stats(void)
{
    return &s_stats;
}

void VkRenderer_ScreenSize(unsigned *width, unsigned *height)
{
    Target *r = screen_target();
    *width = r ? r->width : 0;
    *height = r ? r->height : 0;
}

static void put32(uint8_t *at, uint32_t value)
{
    at[0] = (uint8_t)value;
    at[1] = (uint8_t)(value >> 8);
    at[2] = (uint8_t)(value >> 16);
    at[3] = (uint8_t)(value >> 24);
}

/* The screen as a BMP file, after VkRenderer_EndFrame. */
int VkRenderer_Save(const char *path)
{
    Target *r = screen_target();
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo info = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkCommandPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo alloc = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkBufferImageCopy copy;
    VkCommandPool pool;
    VkCommandBuffer cb;
    Buffer back;
    uint8_t head[54], *row;
    uint32_t x, y;
    FILE *f;

    if (!r)
        return 0;
    CHECK(vkDeviceWaitIdle(device));
    make_buffer(&back, (VkDeviceSize)r->width * r->height * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
    pool_info.queueFamilyIndex = family;
    CHECK(vkCreateCommandPool(device, &pool_info, NULL, &pool));
    alloc.commandPool = pool;
    alloc.commandBufferCount = 1;
    CHECK(vkAllocateCommandBuffers(device, &alloc, &cb));
    CHECK(vkBeginCommandBuffer(cb, &begin));
    memset(&copy, 0, sizeof copy);
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = r->width;
    copy.imageExtent.height = r->height;
    copy.imageExtent.depth = 1;
    vkCmdCopyImageToBuffer(cb, atmo_source(r), VK_IMAGE_LAYOUT_GENERAL, back.buffer, 1, &copy);
    CHECK(vkEndCommandBuffer(cb));
    info.commandBufferCount = 1;
    info.pCommandBuffers = &cb;
    CHECK(vkQueueSubmit(queue, 1, &info, VK_NULL_HANDLE));
    CHECK(vkQueueWaitIdle(queue));
    vkDestroyCommandPool(device, pool, NULL);

    memset(head, 0, sizeof head);
    head[0] = 'B';
    head[1] = 'M';
    put32(head + 2, 54 + r->width * r->height * 4);
    put32(head + 10, 54);
    put32(head + 14, 40);
    put32(head + 18, r->width);
    put32(head + 22, 0u - r->height);       /* top row first */
    head[26] = 1;
    head[28] = 32;
    f = fopen(path, "wb");
    row = malloc((size_t)r->width * 4);
    if (f && row) {
        fwrite(head, 1, sizeof head, f);
        for (y = 0; y < r->height; y++) {
            const uint8_t *in = back.at + (size_t)y * r->width * 4;
            for (x = 0; x < r->width; x++) {
                row[4 * x] = in[4 * x + 2];
                row[4 * x + 1] = in[4 * x + 1];
                row[4 * x + 2] = in[4 * x];
                row[4 * x + 3] = 255;
            }
            fwrite(row, 4, r->width, f);
        }
    }
    if (f)
        fclose(f);
    free(row);
    free_buffer(&back);
    return f != NULL;
}

static void save_pipeline_cache(void)
{
    size_t bytes = 0;
    void *data;
    FILE *f;

    if (vkGetPipelineCacheData(device, pipeline_cache, &bytes, NULL) == VK_SUCCESS && bytes
        && (data = malloc(bytes)) != NULL) {
        if (vkGetPipelineCacheData(device, pipeline_cache, &bytes, data) == VK_SUCCESS
            && (f = fopen(cache_file, "wb")) != NULL) {
            fwrite(data, 1, bytes, f);
            fclose(f);
        }
        free(data);
    }
}

/* The program ends after this, so the card's objects are left to the system. */
void VkRenderer_Close(void)
{
    vkDeviceWaitIdle(device);
    save_pipeline_cache();
}

/* ---- the window --------------------------------------------------------- */

#ifndef _WIN32
static SDL_Window *sdl_window;
#else
static HWND win_window;
#endif

/* The window's size in pixels. Wayland leaves it to the program to say. */
static VkExtent2D size_now(const VkSurfaceCapabilitiesKHR *can)
{
    VkExtent2D size = can->currentExtent;
#ifndef _WIN32
    if (size.width == 0xFFFFFFFFu) {
        int width = 0, height = 0;
        SDL_Vulkan_GetDrawableSize(sdl_window, &width, &height);
        size.width = (uint32_t)width;
        size.height = (uint32_t)height;
    }
#endif
    return size;
}

/* A swapchain of the window's present size; none while that is nothing. */
static void make_swapchain(void)
{
    VkSwapchainCreateInfoKHR info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    VkSemaphoreCreateInfo semaphore = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSurfaceCapabilitiesKHR can;
    VkSwapchainKHR old = swapchain;
    uint32_t i;

    CHECK(vkDeviceWaitIdle(device));
    CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &can));
    window_size = size_now(&can);
    swapchain = VK_NULL_HANDLE;
    window_stale = 0;
    if (window_size.width && window_size.height) {
        info.surface = surface;
        info.minImageCount = can.minImageCount + 1 > 3 ? can.minImageCount + 1 : 3;
        if (can.maxImageCount && info.minImageCount > can.maxImageCount)
            info.minImageCount = can.maxImageCount;
        info.imageFormat = window_format.format;
        info.imageColorSpace = window_format.colorSpace;
        info.imageExtent = window_size;
        info.imageArrayLayers = 1;
        info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        info.preTransform = can.currentTransform;
        info.compositeAlpha = can.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
            ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        info.presentMode = window_mode;
        info.clipped = VK_TRUE;
        info.oldSwapchain = old;
        CHECK(vkCreateSwapchainKHR(device, &info, NULL, &swapchain));
        window_image_count = MAX_IMAGES;
        CHECK(vkGetSwapchainImagesKHR(device, swapchain, &window_image_count, window_images));
        for (i = 0; i < window_image_count; i++)
            if (!drawn[i])
                CHECK(vkCreateSemaphore(device, &semaphore, NULL, &drawn[i]));
    }
    if (old)
        vkDestroySwapchainKHR(device, old, NULL);
}

void VkRenderer_OpenWindow(void *window, int vsync)
{
    VkCommandPoolCreateInfo pool = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo cb = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkFenceCreateInfo fence = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkSemaphoreCreateInfo semaphore = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkSurfaceCapabilitiesKHR can;
    VkSurfaceFormatKHR formats[64];
    VkPresentModeKHR modes[16];
    uint32_t format_count = 64, mode_count = 16, i;
    VkBool32 shows = VK_FALSE;
    int mailbox = 0, immediate = 0;

#ifdef _WIN32
    if (can_present) {
        VkWin32SurfaceCreateInfoKHR info = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
        info.hinstance = GetModuleHandleA(NULL);
        info.hwnd = (HWND)window;
        win_window = info.hwnd;
        CHECK(vkCreateWin32SurfaceKHR(instance, &info, NULL, &surface));
        CHECK(vkGetPhysicalDeviceSurfaceSupportKHR(physical, family, surface, &shows));
    }
#else
    sdl_window = (SDL_Window *)window;
    if (can_present && SDL_Vulkan_CreateSurface(sdl_window, instance, &surface))
        CHECK(vkGetPhysicalDeviceSurfaceSupportKHR(physical, family, surface, &shows));
    else
        fprintf(stderr, "[VULKAN] no surface: %s\n", SDL_GetError());
#endif
    if (shows) {
        CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &can));
        shows = (can.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT) != 0;
    }
    if (!shows) {
        fprintf(stderr, "[VULKAN] cannot present to this window\n");
        s_fail();
    }
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &format_count, formats);
    window_format = formats[0];
    for (i = 0; i < format_count; i++)          /* the bytes as the game wrote them */
        if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM
            || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM) {
            window_format = formats[i];
            break;
        }
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical, surface, &mode_count, modes);
    for (i = 0; i < mode_count; i++) {
        mailbox |= modes[i] == VK_PRESENT_MODE_MAILBOX_KHR;
        immediate |= modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR;
    }
    /* With vsync: one picture at each refresh, in order. Mailbox (the newest picture
     * at each refresh) showed flicker above 60 fps on a test PC that waiting does not. */
    window_mode = !vsync && immediate ? VK_PRESENT_MODE_IMMEDIATE_KHR : VK_PRESENT_MODE_FIFO_KHR;
    {   /* QPR2_VK_PRESENT=fifo|immediate|mailbox (a test) */
        const char *want = getenv("QPR2_VK_PRESENT");
        if (want && !strcmp(want, "fifo"))
            window_mode = VK_PRESENT_MODE_FIFO_KHR;
        else if (want && !strcmp(want, "immediate") && immediate)
            window_mode = VK_PRESENT_MODE_IMMEDIATE_KHR;
        else if (want && !strcmp(want, "mailbox") && mailbox)
            window_mode = VK_PRESENT_MODE_MAILBOX_KHR;
    }
    pool.queueFamilyIndex = family;
    CHECK(vkCreateCommandPool(device, &pool, NULL, &show_pool));
    cb.commandPool = show_pool;
    cb.commandBufferCount = 1;
    CHECK(vkAllocateCommandBuffers(device, &cb, &show_cb));
    CHECK(vkCreateFence(device, &fence, NULL, &show_fence));
    CHECK(vkCreateSemaphore(device, &semaphore, NULL, &free_image_ready));
    make_swapchain();
    fprintf(stderr, "[VULKAN] presenting to the window, %ux%u, %s\n",
            window_size.width, window_size.height,
            window_mode == VK_PRESENT_MODE_MAILBOX_KHR ? "mailbox"
            : window_mode == VK_PRESENT_MODE_FIFO_KHR ? "waiting for the screen" : "immediate");
}

void VkRenderer_SetTrackPaint(const float paint[3])
{
    static const float none[3] = { 1.0f, 1.0f, 1.0f };

    memcpy(paint_light, paint ? paint : none, sizeof paint_light);
}

void VkRenderer_SetTrackLight(const float scene[3], const float sky[3])
{
    static const float none[3] = { 1.0f, 1.0f, 1.0f };

    memcpy(track_light, scene ? scene : none, sizeof track_light);
    memcpy(sky_light, sky ? sky : none, sizeof sky_light);
}

void VkRenderer_SetTitle(const char *title)
{
#ifdef _WIN32
    if (win_window)
        SetWindowTextA(win_window, title);
#else
    if (sdl_window)
        SDL_SetWindowTitle(sdl_window, title);
#endif
}

void VkRenderer_CloseWindow(void)
{
    if (!surface)
        return;
    vkDeviceWaitIdle(device);
    if (swapchain)
        vkDestroySwapchainKHR(device, swapchain, NULL);
    vkDestroySurfaceKHR(instance, surface, NULL);
    swapchain = VK_NULL_HANDLE;
    surface = VK_NULL_HANDLE;
}

static void window_barrier(VkImage image, VkImageLayout from, VkImageLayout to)
{
    VkMemoryBarrier earlier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    VkImageMemoryBarrier one = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };

    earlier.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    earlier.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    one.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
    one.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
    one.oldLayout = from;
    one.newLayout = to;
    one.srcQueueFamilyIndex = one.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    one.image = image;
    one.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    one.subresourceRange.levelCount = one.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(show_cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                         VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, &earlier, 0, NULL, 1, &one);
}

/* The part of `from` into the rectangle of the window's image, cut to it. */
static void blit_into(VkImage from, uint32_t width, uint32_t height, VkImage into,
                      int x, int y, int w, int h, VkFilter filter)
{
    int left = x < 0 ? 0 : x, top = y < 0 ? 0 : y;
    int right = x + w > (int)window_size.width ? (int)window_size.width : x + w;
    int bottom = y + h > (int)window_size.height ? (int)window_size.height : y + h;
    VkImageBlit blit;

    if (w <= 0 || h <= 0 || right <= left || bottom <= top)
        return;
    memset(&blit, 0, sizeof blit);
    blit.srcSubresource.aspectMask = blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    blit.srcSubresource.layerCount = blit.dstSubresource.layerCount = 1;
    blit.srcOffsets[0].x = (int32_t)((int64_t)(left - x) * width / w);
    blit.srcOffsets[0].y = (int32_t)((int64_t)(top - y) * height / h);
    blit.srcOffsets[1].x = (int32_t)((int64_t)(right - x) * width / w);
    blit.srcOffsets[1].y = (int32_t)((int64_t)(bottom - y) * height / h);
    blit.srcOffsets[1].z = 1;
    blit.dstOffsets[0].x = left;
    blit.dstOffsets[0].y = top;
    blit.dstOffsets[1].x = right;
    blit.dstOffsets[1].y = bottom;
    blit.dstOffsets[1].z = 1;
    vkCmdBlitImage(show_cb, from, VK_IMAGE_LAYOUT_GENERAL, into,
                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, filter);
}

/* Keeps the panel's pixels in an image of their size. */
static void put_panel(const uint32_t *pixels, unsigned width, unsigned height)
{
    VkBufferImageCopy copy;

    if (width != panel_width || height != panel_height) {
        if (panel_width) {
            free_image(&panel_image);
            free_buffer(&panel_buffer);
        }
        panel_width = width;
        panel_height = height;
        make_image(&panel_image, width, height, 1, VK_FORMAT_B8G8R8A8_UNORM,
                   VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT
                   | VK_IMAGE_USAGE_SAMPLED_BIT,    /* make_image makes a view */
                   VK_IMAGE_ASPECT_COLOR_BIT);
        make_buffer(&panel_buffer, (VkDeviceSize)width * height * 4,
                    VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0);
    }
    memcpy(panel_buffer.at, pixels, (size_t)width * height * 4);
    window_barrier(panel_image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    memset(&copy, 0, sizeof copy);
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = width;
    copy.imageExtent.height = height;
    copy.imageExtent.depth = 1;
    vkCmdCopyBufferToImage(show_cb, panel_buffer.buffer, panel_image.image,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
    window_barrier(panel_image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL);
}

int VkRenderer_Present(const VkWindowPicture *picture)
{
    Target *r = screen_target();
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkSubmitInfo info = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkPresentInfoKHR present = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    VkPipelineStageFlags wait_at = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSurfaceCapabilitiesKHR can;
    VkClearColorValue black = { { 0.0f, 0.0f, 0.0f, 1.0f } };
    VkImageSubresourceRange whole = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    VkImage into;
    VkResult result;
    uint32_t index;
    int rect[4];

    if (!r || !surface)
        return 0;
    CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &can));
    if (window_stale || size_now(&can).width != window_size.width
        || size_now(&can).height != window_size.height)
        make_swapchain();
    if (!swapchain)
        return 0;                           /* minimized */
    if (show_pending) {
        CHECK(vkWaitForFences(device, 1, &show_fence, VK_TRUE, UINT64_MAX));
        CHECK(vkResetFences(device, 1, &show_fence));
        show_pending = 0;
    }
    result = vkAcquireNextImageKHR(device, swapchain, 100000000u, free_image_ready,
                                   VK_NULL_HANDLE, &index);
    if (result == VK_ERROR_OUT_OF_DATE_KHR)
        window_stale = 1;
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) {
        if (result != VK_TIMEOUT && result != VK_NOT_READY && result != VK_ERROR_OUT_OF_DATE_KHR)
            CHECK(result);
        return 0;
    }
    into = window_images[index];

    CHECK(vkResetCommandPool(device, show_pool, 0));
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    CHECK(vkBeginCommandBuffer(show_cb, &begin));
    window_barrier(into, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    vkCmdClearColorImage(show_cb, into, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &whole);
    window_barrier(into, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    picture->place(window_size.width, window_size.height, r->width, r->height, rect);
    blit_into(atmo_source(r), r->width, r->height, into, rect[0], rect[1], rect[2], rect[3],
              picture->sharp ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
    if (picture->panel) {
        put_panel(picture->panel, picture->panel_width, picture->panel_height);
        window_barrier(into, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        blit_into(panel_image.image, panel_width, panel_height, into,
                  rect[0] + (int)(picture->panel_place[0] * (float)rect[2]),
                  rect[1] + (int)(picture->panel_place[1] * (float)rect[3]),
                  (int)(picture->panel_place[2] * (float)rect[2]),
                  (int)(picture->panel_place[3] * (float)rect[3]), VK_FILTER_LINEAR);
    }
    /* also keeps the next frame from drawing over our picture while it is read */
    window_barrier(into, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    CHECK(vkEndCommandBuffer(show_cb));

    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &free_image_ready;
    info.pWaitDstStageMask = &wait_at;
    info.commandBufferCount = 1;
    info.pCommandBuffers = &show_cb;
    info.signalSemaphoreCount = 1;
    info.pSignalSemaphores = &drawn[index];
    CHECK(vkQueueSubmit(queue, 1, &info, show_fence));
    show_pending = 1;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &drawn[index];
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain;
    present.pImageIndices = &index;
    result = vkQueuePresentKHR(queue, &present);
    {   /* QPR2_SMOOTH_LOG=5: which window image each picture went to and when it was handed over */
        static int on = -1, number;
        if (on < 0)
            on = getenv("QPR2_SMOOTH_LOG") && !strcmp(getenv("QPR2_SMOOTH_LOG"), "5");
        if (on && ++number > 1200 && number <= 1500)
            fprintf(stderr, "[SHOWN] #%d image %u result %d\n", number, index, (int)result);
    }
    if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_SUBOPTIMAL_KHR) {
        window_stale = 1;
        return result == VK_SUBOPTIMAL_KHR;
    }
    CHECK(result);
    return 1;
}
