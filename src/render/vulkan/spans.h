/* Free space inside one large block of memory, so that many images can share it.
 * Plain arithmetic: nothing here knows about Vulkan. */
#ifndef QPR2_SPANS_H
#define QPR2_SPANS_H

#include <stdint.h>
#include <string.h>

#define SPANS_MOST 1024     /* separate free pieces a block can remember */

typedef struct {
    uint32_t count;
    struct { uint64_t at, size; } free[SPANS_MOST];     /* in order of `at` */
} Spans;

static void Spans_Start(Spans *s, uint64_t size)
{
    s->count = 1;
    s->free[0].at = 0;
    s->free[0].size = size;
}

static void Spans_Insert(Spans *s, uint32_t i, uint64_t at, uint64_t size)
{
    if (s->count == SPANS_MOST)
        return;             /* the piece is lost until the block is empty */
    memmove(&s->free[i + 1], &s->free[i], (s->count - i) * sizeof s->free[0]);
    s->free[i].at = at;
    s->free[i].size = size;
    s->count++;
}

static void Spans_Remove(Spans *s, uint32_t i)
{
    s->count--;
    memmove(&s->free[i], &s->free[i + 1], (s->count - i) * sizeof s->free[0]);
}

/* Takes `size` bytes starting at a multiple of `align` (a power of two). */
static int Spans_Take(Spans *s, uint64_t size, uint64_t align, uint64_t *at)
{
    uint32_t i;

    for (i = 0; i < s->count; i++) {
        uint64_t start = s->free[i].at, end = start + s->free[i].size;
        uint64_t here = (start + align - 1) & ~(align - 1);

        if (here + size > end)
            continue;
        *at = here;
        if (here == start && here + size == end)
            Spans_Remove(s, i);
        else if (here == start) {
            s->free[i].at += size;
            s->free[i].size -= size;
        } else {
            s->free[i].size = here - start;
            if (here + size < end)
                Spans_Insert(s, i + 1, here + size, end - here - size);
        }
        return 1;
    }
    return 0;
}

/* Gives back what Spans_Take handed out. */
static void Spans_Give(Spans *s, uint64_t at, uint64_t size)
{
    uint32_t i = 0;

    while (i < s->count && s->free[i].at < at)
        i++;
    if (i && s->free[i - 1].at + s->free[i - 1].size == at) {
        s->free[i - 1].size += size;
        if (i < s->count && at + size == s->free[i].at) {
            s->free[i - 1].size += s->free[i].size;
            Spans_Remove(s, i);
        }
    } else if (i < s->count && at + size == s->free[i].at) {
        s->free[i].at = at;
        s->free[i].size += size;
    } else
        Spans_Insert(s, i, at, size);
}

#endif
