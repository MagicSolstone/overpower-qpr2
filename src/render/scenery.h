/* Our own objects in the game's 3D scene, from PC memory: what to draw and where
 * the camera is. Drawing them is each renderer's business (world_layer.c for the
 * recomp's older one, vulkan\vk_scenery.inc for ours). Nothing here may need
 * Windows or a graphics interface.
 *
 *   QPR2_SCENERY=dir   dir\<track>.scenery (tools\make_scenery.py)
 * The ground is own_ground.h's. */
#ifndef QPR2_SCENERY_H
#define QPR2_SCENERY_H

#include <stddef.h>
#include "cameras.h"
#include <stdint.h>

/* As the shaders declare them. */
typedef struct { float position[3], height, yaw, colour[3]; } SceneryInstance;
typedef struct { float position[3], pad0, normal[3], pad1, colour[3], tinted, extra[8]; } SceneryVertex;
/* `tinted`: 0 the vertex's own colour, 1 the instance's, or this for textured
 * ground, `colour` then being the shares of sand, grass and dirt, `pad0` of
 * snow, `pad1` of mud, `tinted` - SCENERY_TEXTURED of tarmac and `extra` of
 * ice, wood, sand bank, rock face, moss, gravel, concrete and rocky snow. */
#define SCENERY_TEXTURED 2.0f

/* A corner of a tiled ground (ground_mesh.h). `share`: a byte for each surface, 255 being all of it, in the order the
 * line above has them; what they leave is rock. The normal is its x and z, 32767 being 1. Between the two distances of
 * `fade` (quarters of a metre, 16 bits each, along x or z, whichever is more) it goes over to what the names with
 * `later` say: what it is at the next coarser level. */
typedef struct {
    float position[3], later;
    uint32_t normal, later_normal, fade, unused, share[4], later_share[4];     /* 64 bytes, each four on 16 */
} GroundVertex;

/* One view of the game's, as far as its draws have shown it. Start with zeros. */
typedef struct {
    int sky, known;
    int place;                              /* the quarter of the screen, 0 to 3 */
    int split;                              /* and whether it is only a part of it */
    float sky_rows[16];                     /* the sky's c96..c99 */
    float rows[16], scale[3], offset[3];    /* c96..c99, c58, c59 */
    /* The game's fog: it shows saturate(w * fog[0] + fog[1]) of a point's own
     * colour and the rest of fog_colour, w being the distance along the view. */
    float fog[2], fog_colour[3];
    /* The track's light, as the game's lit draws carry it. */
    float ambient[3], sun[3];
} SceneryCamera;

typedef struct {
    const SceneryInstance *instances;       /* objects, all of one shape */
    unsigned count;
    const SceneryVertex *shape;
    unsigned shape_vertices;
    /* placed by `identity`: ground_vertices of SceneryVertex, three a triangle; or, with ground_indices, of
     * GroundVertex, and after them so many numbers (32 bits) of them, three a triangle */
    const void *ground;
    /* the trails (roads.h) as the pixel shader reads them; never NULL */
    const void *road_segments, *road_cells;
    size_t road_segment_bytes, road_cell_bytes;
    unsigned ground_vertices, ground_indices;
    const SceneryInstance *identity;
    /* Each view has ground of its own, round its own camera: `view` is which,
     * `ground_version` changes when that one does, `shared` when the objects,
     * trails or shape do, and `version` when either does. */
    unsigned version, shared, ground_version, view;
    /* The tile the ground was made round, and which map it is of: one of another
     * map, or of far away, must not be drawn while this is brought to the card. */
    int near_x, near_z;
    unsigned map;
    float tile_side;                        /* metres, counted from shadow_x0, shadow_z0; 0: not in tiles */
    /* The ground's shadows (ground_mesh.h): shadow_side^2 bytes over the square
     * from shadow_x0, shadow_z0, one metre being shadow_per of its width; side 0
     * when there are none. shadow_version changes with them. */
    const uint8_t *shadow;
    unsigned shadow_side, shadow_version;
    float shadow_x0, shadow_z0, shadow_per;
} SceneryData;

/* The lowest the ground is in and around each square of `cell` metres, for telling what it hides from sight
 * (vulkan\vk_hidden.inc): rows along x from x0, z0. Hills count up to `reach` metres from the eye. */
typedef struct {
    const float *low;
    unsigned columns, rows, version;
    float x0, z0, cell, reach;
} LowGround;

typedef struct {
    /* Each depth-tested draw on screen. `world`: its shader places points with
     * the matrix in c96..c99. `lit`: it lights them with c101 to c103. `fog`:
     * the draw's fog colour (ARGB), or NULL if it has no fog or is not known. */
    void (*look)(SceneryCamera *camera, const float (*constants)[4], int world, int lit,
                 int writes_depth, int blended, const uint32_t *fog);
    /* What to draw in this view; 0 while the camera is unknown or there is
     * nothing for this track. `last`: do not wait for a later draw to bring
     * the camera; make it out from the sky if need be (ground_camera.h). */
    int (*data)(SceneryCamera *camera, SceneryData *out, int last);    /* always fills its light */
    /* The low ground of the chosen map, once it is drawn; 0 if it has none that we know of. */
    int (*low)(const SceneryCamera *camera, LowGround *out);
} Scenery;

/* The quads to shadow (cameras.h); none unless the chosen map's ground is our own, where
 * the game shadows none itself. For the game's thread, as it finishes a frame. */
int Scenery_Quads(QuadPlace *out);

/* Where the game's cameras were in the frame about to be drawn (CAPTURE_CAMERAS); count 0: the frame does not say, and
 * they are asked for where they are by now, which is a frame or two later. */
void Scenery_FrameCameras(const GameCamera *cameras, int count);

/* Always there: a custom track may bring ground of its own. */
const Scenery *Scenery_Open(void);

#endif
