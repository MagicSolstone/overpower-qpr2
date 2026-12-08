/* Drawing a model part: 0x0011B510. */
#include "d3d.h"
#include "guest.h"
#include "mesh.h"

/* Where the library keeps the address of the current indices (set by
 * D3DDevice_SetIndices). */
#define LIB_INDEX_DATA 0x001A5F98u

#define TRIANGLE_LIST  5u
#define TRIANGLE_STRIP 6u

void MeshPart_Draw(const MeshPart *part)
{
    uint32_t base = part->base_vertex, first = 0, i;

    if (part->list_vertices) {
        D3DDevice_SetIndices(part->index_buffer, base);
        D3DDevice_DrawIndexedVertices(TRIANGLE_LIST, part->list_triangles * 3,
                                      G32(LIB_INDEX_DATA));
        first = part->list_indices;
        base += part->list_vertices;
    }

    if (part->strip_count) {
        D3DDevice_SetIndices(part->index_buffer, base);
        for (i = 0; i < part->strip_count; i++) {
            D3DDevice_DrawIndexedVertices(TRIANGLE_STRIP, part->strip_length,
                                          G32(LIB_INDEX_DATA) + first * 2);
            first += part->strip_length;
        }
        base += part->strip_vertices;
    }

    if (part->spaced_count) {
        D3DDevice_SetIndices(part->index_buffer, base);
        for (i = 0; i < part->spaced_count; i++) {
            D3DDevice_DrawIndexedVertices(TRIANGLE_STRIP, part->spaced_length - 1,
                                          G32(LIB_INDEX_DATA) + first * 2);
            first += part->spaced_length;
        }
    }
}
