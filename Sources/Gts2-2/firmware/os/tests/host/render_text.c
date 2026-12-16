/*
 * Reference renderer: draws one line of text exactly like the GTS2-OS
 * "text_test" screen (src/ui/screens_main.c) with LVGL built for the host,
 * and writes the 348x442 RGB565 frame. tests/gts2_os.robot compares it
 * with the frame the emulator captured from the DSI link.
 *
 *     render_text "<utf-8 text>" out.raw
 */
#include <stdio.h>
#include <stdlib.h>

#include "lvgl.h"

#define W 348
#define H 442

static uint16_t fb[W * H];

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void)a;
    (void)px;
    lv_display_flush_ready(d);
}

void gts2_lv_assert(const char *file, int line)
{
    fprintf(stderr, "LV_ASSERT %s:%d\n", file, line);
    exit(2);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: %s <text> <out.raw>\n", argv[0]);
        return 1;
    }
    lv_init();
    lv_display_t *disp = lv_display_create(W, H);
    lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(disp, fb, NULL, sizeof fb, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(disp, flush_cb);
    lv_theme_t *th = lv_theme_default_init(disp, lv_color_hex(0x26C6DA),
                                           lv_palette_main(LV_PALETTE_ORANGE), true, &gts2_font_26);
    lv_display_set_theme(disp, th);

    /* Same as ui_goto() + text_test_build(). */
    lv_obj_t *scr = lv_obj_create(NULL);
    lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
    lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(scr, lv_color_white(), 0);
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_base_dir(scr, LV_BASE_DIR_AUTO, 0);
    lv_obj_t *l = lv_label_create(scr);
    lv_obj_set_style_text_font(l, &gts2_font_26, 0);
    lv_obj_set_style_text_color(l, lv_color_white(), 0);
    lv_obj_set_width(l, 328);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_AUTO, 0);
    lv_label_set_text(l, argv[1]);
    lv_obj_set_pos(l, 10, 200);
    lv_screen_load(scr);
    lv_refr_now(disp);

    FILE *f = fopen(argv[2], "wb");
    if (!f) {
        perror(argv[2]);
        return 1;
    }
    fwrite(fb, 1, sizeof fb, f);
    fclose(f);
    return 0;
}
