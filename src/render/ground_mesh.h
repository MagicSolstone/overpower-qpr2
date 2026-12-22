/* The triangles of a tiled ground (ground_grid.h, QGT1) round the camera: full
 * detail near, every 4th, 8th, 16th or 32nd height farther off, out to where the
 * fog ends. Each corner also says what it is on the next coarser level and where
 * it goes over to that, so that no level is seen to change, and which surfaces are
 * round it, for the renderer to blend their textures. Nothing here touches the game
 * or a graphics interface (tools\ground_test.c). */
#ifndef QPR2_GROUND_MESH_H
#define QPR2_GROUND_MESH_H

#include "ground_grid.h"
#include "scenery.h"

/* The camera's tile and this many to each side are drawn with every height, then
 * every 4th, every 8th, every 16th, and every 32nd beyond. At least FAR tiles are
 * drawn (768 m and more of 128 m tiles: past a track's usual fog), at most MOST
 * (5 km). Each is at least two more than the one before (ground_mesh.c, FADE). */
#define GROUND_NEAR_TILES 2
#define GROUND_MIDDLE_TILES 4
#define GROUND_FAR_TILES 6
#define GROUND_WIDE_TILES 16
#define GROUND_MOST_TILES 40

/* Vertices, and three numbers of them for each triangle, in one block that starts at `vertex`: free that. */
typedef struct {
    GroundVertex *vertex;
    const uint32_t *index;
    size_t vertices, indices;
} GroundMesh;

/* Each tile as last made. It depends only on its level, so most stay the same as the camera moves on: without this a
 * far view was rebuilt whole, 80 ms every time the camera crossed into another tile. Zero it before first use. */
typedef struct {
    int level;
    uint32_t vertices, indices, *index;
    GroundVertex *vertex;
} GroundMeshTile;
typedef struct {
    GroundMeshTile *tile;
    unsigned tiles;
} GroundMeshCache;

/* Empties it: when the ground itself has changed. */
void GroundMesh_Forget(GroundMeshCache *cache);

/* The tiles up to `far` from tile near_x, near_z (which may be off the map). 0, and nothing to free, if there are none. */
int GroundMesh_Build(GroundGrid *g, int near_x, int near_z, int far, GroundMeshCache *cache, GroundMesh *mesh);

/* How far a vertex has gone over to its `later` self, 0 to 1, for a camera over x, z: as the shader has it. The camera
 * must be over the tile the mesh was made round, or be moved to its nearest edge. */
float GroundMesh_Fade(const GroundVertex *v, float x, float z);

/* Without the going over, as SceneryVertex, one for each of mesh->indices: for the recomp's older renderer. */
void GroundMesh_Expand(const GroundMesh *mesh, SceneryVertex *out);

/* Where no sunlight reaches: side x side bytes, 0 lit to 255 shaded, over the
 * square of the ground, rows along x from z0. What objects shade is read from
 * `file` ("QSHD", u32 side, the bytes; the Studio writes it); what the hills
 * shade is worked out here from the heights. NULL, and no shadows at all, when
 * there is no such file. The caller frees it. */
uint8_t *GroundShadow_Make(GroundGrid *g, const char *file, unsigned *side);

#endif
