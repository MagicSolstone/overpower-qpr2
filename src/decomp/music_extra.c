/* Extra race songs, any number of them ("+" lines of music.txt,
 * docs/music-format.md).
 *
 * The game builds its race playlist (sub_000AF360) as a count at +0x1CC of the
 * sound config object ([0x1DA86C]) and, at +0x1D0, an array of pointers to
 * 30-byte names, at most eight, shuffled. It hands both to the race music
 * (sub_000B04C0), and the stream plays the array in order, back to the first
 * after the last. Here, at the entry of that function, the pack's extra songs
 * are added and the whole list is shuffled again.
 *
 * The longer list replaces the game's in the object and is made with the game's
 * own allocator, so the game frees it (sub_000AF110) when it builds the next
 * one. The profile, its eight on/off bits and the eight slots are not touched:
 * extras are always on. Without extras nothing here changes anything. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp/gen/recomp_types.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define PLAYLIST_RETURN 0x0009F7DBu     /* the race set-up's call that plays the playlist */
#define NAME_SIZE 30u                   /* as the game allocates them */
#define MAX_EXTRAS 1000u                /* a guard, far above any real folder */

uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);
void sub_0012B267(void);                /* operator new */
void sub_0012B21C(void);                /* operator delete */
void MusicFiles_Extras(void (*each)(const char *name, void *context), void *context);

static char s_extra[MAX_EXTRAS][NAME_SIZE];
static unsigned s_extras;

static void add(const char *name, void *context)
{
    (void)context;
    if (s_extras < MAX_EXTRAS)
        snprintf(s_extra[s_extras++], NAME_SIZE, "Custom\\%s", name);
}

static uint32_t guest_alloc(uint32_t size)
{
    return Vehicles_GuestCall(sub_0012B267, 0, 1, &size);
}

/* A number below n. Not the game's generator: its sequence stays what it was. */
static uint32_t below(uint32_t n)
{
    static uint32_t state;
    if (!state)
        state = (uint32_t)time(NULL) * 2654435761u | 1u;
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state % n;
}

static int equals(uint32_t address, const char *name)
{
    unsigned i;
    for (i = 0; i < NAME_SIZE; i++) {
        if ((char)MEM8(address + i) != name[i])
            return 0;
        if (!name[i])
            return 1;
    }
    return 1;
}

void MusicExtra_Race(void)
{
    uint32_t config = MEM32(0x1DA86C), count, array, longer, total, i, j;

    if (MEM32(g_esp) != PLAYLIST_RETURN || !config)
        return;
    count = MEM32(config + 0x1CC);
    array = MEM32(config + 0x1D0);
    /* an empty list is a player with every song switched off: leave it so */
    if (!array || count < 1 || ARG(0) != count || ARG(1) != array)
        return;
    s_extras = 0;
    MusicFiles_Extras(add, NULL);       /* read each race: the pack may change */
    if (!s_extras)
        return;
    for (i = 0; i < count; i++)         /* already added to this list */
        if (equals(MEM32(array + 4u * i), s_extra[0]))
            return;
    total = count + s_extras;
    longer = guest_alloc(4u * total);
    if (!longer)
        return;
    for (i = 0; i < count; i++)
        MEM32(longer + 4u * i) = MEM32(array + 4u * i);
    for (i = 0; i < s_extras; i++) {
        uint32_t name = guest_alloc(NAME_SIZE);
        if (!name) {
            total = count + i;
            break;
        }
        for (j = 0; j < NAME_SIZE; j++)
            MEM8(name + j) = (uint8_t)s_extra[i][j];
        MEM32(longer + 4u * (count + i)) = name;
    }
    for (i = total - 1; i > 0; i--) {   /* extras anywhere, not after the eight */
        uint32_t other = below(i + 1), held = MEM32(longer + 4u * i);
        MEM32(longer + 4u * i) = MEM32(longer + 4u * other);
        MEM32(longer + 4u * other) = held;
    }
    Vehicles_GuestCall(sub_0012B21C, 0, 1, &array);
    MEM32(config + 0x1CC) = total;
    MEM32(config + 0x1D0) = longer;
    ARG(0) = total;
    ARG(1) = longer;
    fprintf(stderr, "[MUSIC] race playlist: %u song(s) of the game's list and %u extra\n",
            count, total - count);
    if (getenv("QPR2_MUSIC_DEBUG")) {
        for (i = 0; i < total; i++) {
            char name[NAME_SIZE + 1] = {0};
            uint32_t at = MEM32(longer + 4u * i);
            for (j = 0; j < NAME_SIZE && MEM8(at + j); j++)
                name[j] = (char)MEM8(at + j);
            fprintf(stderr, "[MUSIC] playlist %u: %s\n", i + 1u, name);
        }
    }
}
