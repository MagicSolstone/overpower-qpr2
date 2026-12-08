/* Our renderer on Vulkan (docs\vulkan.md). It takes the same records as the
 * Direct3D 11 one (renderer.h) under its own names, so that the game can hold
 * both. One thread, one renderer; only VkRenderer_Visibility may be asked from
 * another.
 *
 * It has no window of its own: tools\replay_vk.c saves its picture, and in the
 * game it is put into textures the game's window shows.
 *
 * QPR2_VK_VALIDATE=1 turns on Vulkan's own checks (needs the SDK). */
#ifndef QPR2_VK_RENDERER_H
#define QPR2_VK_RENDERER_H

#include "../renderer.h"

/* `folder` keeps built shaders and the driver's pipeline cache between runs.
 * `luid`, if not NULL, is the 8-byte Windows name of the card to draw on.
 * `fail` is called when something is refused; it must not return. */
void VkRenderer_Create(unsigned scale, const char *folder, const uint8_t *luid,
                       void (*fail)(void));

void VkRenderer_BeginFrame(void);
/* The records in order. The bodies must stay put until the frame ends. */
void VkRenderer_Record(uint32_t type, const void *body, uint32_t bytes);
/* Sends the frame to the card. */
void VkRenderer_EndFrame(void);

#ifdef _WIN32
/* Direct3D 11 textures with keyed mutexes, named by their shared handles, that
 * the picture can be put into. R8G8B8A8, all of one size. */
void VkRenderer_ShareWith(void *const *handles, unsigned count, unsigned width, unsigned height);
/* Copies the finished frame's picture into one of them, taking its mutex with
 * `take` and leaving it with `leave`, and returns once the card has done it.
 * 0, without waiting, when nothing has been drawn yet or the other side holds
 * that picture. */
int VkRenderer_Show(unsigned index, uint64_t take, uint64_t leave);
#endif

int VkRenderer_Save(const char *path);          /* the picture as a BMP file */
long VkRenderer_Visibility(unsigned test);      /* as Renderer_Visibility */
const RendererStats *VkRenderer_Stats(void);    /* of the current frame */
/* The card's time for the latest frame it has reported; below 0 until then. */
double VkRenderer_GpuMs(void);
void VkRenderer_ScreenSize(unsigned *width, unsigned *height);
/* Complaints of Vulkan's checks so far. */
unsigned VkRenderer_Complaints(void);
/* Waits for the card and writes the pipeline cache. */
void VkRenderer_Close(void);

#endif
