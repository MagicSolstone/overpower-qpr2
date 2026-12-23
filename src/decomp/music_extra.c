/* Extra race songs, any number of them ("+" lines of music.txt,
 * docs/music-format.md).
 *
 * The game builds its race playlist (sub_000AF360) as a count at +0x1CC of the
 * sound config object ([0x1DA86C]) and, at +0x1D0, an array of pointers to
 * 30-byte names, at most eight, shuffled. It hands both to the race music
 * (sub_000B04C0), and the stream plays the array in order, back to the first
 * after the last. Here, at the entry of that function, the pack's extra songs
 * are added and the list is put in the order music.txt asks for: the player's
 * songs first (as it is without an "order" line), all mixed, or only theirs.
 * A race hears about one song, so each opens with one that has not opened a
 * race yet since the game was started: theirs first, and when all of those have,
 * the others, so that a player with one song does not hear it at every start.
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
#define PLAYLIST_RETURN 0x0009F7DBu     /* the race set-up's calls that play the playlist */
#define PLAYLIST_RETURN_12 0x0009F712u  /* the same in game mode 12 */
#define NAME_SIZE 30u                   /* as the game allocates them */
#define MAX_EXTRAS 1000u                /* a guard, far above any real folder */

uint32_t Vehicles_GuestCall(void (*function)(void), uint32_t self, int count, const uint32_t *args);
void sub_0012B267(void);                /* operator new */
void sub_0012B21C(void);                /* operator delete */
void MusicFiles_Extras(void (*each)(const char *name, void *context), void *context);
int MusicFiles_Order(void);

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

/* A song of the player's, in place of one of the eight or beyond them. */
static int is_theirs(uint32_t name)
{
    static const char folder[] = "Custom\\";
    unsigned i;

    for (i = 0; folder[i]; i++)
        if ((char)MEM8(name + i) != folder[i])
            return 0;
    return 1;
}

static void swap(uint32_t array, uint32_t a, uint32_t b)
{
    uint32_t held = MEM32(array + 4u * a);

    MEM32(array + 4u * a) = MEM32(array + 4u * b);
    MEM32(array + 4u * b) = held;
}

static void shuffle(uint32_t array, uint32_t count)
{
    uint32_t i;

    for (i = count; i > 1; i--)
        swap(array, i - 1, below(i));
}

/* The songs that have opened a race since the game was started. */
static char s_opened[MAX_EXTRAS + 8u][NAME_SIZE];
static unsigned s_openings;

static int has_opened(uint32_t name)
{
    unsigned i;

    for (i = 0; i < s_openings; i++)
        if (equals(name, s_opened[i]))
            return 1;
    return 0;
}

/* Of the first `count` songs, one that has not opened a race goes to the front. When all have, they start
 * over, but not with the one heard last. */
static void choose_opening(uint32_t array, uint32_t count)
{
    uint32_t i, j;

    for (i = 0; i < count && has_opened(MEM32(array + 4u * i)); i++)
        ;
    if (i == count) {
        for (i = 0; i + 1u < count && s_openings && equals(MEM32(array + 4u * i), s_opened[s_openings - 1u]); i++)
            ;
        s_openings = 0;
    }
    swap(array, 0, i);
    if (s_openings < MAX_EXTRAS + 8u) {
        for (j = 0; j < NAME_SIZE; j++)
            s_opened[s_openings][j] = (char)MEM8(MEM32(array) + j);
        s_openings++;
    }
}

/* The game's list with the extra songs behind it, or 0. */
static uint32_t with_extras(uint32_t array, uint32_t count, uint32_t *total)
{
    uint32_t longer = guest_alloc(4u * (count + s_extras)), i, j;

    if (!longer)
        return 0;
    for (i = 0; i < count; i++)
        MEM32(longer + 4u * i) = MEM32(array + 4u * i);
    for (i = 0; i < s_extras; i++) {
        uint32_t name = guest_alloc(NAME_SIZE);
        if (!name)
            break;
        for (j = 0; j < NAME_SIZE; j++)
            MEM8(name + j) = (uint8_t)s_extra[i][j];
        MEM32(longer + 4u * (count + i)) = name;
    }
    *total = count + i;
    return longer;
}

void MusicExtra_Race(void)
{
    uint32_t from = MEM32(g_esp), config = MEM32(0x1DA86C), count, array, total, theirs, i, added;
    int order;

    if ((from != PLAYLIST_RETURN && from != PLAYLIST_RETURN_12) || !config)
        return;
    count = MEM32(config + 0x1CC);
    array = MEM32(config + 0x1D0);
    /* an empty list is a player with every song switched off: leave it so */
    if (!array || count < 1 || ARG(0) != count || ARG(1) != array)
        return;
    s_extras = 0;
    MusicFiles_Extras(add, NULL);       /* read each race: the pack may change */
    total = count;
    added = s_extras;
    for (i = 0; i < count && added; i++)        /* a Restart keeps the list, extras and all */
        if (equals(MEM32(array + 4u * i), s_extra[0]))
            added = 0;
    if (added) {
        uint32_t longer = with_extras(array, count, &total);
        if (longer) {
            Vehicles_GuestCall(sub_0012B21C, 0, 1, &array);
            array = longer;
        }
    }
    for (theirs = 0, i = 0; i < total; i++)     /* theirs to the front */
        if (is_theirs(MEM32(array + 4u * i)))
            swap(array, theirs++, i);
    if (theirs) {                       /* without songs of the player's the game's own shuffle stays */
        order = MusicFiles_Order();
        if (order == 'm') {
            shuffle(array, total);
            choose_opening(array, total);
        } else {
            shuffle(array, theirs);
            shuffle(array + 4u * theirs, total - theirs);
            for (i = 0; i < theirs && has_opened(MEM32(array + 4u * i)); i++)
                ;
            choose_opening(array, i < theirs || order == 'o' ? theirs : total);
        }
        if (order == 'o')
            while (total > theirs) {
                uint32_t name = MEM32(array + 4u * --total);
                Vehicles_GuestCall(sub_0012B21C, 0, 1, &name);
            }
        fprintf(stderr, "[MUSIC] race playlist: %u song(s), %u of them the player's (%s)\n", total, theirs,
                order == 'm' ? "mixed" : order == 'o' ? "only theirs" : "theirs first");
    }
    MEM32(config + 0x1CC) = total;
    MEM32(config + 0x1D0) = array;
    ARG(0) = total;
    ARG(1) = array;
    if (getenv("QPR2_MUSIC_DEBUG")) {
        for (i = 0; i < total; i++) {
            char name[NAME_SIZE + 1] = {0};
            uint32_t at = MEM32(array + 4u * i), j;
            for (j = 0; j < NAME_SIZE && MEM8(at + j); j++)
                name[j] = (char)MEM8(at + j);
            fprintf(stderr, "[MUSIC] playlist %u: %s\n", i + 1u, name);
        }
    }
}
