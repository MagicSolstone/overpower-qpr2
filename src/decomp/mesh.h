/* The game's model parts. Most draws in a race come from MeshPart_Draw. */
#ifndef QPR2_MESH_H
#define QPR2_MESH_H

#include <stdint.h>

/* One part of a model, as laid out in memory. Its vertices and indices are in
 * three groups, drawn in this order: a triangle list, then two runs of
 * equal-length triangle strips. Fields named `unknown` are not used here. */
typedef struct {
    uint32_t unknown_00[3];
    uint32_t list_triangles;        /* +0x0C */
    uint32_t list_indices;          /* +0x10: indices the list group occupies */
    uint32_t list_vertices;         /* +0x14: 0 means there is no list group */
    uint32_t strip_count;           /* +0x18 */
    uint32_t strip_length;          /* +0x1C: indices in each strip */
    uint32_t unknown_20[2];
    uint32_t strip_vertices;        /* +0x28 */
    uint32_t spaced_count;          /* +0x2C: strips stored with one spare index */
    uint32_t spaced_length;         /* +0x30: indices stored for each of them */
    uint32_t unknown_34[4];
    uint32_t index_buffer;          /* +0x44 */
    uint32_t unknown_48;
    uint32_t base_vertex;           /* +0x4C */
} MeshPart;

void MeshPart_Draw(const MeshPart *part);      /* 0x0011B510 */

#endif
