// SPDX-License-Identifier: AGPL-3.0-or-later
/* The instruction card (src/guide.c) drawn on the host: prints the card's coverage, and writes the canvas as a PPM
 * when given a file name, for looking at. */
#include <stdio.h>
#include <string.h>

#include "../src/guide.h"
#include "tg_ui.h"

void ap_log(const char *fmt, ...) { (void)fmt; }

int main(int argc, char **argv) {
    tg_ui *ui = tg_ui_open_canvas("guide-test");
    if (!ui) { puts("open failed"); return 1; }
    const int x = (TG_UI_W - GUIDE_W) / 2, y = (TG_UI_H - GUIDE_H) / 2;
    uint32_t *px = tg_ui_pixels(ui);
    guide_draw(ui, x, y, GUIDE_W, GUIDE_H, "tinkerglass", 1);
    long inside = 0, outside = 0, text_rows = 0;
    for (int r = 0; r < TG_UI_H; r++) {
        int row = 0;
        for (int c = 0; c < TG_UI_W; c++) {
            int in = r >= y && r < y + GUIDE_H && c >= x && c < x + GUIDE_W;
            if (px[(size_t)r * TG_UI_W + c] >> 24) { if (in) inside++; else outside++; }
            row |= in && (px[(size_t)r * TG_UI_W + c] & 0xffffff) > 0xd0d0d0 && px[(size_t)r * TG_UI_W + c] >> 24 == 255;
        }
        text_rows += row;
    }
    printf("inside=%d outside=%ld text_rows=%d\n", inside > (long)GUIDE_W * GUIDE_H / 2, outside, text_rows > 40);
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        fprintf(f, "P6\n%d %d\n255\n", GUIDE_W + 80, GUIDE_H + 80);
        for (int r = y - 40; r < y + GUIDE_H + 40; r++)
            for (int c = x - 40; c < x + GUIDE_W + 40; c++) {
                uint32_t p = px[(size_t)r * TG_UI_W + c], a = p >> 24;
                unsigned char o[3] = { (unsigned char)(((p >> 16 & 255) * a + 70 * (255 - a)) / 255), (unsigned char)(((p >> 8 & 255) * a + 70 * (255 - a)) / 255),
                                       (unsigned char)(((p & 255) * a + 70 * (255 - a)) / 255) };
                fwrite(o, 1, 3, f);
            }
        fclose(f);
    }
    guide_draw(ui, x, y, GUIDE_W, GUIDE_H, "tinkerglass", 0);
    puts("ok");
    return 0;
}
