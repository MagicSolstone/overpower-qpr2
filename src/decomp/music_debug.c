/* Log of the game's music code, for finding out how it chooses and starts a
 * song (QPR2_MUSIC_DEBUG=1; docs/music-format.md). Each function here is an
 * entry hook on one of the game's own music functions: it only writes what it
 * was called with (the object in ecx, the first stack arguments and, where an
 * argument points at text, the text) and lets the original run. */
#include <stdio.h>
#include <stdlib.h>

#include "recomp/gen/recomp_types.h"
#include "guest.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))

static int s_on = -1;

static int on(void)
{
    if (s_on < 0)
        s_on = getenv("QPR2_MUSIC_DEBUG") != NULL;
    return s_on;
}

/* up to 40 printable characters at a guest address, or "" */
static const char *text(uint32_t address)
{
    static char buf[4][48];
    static unsigned next;
    char *out = buf[next++ & 3];
    unsigned i;

    out[0] = 0;
    if (address < 0x10000u || address > 0x03F00000u)
        return out;
    for (i = 0; i < 40; i++) {
        unsigned char c = (unsigned char)MEM8(address + i);
        if (!c)
            break;
        if (c < 32 || c > 126) {
            out[0] = 0;
            return out;
        }
        out[i] = (char)c;
    }
    out[i] = 0;
    return out;
}

static void note(const char *what)
{
    if (!on())
        return;
    fprintf(stderr, "[MUSIC] %s this=%08x args %08x %08x %08x %08x \"%s\" \"%s\"\n", what,
            g_ecx, ARG(0), ARG(1), ARG(2), ARG(3), text(ARG(0)), text(ARG(1)));
}

/* The profile's locked-song mask (mMusicTracksLockedOut: bit n set = song n+1
 * stays out of the playlist). The profile object is at [[0x1D3F08]+0x18]. */
static void lock_mask(void)
{
    uint32_t game, profile;
    if (!on())
        return;
    game = MEM32(0x1D3F08);
    profile = game ? MEM32(game + 0x18) : 0;
    if (profile)
        fprintf(stderr, "[MUSIC] profile %08x locked-song mask %08x\n", profile, MEM32(profile + 0x1C));
}

void Music_DebugStart(void)   { note("start (B0290)"); }
void Music_DebugStop(void)    { note("stop (B03E0)"); }
void Music_DebugSetup(void)   { note("race setup (B04C0)"); lock_mask(); }
void Music_DebugTrack(void)   { note("track object (AE610)"); }
void Music_DebugOpen(void)    { note("stream object (89C50)"); }
void Music_DebugList(void)    { note("Music.xml list (AE300)"); }
