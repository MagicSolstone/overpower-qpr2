/* What a map full of models costs in passing room (src\render\capture.c), and that nothing is left out for want of it.
 * Built by test_capture_room.py with made-up memory in the game's place. */
#include "../src/render/capture.c"

uint8_t g_memory[1u << 27];
uint32_t g_eax, g_ecx, g_edx, g_esp;

#define MODEL  (64u << 10)
#define MODELS 640                      /* 40 MB: more than twice the passing room */
#define AT(n)  (0x00400000u + (uint32_t)(n) * MODEL)
#define HEAD(n) (0x00300000u + 32 * (uint32_t)(n))      /* the game's own record of a buffer, which it locks */
#define MOVING 32
#define SHARE  2048

static CaptureFrame s_test;
static int s_wrong;

#define EXPECT(what) do { if (!(what)) { printf("line %d: not so: %s\n", __LINE__, #what); s_wrong++; } } while (0)

/* Whether the frame has this block, with these bytes. */
static int sent(uint32_t id, const uint8_t *data, uint32_t bytes)
{
    size_t at = 0;

    while (at < s_test.used) {
        const CaptureRecord *r = (const CaptureRecord *)(s_test.data + at);
        const CaptureBlob *b = (const CaptureBlob *)(r + 1);
        if (r->type == CAPTURE_BLOB && b->id == id)
            return r->bytes == sizeof *b + bytes && !memcmp(b + 1, data, bytes);
        at += sizeof *r + r->bytes;
    }
    return 0;
}

int main(void)
{
    static uint32_t before[MODELS];
    int frame, i, lost = 0, moving_lost = 0, stale = 0;

    for (i = 0; i < MODELS; i++) {
        memset(g_memory + AT(i), i & 255, MODEL);
        memcpy(g_memory + AT(i), &i, 4);
        locks_of(HEAD(i), 1);           /* once, as the game fills it */
    }
    for (i = 0; i < MOVING; i++)
        locks_of(HEAD(MODELS + i), 1);
    for (frame = 0; frame < 12; frame++) {
        s_test.used = 0;
        begin_frame(&s_test);
        for (i = 0; i < MODELS; i++) {
            uint32_t id = vertices_id(AT(i), MODEL, HEAD(i));
            lost += !id;
            if (!frame)
                EXPECT(!id || sent(id, g_memory + AT(i), MODEL));
            else if (id != before[i])
                stale += !sent(id, g_memory + AT(i), MODEL);
            EXPECT(id == vertices_id(AT(i), MODEL, HEAD(i)));   /* a second draw of it */
            before[i] = id;
        }
        for (i = 0; i < MOVING; i++) {  /* drawn last, made anew: leaves, text */
            uint8_t *data = g_memory + AT(MODELS) + i * SHARE;
            uint32_t id;
            data[SHARE / 2 + 1] = (uint8_t)(frame + 1);
            id = vertices_id(AT(MODELS) + i * SHARE, SHARE, HEAD(MODELS + i));
            moving_lost += !id || !sent(id, data, SHARE);
        }
    }
    printf("lost: %d models, %d moving; %d stale; last frame %.1f MB\n", lost, moving_lost, stale, s_test.used / 1048576.0);
    EXPECT(!lost);
    EXPECT(!moving_lost);
    EXPECT(!stale);
    EXPECT(s_test.used < (1u << 20));   /* what stands still is not sent again */

    /* a single byte written without another lock is seen at once */
    s_test.used = 0;
    begin_frame(&s_test);
    g_memory[AT(7) + 12345] ^= 1;
    i = (int)vertices_id(AT(7), MODEL, HEAD(7));
    EXPECT((uint32_t)i != before[7] && sent((uint32_t)i, g_memory + AT(7), MODEL));

    /* a map with little in it: as ever, sent each frame, in passing room */
    forget_everything();
    for (frame = 0; frame < 5; frame++) {
        s_test.used = 0;
        begin_frame(&s_test);
        if (frame > 1)
            EXPECT(vertices_id(AT(3), MODEL, HEAD(3)) & BLOB_PASSING);
        /* one that is locked only after it was first drawn */
        if (frame == 3)
            EXPECT(!(vertices_id(AT(5), 256, HEAD(5000)) & BLOB_PASSING));
        if (frame == 4) {
            locks_of(HEAD(5000), 1);
            g_memory[AT(5)] ^= 1;
            i = (int)vertices_id(AT(5), 256, HEAD(5000));
            EXPECT((uint32_t)i & BLOB_PASSING && sent((uint32_t)i, g_memory + AT(5), 256));
        }
    }
    return s_wrong != 0;
}
