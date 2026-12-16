/* The locked playlist song, for music packs (docs/music-format.md).
 *
 * The profile keeps a "locked out" bit per playlist song
 * (mMusicTracksLockedOut, at +0x1C: bit n set keeps song n+1 out until career
 * mode unlocks it). A song the pack puts in that slot is the player's own file,
 * so the three functions that read the mask ignore its bit. The mask itself is
 * never written: career progress and the save are what they were, and without
 * the pack (or with the slot left alone) the song is locked again.
 *
 * Freeing the bit is not enough. The playlist is built from the first
 * [0x1D836C] entries of the play order (7 on a new profile, the locked song
 * last) but makes room for as many names as may play. With one more song free
 * that leaves an empty name, and the game asks for "D:\.wav" and plays
 * nothing. So the length is set to 8 when the order would come up short; it is
 * a runtime number, not saved.
 *
 * These are the game's Profile_IsSongLocked (0x13960), Profile_SongCount
 * (0x13980) and Playlist_Next (0x13FC0), the same except for that one mask. */
#include <stdio.h>
#include <stdlib.h>

#include "recomp/gen/recomp_types.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))

unsigned MusicFiles_ReplacedSlots(void);

/* the locked-out bits as the playlist is to see them */
static uint32_t locked(uint32_t profile)
{
    static int told;
    uint32_t mask = MEM32(profile + 0x1C), freed = mask & MusicFiles_ReplacedSlots();

    if (freed && !told) {
        told = 1;
        fprintf(stderr, "[MUSIC] locked song slot(s) 0x%02x hold your own music and play; "
                        "the profile's lock (0x%02x) is unchanged\n", freed, mask);
    }
    return mask & ~freed;
}

/* songs of the eight that may play */
static uint32_t count(uint32_t mask)
{
    uint32_t i, n = 0;
    for (i = 0; i < 8; i++)
        if (!(mask & (1u << i)))
            n++;
    return n;
}

static int debug(void)
{
    static int on = -1;
    if (on < 0)
        on = getenv("QPR2_MUSIC_DEBUG") != NULL;
    return on;
}

/* Let the playlist walk the whole order when the first [0x1D836C] entries do
 * not hold every song that may play. */
static void whole_order(uint32_t mask)
{
    uint32_t list = MEM32(MEM32(0x1D3F08) + 0x1C), length = MEM32(0x1D836C);
    uint32_t i, song, seen = 0, there = 0;

    if (!MusicFiles_ReplacedSlots() || !list || length >= 8)
        return;
    for (i = 0; i < 8; i++) {
        song = MEM32(list + 0x14 + 4u * i);
        if (song >= 8 || (seen & (1u << song)))
            return;                     /* not an order of the eight songs */
        seen |= 1u << song;
        if (i < length && !(mask & (1u << song)))
            there++;
    }
    if (there < count(mask))
        MEM32(0x1D836C) = 8;
}

void decomp_00013960(void)                  /* thiscall (song), ret 4 */
{
    g_eax = (locked(g_ecx) & (1u << (ARG(0) & 31u))) ? 1u : 0u;
    if (debug())
        fprintf(stderr, "[MUSIC] song %u: %s\n", ARG(0) + 1u, g_eax ? "locked" : "may play");
    g_esp += 8u;
}

void decomp_00013980(void)                  /* thiscall (), ret */
{
    uint32_t mask = locked(g_ecx);
    whole_order(mask);
    g_eax = count(mask);
    if (debug())
        fprintf(stderr, "[MUSIC] %u of 8 songs may play\n", g_eax);
    if (debug()) {                       /* the order the playlist is built in */
        uint32_t list = MEM32(MEM32(0x1D3F08) + 0x1C), i;
        fprintf(stderr, "[MUSIC] playlist length %u, order", MEM32(0x1D836C));
        for (i = 0; i < 8 && list; i++)
            fprintf(stderr, " %u", MEM32(list + 0x14 + 4u * i) + 1u);
        fputc('\n', stderr);
    }
    g_esp += 4u;
}

/* Move the playlist's position on, back to the first song after the last. */
void decomp_00013FC0(void)                  /* thiscall (), ret */
{
    uint32_t self = g_ecx, next = MEM32(self + 0x44) + 1u;
    uint32_t profile = MEM32(MEM32(0x1D3F08) + 0x18);

    MEM32(self + 0x44) = next == count(locked(profile)) ? 0u : next;
    MEM32(self + 0xAC) = 0;
    g_eax = self;
    g_esp += 4u;
}
