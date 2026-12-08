/* Our renderer: draws the records of capture_format.h with Direct3D 11. The
 * game uses it live (live.c), tools\replay.c from a file. This interface is
 * all either knows of how it draws. One thread, one renderer. */
#ifndef QPR2_RENDERER_H
#define QPR2_RENDERER_H

#include "capture_format.h"

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;

/* `fail` is called when the card refuses something; it must not return. */
void Renderer_Create(struct ID3D11Device *device, struct ID3D11DeviceContext *context,
                     unsigned scale, void (*fail)(void));

void Renderer_BeginFrame(void);
/* The records in order. The bodies must stay put until the frame ends. */
void Renderer_Record(uint32_t type, const void *body, uint32_t bytes);

/* The picture the frame was drawn into: the largest one it touched. */
struct ID3D11ShaderResourceView *Renderer_Screen(unsigned *width, unsigned *height);
int Renderer_Save(const char *path);    /* that picture as a BMP file */

/* The pixels the latest answered run of a visibility test counted, at the
 * game's own resolution; -1 before the first. Any thread may ask. */
long Renderer_Visibility(unsigned test);

typedef struct {
    unsigned draws, skipped, triangles, uploads, upload_bytes, constant_updates,
             textures_made;
} RendererStats;
const RendererStats *Renderer_Stats(void);      /* of the current frame */

#endif
