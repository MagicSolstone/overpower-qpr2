/* Does this system allow the memory layout the game needs?
 *
 * The game's addresses are 32-bit ones placed at a base the system chooses.
 * This does, with the same sizes and offsets, what the runtime's
 * xbox_memory_layout.c does on Linux with RECOMP_EXT_VMA=1: reserve 4 GB, map
 * one 64 MB file 29 times inside it, a second file twice, plain memory where
 * the hardware registers are, and catch the faults that stand in for those
 * registers. It holds no game data. See docs/arm64.md.
 *
 * It is a program on Linux and part of the probe app on Android
 * (probe_app.c), where it shares its process with Android's own fault
 * handling and may be run again: so it puts back what it changed. */
#define _GNU_SOURCE
#include <errno.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <ucontext.h>
#include <unistd.h>

#ifndef MAP_FIXED_NOREPLACE
#define MAP_FIXED_NOREPLACE 0x100000
#endif

#define MB          (1024u * 1024u)
#define WINDOW      (1ull << 32)
#define RAM         (64 * MB)
#define MIRRORS     28
#define CONTIG      0x80000000u
#define VMEM_TOP    0x7FFE0000u
#define TILED       0xF0000000u
#define NV2A        0xFD000000u
#define MCPX        0xFE800000u
#define AC97        0xFEC00000u
#define FLASH       0xFF000000u

static uint8_t *base;
static int failures;
static volatile int faults;
static struct sigaction before_segv, before_bus;

static void check(const char *what, int ok)
{
    if (ok) printf("ok    %s\n", what);
    else printf("FAIL  %s (%s)\n", what, strerror(errno));
    failures += !ok;
}

/* Hands back part of the reservation and maps there, as the runtime does. */
static int place(uint32_t at, size_t size, int fd)
{
    int flags = MAP_FIXED_NOREPLACE | (fd < 0 ? MAP_PRIVATE | MAP_ANONYMOUS : MAP_SHARED);
    void *p;

    if (munmap(base + at, size)) return 0;
    p = mmap(base + at, size, PROT_READ | PROT_WRITE, flags, fd, 0);
    return p == base + at;
}

static int section(const char *name, size_t size)
{
    int fd = (int)syscall(SYS_memfd_create, name, 0);

    return fd >= 0 && !ftruncate(fd, (off_t)size) ? fd : -1;
}

/* A register read or write: step over the one instruction that faulted, as the
 * runtime's decoders do after emulating it. */
static void on_fault(int sig, siginfo_t *info, void *context)
{
    ucontext_t *uc = context;
    uint8_t *at = info->si_addr;

    if (at < base || at >= base + WINDOW) {
        /* Not ours: put the old handler back and let the fault happen again. */
        sigaction(sig, sig == SIGBUS ? &before_bus : &before_segv, NULL);
        return;
    }
    faults++;
#if defined(__aarch64__)
    uc->uc_mcontext.regs[0] = 0x600DF00D;
    uc->uc_mcontext.pc += 4;
#else
    uc->uc_mcontext.gregs[REG_RAX] = 0x600DF00D;
    uc->uc_mcontext.gregs[REG_RIP] += 2;
#endif
}

static uint32_t trapped_read(const void *at)
{
#if defined(__aarch64__)
    register uint64_t x0 __asm__("x0") = (uint64_t)at;
    __asm__ volatile("ldr w0, [x0]" : "+r"(x0) :: "memory");
    return (uint32_t)x0;
#else
    uint64_t rax = (uint64_t)at;
    __asm__ volatile("movl (%%rax), %%eax" : "+a"(rax) :: "memory");
    return (uint32_t)rax;
#endif
}

static void trapped_write(void *at, uint32_t value)
{
#if defined(__aarch64__)
    register uint64_t x0 __asm__("x0") = value;
    __asm__ volatile("str w0, [%1]" : "+r"(x0) : "r"(at) : "memory");
#else
    __asm__ volatile("movl %%ecx, (%%rax)" :: "a"(at), "c"(value) : "memory");
#endif
}

int main(void)
{
    struct utsname host;
    struct sigaction action;
    int ram, contig, i, mirrors = 0, handlers = 0;
    uint32_t vmem = (MIRRORS + 1u) * RAM;

    failures = faults = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (!uname(&host)) printf("      kernel %s %s\n", host.release, host.machine);
    printf("      page size %ld\n", sysconf(_SC_PAGESIZE));

    ram = section("ram", RAM);
    contig = section("contig", 64 * MB);
    check("two memory files (memfd_create)", ram >= 0 && contig >= 0);

    base = mmap(NULL, WINDOW, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    check("reserve 4 GB of addresses", base != MAP_FAILED);
    if (base == MAP_FAILED || ram < 0 || contig < 0) goto done;
    printf("      base %p\n", (void *)base);

    check("64 MB of game memory", place(0, RAM, ram));
    for (i = 1; i <= MIRRORS; i++) mirrors += place(i * RAM, RAM, ram);
    check("28 mirrors of it", mirrors == MIRRORS);
    check("64 MB contiguous window", place(CONTIG, 64 * MB, contig));
    check("tiled view of that window", place(TILED, 64 * MB, contig));
    check("graphics registers", place(NV2A, 16 * MB, -1));
    check("sound and device registers", place(MCPX, 8 * MB, -1));
    check("flash", place(FLASH, 1 * MB, -1));
    check("memory above the mirrors", place(vmem, VMEM_TOP - vmem, -1));
    if (failures) goto done;

    *(volatile uint32_t *)(base + 0x1000) = 0x12345678;
    check("a mirror shows the same bytes",
          *(volatile uint32_t *)(base + 28ull * RAM + 0x1000) == 0x12345678);
    *(volatile uint32_t *)(base + TILED + 0x2000) = 0x9ABCDEF0;
    check("the tiled view shows the same bytes",
          *(volatile uint32_t *)(base + CONTIG + 0x2000) == 0x9ABCDEF0);

    memset(&action, 0, sizeof action);
    action.sa_sigaction = on_fault;
    action.sa_flags = SA_SIGINFO;
    handlers = !sigaction(SIGSEGV, &action, &before_segv)
            && !sigaction(SIGBUS, &action, &before_bus);
    check("fault handlers", handlers);
    check("block the sound registers", !mprotect(base + MCPX, 0x30000, PROT_NONE));
    check("catch a register read",
          trapped_read(base + MCPX + 0x100) == 0x600DF00D && faults == 1);
    check("make a page read-only", !mprotect(base + AC97, 0x1000, PROT_READ));
    trapped_write(base + AC97 + 0x10, 1);
    check("catch a register write", faults == 2);

done:
    if (handlers) {
        sigaction(SIGSEGV, &before_segv, NULL);
        sigaction(SIGBUS, &before_bus, NULL);
    }
    if (base != MAP_FAILED && base) munmap(base, WINDOW);
    if (ram >= 0) close(ram);
    if (contig >= 0) close(contig);
    printf("%s\n", failures ? "THE LAYOUT DOES NOT WORK HERE" : "ALL OK");
    return failures != 0;
}
