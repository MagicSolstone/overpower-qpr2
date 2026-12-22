/* Leaves out what stands wholly behind a hill, or beside the view. Part of vk_scenery.inc.
 *
 * The game draws every object within the draw distance, and our ground goes in after them (it needs a draw of theirs to
 * know the camera), so what a mountain hides was drawn in full and then covered, in every picture. Here the ground's low
 * heights (scenery.h, LowGround) give, for a direction from the eye, how steep the hills rise up to each distance; an
 * object is left out when the hills before it rise above its top in every direction it covers. Always on the safe side:
 * the heights are the lowest around, and what is not known for certain is drawn.
 *
 *   QPR2_DRAW_HIDDEN=1   draws everything, as before */
#define WAYS       2048                 /* directions round the eye */
#define RINGS      256                  /* distances in each */
#define RING_FIRST 8.0f

static struct {
    double eye[3];
    unsigned version, stamp;
    int rings, known, off;
    float ring[RINGS];                  /* how far off */
    unsigned way_of[WAYS];              /* the stamp it was worked out for */
    float rise[WAYS][RINGS];            /* the steepest the hills rise up to there, height over distance */
    LowGround low;
    float rows[16];                     /* the camera's, and undone: from what a draw's rows say to the track */
    double back[9], from[16];
    unsigned looked, unclear, behind, beside, frames;
} hills;

/* Whether the program does nothing to a point but place it with c96..c99: only then does the box round a model's points
 * hold what is drawn of it. All that meets those rows must be the point itself, or a copy of it. */
static int only_places(const Shader *vs)
{
    uint32_t input = 99, i;
    int copy[13] = { 0 }, met = 0, k;

    if (!vs->world || vs->bends || !plain_points(vs))
        return 0;
    for (i = 0; i < vs->length && vs->declaration[i] != 0xFFFFFFFFu; i++)
        if (vs->declaration[i] >> 29 == 2) {
            input = vs->declaration[i] & 31;
            break;
        }
    for (i = 0; i + 4 <= vs->words; i += 4) {           /* the fields as vsh_hlsl.c reads them */
        const uint32_t *ins = &vs->program[i];
        uint32_t constant = ins[1] >> 13 & 255, vertex = ins[1] >> 9 & 15;
        uint32_t mac = ins[1] >> 21 & 15, ilu = ins[1] >> 25 & 7, to = ins[3] >> 20 & 15;
        uint32_t kind[3] = { ins[2] >> 26 & 3, ins[2] >> 11 & 3, ins[3] >> 28 & 3 };
        uint32_t reg[3] = { ins[2] >> 28 & 15, ins[2] >> 13 & 15, (ins[2] & 3) << 2 | ins[3] >> 30 };
        int rows = 0, points = 0;

        for (k = 0; k < 3; k++) {
            int used = k == 0 ? mac != 0 : k == 1 ? mac == 2 || (mac >= 4 && mac <= 12)
                                                  : ilu != 0 || mac == 3 || mac == 4;
            if (!used)
                continue;
            rows |= kind[k] == 3 && constant >= 96 && constant <= 99;
            points |= (kind[k] == 2 && vertex == input) || (kind[k] == 1 && reg[k] < 12 && copy[reg[k]] == 1);
        }
        if (rows) {
            if (!points || mac < 5 || mac > 7)          /* a product with the point, one row at a time */
                return 0;
            met |= 1 << (constant - 96);
        }
        if (mac && mac != 13 && to < 12 && ins[3] >> 24 & 15)      /* what the register holds from here on */
            copy[to] = mac == 1 && copy[to] != 2
                       && ((kind[0] == 2 && vertex == input && (ins[1] & 255) == 0x1B)
                           || (kind[0] == 3 && !(ins[3] >> 24 & 14))) ? (kind[0] == 2 ? 1 : copy[to]) : 2;
        if (ilu && ins[3] >> 16 & 15 && (mac ? 1 : to) < 12)
            copy[mac ? 1 : to] = 2;
        if (ins[3] & 1)
            break;
    }
    return (met & 11) == 11;            /* across, up and along */
}

static float low_at(double x, double z)
{
    const LowGround *g = &hills.low;
    double c = (x - g->x0) / g->cell, r = (z - g->z0) / g->cell;

    if (!(c >= 0 && r >= 0 && c < g->columns && r < g->rows))
        return -1e9f;
    return g->low[(size_t)r * g->columns + (size_t)c];
}

/* The hills as seen from this view's eye, begun anew when that or the ground is another. */
static int look_from(const SceneryCamera *camera)
{
    int i, j;

    if (hills.known && !memcmp(hills.rows, camera->rows, sizeof hills.rows))
        return hills.known > 0;
    memcpy(hills.rows, camera->rows, sizeof hills.rows);
    hills.known = -1;
    GroundCamera_Eye(camera->rows, hills.eye);
    from_eye(camera->rows, hills.eye, hills.from);
    {   /* rows across, up and along, undone (place_of does the same for one draw) */
        static const int use[3] = { 0, 1, 3 };
        double a[9], det, *b = hills.back;

        for (i = 0; i < 3; i++)
            for (j = 0; j < 3; j++)
                a[i * 3 + j] = hills.from[use[i] * 4 + j];
        for (i = 0; i < 3; i++)
            for (j = 0; j < 3; j++) {
                int r = (j + 1) % 3, s = (j + 2) % 3, c = (i + 1) % 3, e = (i + 2) % 3;
                b[i * 3 + j] = a[r * 3 + c] * a[s * 3 + e] - a[r * 3 + e] * a[s * 3 + c];
            }
        det = a[0] * b[0] + a[1] * b[3] + a[2] * b[6];
        if (!(fabs(det) > 1e-9) || !isfinite(hills.eye[0] + hills.eye[1] + hills.eye[2]))
            return 0;
        for (i = 0; i < 9; i++)
            b[i] /= det;
    }
    if (!scenery->low || !scenery->low(camera, &hills.low))
        return 0;
    if (hills.version != hills.low.version || !hills.rings) {
        float at = RING_FIRST;

        hills.version = hills.low.version;
        for (hills.rings = 0; hills.rings < RINGS && at < hills.low.reach; hills.rings++) {
            hills.ring[hills.rings] = at;
            at += at * 0.03f > hills.low.cell * 0.5f ? at * 0.03f : hills.low.cell * 0.5f;
        }
    }
    hills.stamp++;
    hills.known = 1;
    return 1;
}

static const float *way(int which)
{
    float *rise = hills.rise[which &= WAYS - 1], most = -1e9f;
    double angle, x, z;
    int i;

    if (hills.way_of[which] == hills.stamp)
        return rise;
    hills.way_of[which] = hills.stamp;
    angle = which * (2 * 3.14159265358979 / WAYS);
    x = sin(angle);
    z = cos(angle);
    for (i = 0; i < hills.rings; i++) {
        float up = (float)((low_at(hills.eye[0] + x * hills.ring[i], hills.eye[2] + z * hills.ring[i]) - hills.eye[1])
                           / hills.ring[i]);
        if (up > most)
            most = up;
        rise[i] = most;
    }
    return rise;
}

/* Whether nothing of a draw can be seen. */
static int is_hidden(const CaptureDraw *d, const Shader *vs, const float (*rows)[4])
{
    uint32_t blob = d->stream_blob[0];
    const Piece *p;
    double middle[3], half[3], flat, wide, from, turn, spread, top;
    uint32_t area[4];
    int i, j, k, first, last, ring;

    /* What is see-through is always drawn (leaves, a rider just put back, the display): little is won by leaving it out. */
    if (hills.off || d->blend || d->alpha_test || !vs->world || vs->bends || !extra.camera.known || test_open || !d->depth_test || !d->vertices || !blob
        || blob & BLOB_PASSING || blob >= BLOB_IDS || d->target.width != 640 || d->target.height != 480)
        return 0;
    Draw_Area(&d->target, d->viewport, area);
    if (memcmp(area, extra.area, sizeof area))
        return 0;
    hills.looked++;
    if (!vs->places) {
        hills.unclear++;
        return 0;
    }
    if (!look_from(&extra.camera))
        return 0;
    measure(&pieces[blob], vs, blob_of(blob), d->stream_stride[0], d->vertices);
    p = &pieces[blob];
    if (p->measured != 1) {
        hills.unclear++;
        return 0;
    }
    /* the box round it on the track, from the eye */
    for (i = 0; i < 3; i++) {
        double m[4];

        for (k = 0; k < 4; k++) {
            m[k] = 0;
            for (j = 0; j < 3; j++) {
                static const int use[3] = { 0, 1, 3 };
                m[k] += hills.back[i * 3 + j] * (rows[96 + use[j]][k] - (k == 3 ? hills.from[use[j] * 4 + 3] : 0.0));
            }
        }
        middle[i] = m[3];
        half[i] = 0;
        for (k = 0; k < 3; k++) {
            middle[i] += m[k] * 0.5 * (p->low[k] + p->high[k]);
            half[i] += fabs(m[k]) * 0.5 * (p->high[k] - p->low[k]);
        }
        half[i] = half[i] * 1.03 + 0.3;
        if (!isfinite(middle[i]) || !isfinite(half[i]))
            return 0;
    }
    /* wholly past one side of the view, or behind the eye */
    {
        double w = hills.from[12] * middle[0] + hills.from[13] * middle[1] + hills.from[14] * middle[2];
        double reach = fabs(hills.from[12]) * half[0] + fabs(hills.from[13]) * half[1] + fabs(hills.from[14]) * half[2];

        if (w + reach < 0) {
            hills.beside++;
            return 1;
        }
        for (i = 0; i < 4; i++) {
            const double *side = &hills.from[i / 2 * 4];
            double sign = i & 1 ? 1 : -1, over = 0, out = 0;        /* sign * side - 1.05 w > 0 all over the box */

            for (k = 0; k < 3; k++) {
                double n = sign * side[k] - 1.05 * hills.from[12 + k];
                over += n * middle[k];
                out += fabs(n) * half[k];
            }
            if (over - out > 0) {
                hills.beside++;
                return 1;
            }
        }
    }
    flat = hypot(middle[0], middle[2]);
    wide = hypot(half[0], half[2]);
    from = flat - wide;
    if (from < 2 * RING_FIRST)
        return 0;
    top = middle[1] + half[1];
    top = top > 0 ? top / from : top / (flat + wide);
    for (ring = 0, k = hills.rings; ring < k; ) {       /* the last ring before it */
        int half_way = (ring + k) / 2;
        if (hills.ring[half_way] < from)
            ring = half_way + 1;
        else
            k = half_way;
    }
    if (--ring < 0)
        return 0;
    turn = atan2(middle[0], middle[2]) * (WAYS / (2 * 3.14159265358979));
    spread = asin(wide / flat) * (WAYS / (2 * 3.14159265358979));
    first = (int)floor(turn - spread) - 1;
    last = (int)ceil(turn + spread) + 1;
    /* from the middle outwards would find a gap no sooner: most of what is seen is seen at its edges too */
    for (i = first; i <= last; i++)
        if (!(way(i)[ring] > top))
            return 0;
    hills.behind++;
    return 1;
}

/* At the start of each picture. */
static void hidden_begin(void)
{
    static int asked;

    if (!asked) {
        const char *all = getenv("QPR2_DRAW_HIDDEN");
        asked = 1;
        hills.off = all && *all == '1';
    }
    hills.known = 0;
    if (++hills.frames % 1800 == 0 && hills.looked) {
        fprintf(stderr, "[HIDDEN] of %.0f draws a picture looked at, %.0f were behind hills and %.0f beside the view; "
                "%.0f of a shape not known\n", hills.looked / 1800.0, hills.behind / 1800.0, hills.beside / 1800.0,
                hills.unclear / 1800.0);
        hills.looked = hills.behind = hills.beside = hills.unclear = 0;
    }
}
