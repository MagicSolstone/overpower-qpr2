/* Our own objects in the game's 3D scene, from PC memory: what to draw and where
 * the camera is. Drawing them is each renderer's business (world_layer.c for the
 * recomp's older one, vulkan\vk_scenery.inc for ours). Nothing here may need
 * Windows or a graphics interface.
 *
 *   QPR2_SCENERY=dir   dir\<track>.scenery (tools\make_scenery.py) and
 *                      dir\<track>.ground (tools\make_ground.py) */
#ifndef QPR2_SCENERY_H
#define QPR2_SCENERY_H

/* As the shaders declare them. */
typedef struct { float position[3], height, yaw, colour[3]; } SceneryInstance;
typedef struct { float position[3], pad0, normal[3], pad1, colour[3], tinted; } SceneryVertex;

/* One view of the game's, as far as its draws have shown it. Start with zeros. */
typedef struct {
    int sky, known;
    float rows[16], scale[3], offset[3];    /* c96..c99, c58, c59 */
} SceneryCamera;

typedef struct {
    const SceneryInstance *instances;       /* objects, all of one shape */
    unsigned count;
    const SceneryVertex *shape;
    unsigned shape_vertices;
    const SceneryVertex *ground;            /* placed by `identity` */
    unsigned ground_vertices;
    const SceneryInstance *identity;
    unsigned version;                       /* changes when any of it does */
} SceneryData;

typedef struct {
    /* Each depth-tested draw on screen. `world`: its shader places points with
     * the matrix in c96..c99. */
    void (*look)(SceneryCamera *camera, const float (*constants)[4], int world,
                 int writes_depth, int blended);
    /* What to draw in this view; 0 while the camera is unknown or there is
     * nothing for this track. */
    int (*data)(const SceneryCamera *camera, SceneryData *out);
} Scenery;

/* NULL unless QPR2_SCENERY names a folder. */
const Scenery *Scenery_Open(void);

#endif
