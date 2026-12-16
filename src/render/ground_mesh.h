/* The triangles of a tiled ground (ground_grid.h, QGT1) round the camera: full
 * detail near, every 4th or 8th height farther off, with the edges between the
 * levels stitched so no gap shows. Each corner says which surfaces are round it,
 * for the renderer to blend their textures. Nothing here touches the game or a
 * graphics interface (tools\ground_test.c). */
#ifndef QPR2_GROUND_MESH_H
#define QPR2_GROUND_MESH_H

#include "ground_grid.h"
#include "scenery.h"

/* The camera's tile and this many to each side are drawn with every height, then
 * every 4th, then every 8th. 768 m and more: past the fog. */
#define GROUND_NEAR_TILES 1
#define GROUND_MIDDLE_TILES 3
#define GROUND_FAR_TILES 6

/* The most vertices GroundMesh_Build can write for a camera over tile
 * near_x, near_z (which may be off the map). */
size_t GroundMesh_Most(const GroundGrid *g, int near_x, int near_z);

/* Writes triangles, three vertices each, and returns how many vertices. Their
 * `colour` is the share of sand, grass and dirt round the corner (the rest is
 * rock) and `tinted` is SCENERY_TEXTURED. */
size_t GroundMesh_Build(GroundGrid *g, int near_x, int near_z, SceneryVertex *mesh);

#endif
