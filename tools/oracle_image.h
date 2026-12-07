/* Maps default.xbe at its real Xbox addresses inside a comparison test, so the
 * original code and its global variables work. The test must be linked over
 * those addresses (see gfx_space.asm and test_decomp.ps1). */
#ifndef QPR2_ORACLE_IMAGE_H
#define QPR2_ORACLE_IMAGE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define IMAGE_LOW  0x00010000u
#define IMAGE_HIGH 0x00210000u
#define GAME_SPACE_SIZE 0x200000u

/* The game needs the addresses from 0x11000 up; gfx_space.asm reserves them. */
extern uint8_t game_space[];

/* Replace a game function with one of ours. */
static void redirect(uint32_t address, void *target)
{
    uint8_t *code = (uint8_t *)(uintptr_t)address;
    code[0] = 0xE9;                                     /* jmp rel32 */
    *(uint32_t *)(code + 1) = (uint32_t)(uintptr_t)target - (address + 5);
}

static void load_image(const char *path)
{
    static uint8_t file[4 * 1024 * 1024];
    FILE *f;
    size_t size;
    uint32_t base, count, headers, i;
    DWORD old;

    if ((uintptr_t)game_space > 0x00011000u ||
        (uintptr_t)game_space + GAME_SPACE_SIZE < IMAGE_HIGH) {
        fprintf(stderr, "test is not linked over the game's addresses\n");
        exit(2);
    }
    if (!VirtualProtect(game_space, GAME_SPACE_SIZE, PAGE_EXECUTE_READWRITE, &old))
        exit(2);
    f = fopen(path, "rb");
    size = f ? fread(file, 1, sizeof file, f) : 0;
    if (!f || size < 0x1000) {
        fprintf(stderr, "cannot read %s\n", path);
        exit(2);
    }
    fclose(f);
    base = *(uint32_t *)(file + 0x104);
    count = *(uint32_t *)(file + 0x11C);
    headers = *(uint32_t *)(file + 0x120) - base;
    for (i = 0; i < count; i++) {
        const uint32_t *h = (const uint32_t *)(file + headers + i * 56);
        uint32_t va = h[1], raw = h[3], raw_size = h[4];
        if (va >= IMAGE_LOW && va + raw_size <= IMAGE_HIGH)
            memcpy((void *)(uintptr_t)va, file + raw, raw_size);
    }
}

#endif
