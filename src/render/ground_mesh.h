/* The triangles of a tiled ground (ground_grid.h, QGT1) round the camera: full
 * detail near, every 4th, 8th, 16th or 32nd height farther off, out to where the
 * fog ends, with the edges between the levels stitched so no gap shows. Each corner says which surfaces are round it,
 * for the renderer to blend their textures. Nothing here touches the game or a
 * graphics interface (tools\ground_test.c). */
#ifndef QPR2_GROUND_MESH_H
#define QPR2_GROUND_MESH_H

#include "ground_grid.h"
#include "scenery.h"

/* The camera's tile and this many to each side are drawn with every height, then
 * every 4th, every 8th, every 16th, and every 32nd beyond. At least FAR tiles are
 * drawn (768 m and more of 128 m tiles: past a track's usual fog), at most MOST
 * (5 km). */
#define GROUND_NEAR_TILES 1
#define GROUND_MIDDLE_TILES 3
#define GROUND_FAR_TILES 6
#define GROUND_WIDE_TILES 16
#define GROUND_MOST_TILES 40

/* The vertices of each tile as last built. A tile's depend only on how widely
 * it and the tiles round it are drawn, so most stay the same as the camera moves
 * on: without this a far view was rebuilt whole, 80 ms every time the camera
 * crossed into another tile. Zero it before first use. */
typedef struct {
    uint64_t steps;
    unsigned count;
    SceneryVertex *vertex;
} GroundMeshTile;
typedef struct {
    GroundMeshTile *tile;
    unsigned tiles;
} GroundMeshCache;

/* Empties it: when the ground itself has changed. */
void GroundMesh_Forget(GroundMeshCache *cache);

/* The most vertices GroundMesh_Build can write for a camera over tile
 * near_x, near_z (which may be off the map). */
size_t GroundMesh_Most(const GroundGrid *g, int near_x, int near_z, int far);

/* Writes triangles, three vertices each, and returns how many vertices. Their
 * `colour` is the share of sand, grass and dirt round the corner (the rest is
 * rock) and `tinted` is SCENERY_TEXTURED. Tiles up to `far` from the camera's
 * are drawn. `cache` may be NULL. */
size_t GroundMesh_Build(GroundGrid *g, int near_x, int near_z, int far, GroundMeshCache *cache, SceneryVertex *mesh);

/* Where no sunlight reaches: side x side bytes, 0 lit to 255 shaded, over the
 * square of the ground, rows along x from z0. What objects shade is read from
 * `file` ("QSHD", u32 side, the bytes; the Studio writes it); what the hills
 * shade is worked out here from the heights. NULL, and no shadows at all, when
 * there is no such file. The caller frees it. */
uint8_t *GroundShadow_Make(GroundGrid *g, const char *file, unsigned *side);

#endif
