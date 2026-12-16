/* Test of src/decomp/music_files.c without the game: asks the resolver for
 * each name given and reports the answer, the time and the memory used.
 *
 *   gcc -O2 -I src/decomp tools/music_files_test.c src/decomp/music_files.c -lm -o music_files_test
 *   RECOMP_FILE_OVERLAY=<pack folder> QPR2_HOME=<cache parent> ./music_files_test Custom/song.wav ...
 *
 * Needs music.txt in the pack folder (the resolver only answers for names in it). */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <sys/resource.h>
#endif

int MusicFiles_Resolve(const char *relative, char *out, size_t size);
unsigned MusicFiles_ReplacedSlots(void);
void MusicFiles_Extras(void (*each)(const char *, void *), void *context);

/* the runtime's registration point; not needed here */
void xbox_set_file_resolver(int (*resolver)(const char *, char *, size_t)) { (void)resolver; }

static void print_extra(const char *name, void *context)
{
    (void)context;
    printf("extra %s\n", name);
}

int main(int argc, char **argv)
{
    int i;
    for (i = 1; i < argc; i++) {
        char out[1100];
        uint8_t h[44];
        struct timespec a, b;
        int r;
        FILE *f;
        if (!strcmp(argv[i], "slots")) {   /* the playlist slots the pack's Music.xml takes over */
            printf("slots -> 0x%02x\n", MusicFiles_ReplacedSlots());
            continue;
        }
        if (!strcmp(argv[i], "extras")) {  /* the pack's extra songs that can play */
            MusicFiles_Extras(print_extra, NULL);
            continue;
        }
        timespec_get(&a, TIME_UTC);
        r = MusicFiles_Resolve(argv[i], out, sizeof out);
        timespec_get(&b, TIME_UTC);
        printf("%s -> %d %s (%.2f s)", argv[i], r, r ? out : "", (b.tv_sec - a.tv_sec) + (b.tv_nsec - a.tv_nsec) * 1e-9);
        if (r == 1 && (f = fopen(out, "rb")) != NULL) {
            if (fread(h, 1, 44, f) == 44)
                printf(" [%.4s %u Hz, %u ch, %u bits, %u data bytes]", h, h[24] | h[25] << 8 | h[26] << 16,
                       h[22], h[34], h[40] | h[41] << 8 | h[42] << 16 | (uint32_t)h[43] << 24);
            fclose(f);
        }
        printf("\n");
    }
#ifndef _WIN32
    {
        struct rusage u;
        getrusage(RUSAGE_SELF, &u);
        printf("peak memory %ld KB\n", u.ru_maxrss);
    }
#endif
    return 0;
}
