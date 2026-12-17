/*
 * colors.c — Draws pixels through the draw system call: a colour gradient with a white
 * square sliding across it. The first step towards running DOOM, which hands the kernel
 * one such 320x200 frame many times a second.
 */
#include "ulib.h"

#define WIDTH   320             /* DOOM's screen size */
#define HEIGHT  200
#define FRAMES  60
#define FRAME_MS 20
#define SQUARE  40
#define WHITE   0xFFFFFF

static uint32_t frame[HEIGHT][WIDTH];   /* 250 KiB: in .bss, so it costs nothing in the file */

int main(const char *arg)
{
    (void)arg;
    for (int t = 0; t < FRAMES; t++) {
        for (int y = 0; y < HEIGHT; y++)
            for (int x = 0; x < WIDTH; x++) {
                uint32_t red = x * 255 / (WIDTH - 1), green = y * 255 / (HEIGHT - 1);
                frame[y][x] = red << 16 | green << 8 | (uint32_t)(t * 255 / FRAMES);
            }
        int left = t * (WIDTH - SQUARE) / (FRAMES - 1), top = (HEIGHT - SQUARE) / 2;
        for (int y = top; y < top + SQUARE; y++)
            for (int x = left; x < left + SQUARE; x++)
                frame[y][x] = WHITE;
        if (FAILED(draw(&frame[0][0], WIDTH, HEIGHT))) {
            print("colors: no screen to draw on\n");
            return 1;
        }
        sleep(FRAME_MS);
    }
    print("colors: drew ");
    print_number(FRAMES);
    print(" frames\n");
    return 0;
}
