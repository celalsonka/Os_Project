/*
 * doomgeneric_os.c — Connects DOOM (the doomgeneric version, user/doom) to our OS.
 *
 * doomgeneric asks every platform for six functions (doomgeneric.h): show a frame, sleep, tell
 * the time, hand over key presses, and two for windows we do not have. Each maps to one of
 * our system calls: draw, sleep, uptime and key_event (user/ulib.h).
 * Run: "doom" on the command line; anything after it is passed to DOOM (e.g. "doom -warp 1 2").
 */
#include "ulib.h"

#include <stdio.h>

#include "doomgeneric.h"
#include "doomkeys.h"

#define MAX_ARGS  16
#define KEY_MASK  0xFF                  /* Key number part of a key event */

/* Key number (the PC's "scancode set 1" position, kernel/keymap.h) -> DOOM key code. The
 * character keys are named by what they show on a US keyboard, as DOOM expects ('y' answers
 * "quit? y/n"); on the Turkish Q keyboard the letters a-z are in the same places. */
static const unsigned char doom_key[] = {
    [0x01] = KEY_ESCAPE,
    [0x02] = '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', KEY_MINUS, KEY_EQUALS,
             KEY_BACKSPACE, KEY_TAB,
    [0x10] = 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', KEY_ENTER,
             KEY_FIRE,                  /* 0x1D Ctrl */
    [0x1E] = 'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
             KEY_RSHIFT,                /* 0x2A left Shift */
    [0x2B] = '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/',
             KEY_RSHIFT,                /* 0x36 right Shift */
    [0x38] = KEY_LALT, KEY_USE,         /* Alt (strafe), Space (open doors) */
    [0x3B] = KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10,
    [0x48] = KEY_UPARROW, [0x4B] = KEY_LEFTARROW, [0x4D] = KEY_RIGHTARROW,
    [0x50] = KEY_DOWNARROW, [0x57] = KEY_F11, KEY_F12,
};

void DG_Init(void)
{
}

void DG_DrawFrame(void)
{
    draw(DG_ScreenBuffer, DOOMGENERIC_RESX, DOOMGENERIC_RESY);
}

void DG_SleepMs(uint32_t ms)
{
    sleep(ms);
}

uint32_t DG_GetTicksMs(void)
{
    return (uint32_t)uptime();
}

/* Returns 1 and the next key DOOM knows, or 0 when no key event is waiting. */
int DG_GetKey(int *pressed, unsigned char *key)
{
    for (long e; (e = key_event()) != 0;) {
        unsigned number = (unsigned)e & KEY_MASK;
        if (number < sizeof(doom_key) && doom_key[number]) {
            *pressed = (e & KEY_EVENT_PRESSED) != 0;
            *key = doom_key[number];
            return 1;
        }
    }
    return 0;
}

void DG_SetWindowTitle(const char *title)
{
    (void)title;                        /* There are no windows */
}

int main(const char *arg)
{
    static char line[256];
    char *argv[MAX_ARGS] = { "doom" };
    int argc = 1;
    snprintf(line, sizeof(line), "%s", arg);
    for (char *p = line; *p && argc < MAX_ARGS;) {     /* Split the argument at spaces */
        while (*p == ' ')
            *p++ = '\0';
        if (*p)
            argv[argc++] = p;
        while (*p && *p != ' ')
            p++;
    }
    doomgeneric_Create(argc, argv);     /* Loads doom1.wad and starts the title screen */
    for (;;)
        doomgeneric_Tick();             /* One frame: read keys, run the game, draw */
}
