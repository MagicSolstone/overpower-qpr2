/* Hands your replacement textures (replacements.c) to the recomp's renderer,
 * which draws them in place of the game's. The game keeps its originals, so the
 * size of a replacement does not count against the console's memory. */
#include "nv2a_gpu_raster.h"
#include "hd_textures.h"
#include "replacements.h"

#ifdef _WIN32
/* Called by the renderer, on its own thread. */
static int find(const uint8_t *level0, size_t bytes, NvGpuReplacement *out)
{
    return Replacements_Find(level0, bytes, &out->width, &out->height, &out->pixels);
}

void HdTextures_Init(void)
{
    if (Replacements_Open())
        nv_gpu_set_texture_replacer(find);
}
#else
/* Only ours draws here, and it asks for replacements itself. */
void HdTextures_Init(void)
{
    Replacements_Open();
}
#endif
