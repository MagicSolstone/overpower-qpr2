/* A "Graphics" entry in the game's own options menu.
 *
 * The game builds its menus from its own button widgets. We do not replace any of
 * that code; three entry hooks (src/render/d3d_hooks.c) let us
 *   - add a seventh button, "Graphics", to the options list,
 *   - when it is chosen, show the options list again built from our settings
 *     (the same page class, so it looks, moves and reads every input device the
 *     way the rest of the menus do), and
 *   - handle a press on one of those rows.
 * The rows come from options_menu.c, the same settings as the F1 screen. */
#include <stdio.h>
#include <string.h>
#include "host.h"
#define RECOMP_GENERATED_CODE
#include "recomp/gen/recomp_types.h"
#include "recomp/gen/recomp_funcs.h"
#include "options_menu.h"
#include "quick_start.h"

#define ARG(n) MEM32(g_esp + 4u + 4u * (n))
#define ROWS 6
#define STEP 0.158333f

static int s_gfx;              /* the options page being built or shown is ours */
static int s_pending;          /* add "Graphics" before the Credits button */
static int s_inside;           /* we are adding it: ignore our own calls */
static float s_graphics_y;
static uint32_t s_names[ROWS], s_labels[ROWS], s_graphics_name, s_graphics_label;

static const char *const OPTION_NAMES[ROWS] = {
    "ID_OPTIONS_AUDIO", "ID_OPTIONS_CONTROLLER", "ID_OPTIONS_CAMERA",
    "ID_OPTIONS_PROFILES", "ID_OPTIONS_ACCLAIM_EXTRAS", "ID_OPTIONS_CREDITS"
};

/* Call a guest function from inside a hook: arguments on the guest stack, and
 * every register the hooked function still needs put back afterwards. */
static uint32_t guest_call(void (*function)(void), uint32_t self, int count, const uint32_t *args)
{
    uint32_t saved_esp = g_esp, saved_ecx = g_ecx, saved_edx = g_edx, result;
    while (count--) {
        g_esp -= 4;
        MEM32(g_esp) = args[count];
    }
    g_esp -= 4;
    MEM32(g_esp) = 0;
    g_ecx = self;
    function();
    result = g_eax;
    g_esp = saved_esp;
    g_ecx = saved_ecx;
    g_edx = saved_edx;
    return result;
}

static uint32_t guest_alloc(uint32_t size)
{
    return guest_call(sub_0012B267, 0, 1, &size);
}

static void set_text(uint32_t at, const char *s)
{
    uint32_t i;
    for (i = 0; s[i] && i < 79; i++)
        MEM8(at + i) = (uint8_t)s[i];
    MEM8(at + i) = 0;
}

static int guest_is(uint32_t at, const char *s)
{
    uint32_t i;
    if (at < 0x10000 || at > 0x7000000)
        return 0;
    for (i = 0; s[i]; i++)
        if (MEM8(at + i) != (uint8_t)s[i])
            return 0;
    return MEM8(at + i) == 0;
}

/* The strings the buttons will point at: made once, the row text refreshed each
 * time the page is built. */
static void make_strings(void)
{
    int i;
    char text[64];
    if (!s_graphics_name) {
        s_graphics_name = guest_alloc(80);
        set_text(s_graphics_name, "ID_OPTIONS_GRAPHICS");
        s_graphics_label = guest_alloc(80);
        set_text(s_graphics_label, "Graphics");
        for (i = 0; i < ROWS; i++) {
            snprintf(text, sizeof text, "ID_GFX_%d", i);
            s_names[i] = guest_alloc(80);
            set_text(s_names[i], text);
            s_labels[i] = guest_alloc(80);
        }
    }
    for (i = 0; i < ROWS; i++) {
        Options_RowText(i, text, sizeof text);
        set_text(s_labels[i], text);
    }
}

/* Entry of the game's button constructor (0x00035E90):
 * this = button, arg0 -> y, arg1 = name, arg2 = label. */
void MenuGfx_Button(void)
{
    uint32_t name = ARG(1);
    int i;
    if (s_inside)
        return;
    for (i = 0; i < ROWS; i++)
        if (guest_is(name, OPTION_NAMES[i]))
            break;
    if (i == ROWS)
        return;
    make_strings();
    if (s_gfx) {
        MEM32(g_esp + 8) = s_names[i];
        MEM32(g_esp + 12) = s_labels[i];
    } else if (i == ROWS - 1) {
        /* Credits moves one row down; "Graphics" takes its place just before it. */
        uint32_t bits = MEM32(ARG(0));
        float lower;
        memcpy(&s_graphics_y, &bits, 4);
        lower = s_graphics_y - STEP;
        memcpy(&bits, &lower, 4);
        MEM32(ARG(0)) = bits;
        s_pending = 1;
    }
}

/* Entry of the page's AddChild (0x0010FAA0): this = page, arg0 = child. Just
 * before the Credits button goes in, add the Graphics button. */
void MenuGfx_AddChild(void)
{
    uint32_t page = g_ecx, widget, y;
    uint32_t args[3];
    if (!s_pending || s_inside)
        return;
    s_pending = 0;
    s_inside = 1;
    widget = guest_alloc(0x7C);
    y = guest_alloc(4);
    memcpy((void *)&MEM32(y), &s_graphics_y, 4);
    args[0] = y;
    args[1] = s_graphics_name;
    args[2] = s_graphics_label;
    guest_call(sub_00035E90, widget, 3, args);
    args[0] = widget;
    args[1] = 0;
    guest_call(sub_0010FAA0, page, 2, args);
    s_inside = 0;
}

/* Show the options page again, ours (gfx = 1) or the real list (gfx = 0), through
 * the game's own screen transition so the old page leaves and the new one
 * arrives as usual. */
static uint32_t s_manager;     /* the transition queue the handler pushes to */
static uint32_t s_handler;     /* the object that handles the list's buttons */
static int s_busy, s_next;
static uint32_t s_mine;        /* the transition object of the page we made */

static void rebuild(int gfx)
{
    uint32_t object = guest_alloc(0x18), page = 0x31;
    s_busy = 1;
    s_next = gfx;
    s_mine = object;
    guest_call(sub_000BA050, object, 1, &page);
    guest_call(sub_000BCA10, s_manager, 1, &object);
}

/* Entry of the page factory (0x00037920): arg0 = page. Says which options page
 * the buttons are about to be made for. */
void MenuGfx_Factory(void)
{
    if (ARG(0) != 0x31)
        return;
    s_gfx = s_busy ? s_next : 0;
    s_busy = 0;
}

/* Entry of the options button handler (0x000BA860): this = handler,
 * arg0 = message (name, kind). Kind 0 is a press of A. */
void MenuGfx_Handler(void)
{
    uint32_t msg = ARG(0), name = MEM32(msg), kind = MEM32(msg + 4);
    s_handler = g_ecx;
    s_manager = MEM32(g_ecx + 4);
    if (kind == 0 && guest_is(name, "ID_OPTIONS_GRAPHICS"))
        rebuild(1);
}

/* A press of A on any page: seen by quick_start.c, which may want another button of it. */
static void quick_start(uint32_t msg)
{
    char name[48];
    const char *instead;
    static uint32_t text;
    uint32_t at, i;

    if (msg < 0x10000u || msg > 0x7000000u || MEM32(msg + 4) != 0)
        return;
    at = MEM32(msg);
    if (at < 0x10000u || at > 0x7000000u)
        return;
    for (i = 0; i < sizeof name - 1 && MEM8(at + i); i++)
        name[i] = (char)MEM8(at + i);
    name[i] = 0;
    instead = QuickStart_Pressed(name);
    if (!instead || !strcmp(instead, name))
        return;
    if (!text)
        text = guest_alloc(80);
    if (text) {
        set_text(text, instead);
        MEM32(msg) = text;
    }
}

/* Entry of the page stack's message router (0x000BCBD0): hands each message
 * to the top of the stack. An options list made by the screen transition has
 * no handler under it, so presses on it go nowhere; give them to the options
 * handler, and take the presses on our own rows here. */
void MenuGfx_Route(void)
{
    uint32_t manager = g_ecx, top, msg, name, kind, args[1];
    int i;
    quick_start(ARG(0));
    if (!s_handler)
        return;
    top = MEM32(manager + MEM32(manager - 4) * 8 - 76);
    if (!top || top != s_mine)
        return;
    msg = ARG(0);
    name = MEM32(msg);
    kind = MEM32(msg + 4);
    if (s_gfx) {
        if (kind == 1) {
            rebuild(0);
            return;
        }
        if (kind != 0)
            return;
        for (i = 0; i < ROWS; i++) {
            char want[16];
            snprintf(want, sizeof want, "ID_GFX_%d", i);
            if (!guest_is(name, want))
                continue;
            if (i == ROWS - 1) {
                rebuild(0);
            } else {
                Options_RowCycle(i);
                rebuild(1);
            }
            return;
        }
        return;
    }
    args[0] = msg;
    guest_call(sub_000BA860, s_handler, 1, args);
}
