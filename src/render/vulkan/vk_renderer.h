/* Our renderer on Vulkan (docs\vulkan.md). It takes the same records as the
 * Direct3D 11 one (renderer.h) under its own names, so that the game can hold
 * both. One thread, one renderer; only VkRenderer_Visibility may be asked from
 * another.
 *
 * It needs no window: tools\replay_vk.c saves its picture. In the game it takes
 * over the game's window and presents to it.
 *
 * QPR2_VK_VALIDATE=1 turns on Vulkan's own checks (needs the SDK). */
#ifndef QPR2_VK_RENDERER_H
#define QPR2_VK_RENDERER_H

#include "../renderer.h"
#include "../scenery.h"

/* `folder` keeps built shaders and the driver's pipeline cache between runs.
 * `fail` is called when something is refused; it must not return. */
void VkRenderer_Create(unsigned scale, const char *folder, void (*fail)(void));

/* Objects of our own to draw in the game's scene; NULL for none. */
void VkRenderer_SetScenery(const Scenery *scenery);

void VkRenderer_BeginFrame(void);
/* Where the frame's quads are, found in all of its records (CAPTURE_QUADS): before the first. */
void VkRenderer_TakeQuads(const uint8_t *records, size_t used);
/* The records in order. The bodies must stay put until the frame ends. */
void VkRenderer_Record(uint32_t type, const void *body, uint32_t bytes);
/* Sends the frame to the card. */
void VkRenderer_EndFrame(void);

/* Presents to a window from here on (an HWND on Windows; no other system yet).
 * Nothing else may be presenting to it. */
void VkRenderer_OpenWindow(void *window, int vsync);

/* Lets go of the window, so that something else can present to it. */
void VkRenderer_CloseWindow(void);
void VkRenderer_SetTrackLight(const float scene[3], const float sky[3]);   /* what a custom track multiplies its scene by, and its sky besides; NULL: nothing */
/* How bright its light is against that of the track it is made from, for what the game draws with light painted on; NULL: the same. */
void VkRenderer_SetTrackPaint(const float paint[3]);
/* A custom track's lamps: x, y, z, radius, red, green, blue, 0 for each (the colour with its brightness in it). */
#define TRACK_LAMPS 64
void VkRenderer_SetTrackLamps(const float (*lamps)[8], int count);
/* A custom track's water (water.h); NULL: none. */
void VkRenderer_SetTrackWater(const void *water);
void VkRenderer_SetLook(const char *what, int value);   /* atmosphere, bloom, grade, fxaa, sharpen or sky, at once */
void VkRenderer_SetTitle(const char *title);       /* the window's title, from any thread */

typedef struct {
    /* Where a picture goes in a window: left, top, width, height. */
    void (*place)(unsigned window_width, unsigned window_height,
                  unsigned width, unsigned height, int *rect);
    int sharp;                  /* hard pixel edges when stretched */
    const uint32_t *panel;      /* a B8G8R8X8 panel over the picture, or NULL */
    unsigned panel_width, panel_height;
    float panel_place[4];       /* left, top, width, height in the picture's */
} VkWindowPicture;

/* Puts the finished frame's picture on the window, black around it. 0 when
 * there is nothing to show or nowhere to (minimized, resizing). */
int VkRenderer_Present(const VkWindowPicture *picture);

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
