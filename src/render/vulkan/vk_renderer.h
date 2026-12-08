/* Our renderer on Vulkan (docs\vulkan.md). It takes the same records as the
 * Direct3D 11 one and offers renderer.h's Renderer_BeginFrame, Renderer_Record,
 * Renderer_Save, Renderer_Stats and Renderer_Visibility; below is what differs.
 * One thread, one renderer. So far it draws without a window.
 *
 * QPR2_VK_VALIDATE=1 turns on Vulkan's own checks (needs the SDK). */
#ifndef QPR2_VK_RENDERER_H
#define QPR2_VK_RENDERER_H

#include "../renderer.h"

/* `folder` keeps built shaders and the driver's pipeline cache between runs.
 * `fail` is called when something is refused; it must not return. */
void VkRenderer_Create(unsigned scale, const char *folder, void (*fail)(void));
/* Sends the frame to the card. Renderer_BeginFrame, records, this. */
void VkRenderer_EndFrame(void);
/* The card's time for the latest frame it has reported; below 0 until then. */
double VkRenderer_GpuMs(void);
void VkRenderer_ScreenSize(unsigned *width, unsigned *height);
/* Complaints of Vulkan's checks so far. */
unsigned VkRenderer_Complaints(void);
/* Waits for the card and writes the pipeline cache. */
void VkRenderer_Close(void);

#endif
