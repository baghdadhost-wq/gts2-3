/*
 * Host unit tests for Arabic text handling in the LVGL configuration used by
 * GTS2-OS (same lv_conf.h, same LVGL sources, built with the host compiler).
 *
 * Expected values are Unicode facts, not LVGL output copied back:
 *   - contextual forms from the Unicode "Arabic Presentation Forms-B" block
 *     (U+FE70-U+FEFF): isolated / final / initial / medial,
 *   - the mandatory lam-alef ligatures (U+FEF5-U+FEFC),
 *   - right-to-left order of an Arabic run, with digits kept left to right.
 */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "lvgl.h"
#include "lvgl_private.h"   /* lv_text_ap_proc / lv_bidi_process (private in v9.6) */

static int failures;
static int checks;

static int utf8_decode(const char *s, uint32_t *out, int max)
{
    int n = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p && n < max) {
        uint32_t c;
        if (*p < 0x80) {
            c = *p++;
        } else if ((*p & 0xE0) == 0xC0) {
            c = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
            p += 2;
        } else if ((*p & 0xF0) == 0xE0) {
            c = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
            p += 3;
        } else {
            c = ((uint32_t)(p[0] & 0x07) << 18) | ((uint32_t)(p[1] & 0x3F) << 12) |
                ((uint32_t)(p[2] & 0x3F) << 6) | (p[3] & 0x3F);
            p += 4;
        }
        out[n++] = c;
    }
    return n;
}

static void expect_cps(const char *name, const char *utf8, const uint32_t *want, int want_n)
{
    uint32_t got[64];
    int n = utf8_decode(utf8, got, 64);
    checks++;
    int ok = n == want_n;
    for (int i = 0; ok && i < n; i++) {
        ok = got[i] == want[i];
    }
    if (!ok) {
        failures++;
        printf("FAIL %s\n  got: ", name);
        for (int i = 0; i < n; i++) {
            printf("U+%04X ", (unsigned)got[i]);
        }
        printf("\n want: ");
        for (int i = 0; i < want_n; i++) {
            printf("U+%04X ", (unsigned)want[i]);
        }
        printf("\n");
    } else {
        printf("ok   %s\n", name);
    }
}

static void shape(const char *in, char *out)
{
    char buf[512];
    memset(buf, 0, sizeof buf);
    size_t len = lv_text_ap_strlen(in);
    lv_text_ap_proc(in, buf);
    buf[len] = '\0';
    strcpy(out, buf);
}

static void test_shaping(void)
{
    char out[512];

    /* "مرحبا": meem initial, reh final (reh does not join forward),
     * hah initial (after a non-joining reh), beh medial, alef final. */
    shape("مرحبا", out);
    const uint32_t marhaba[] = { 0xFEE3, 0xFEAE, 0xFEA3, 0xFE92, 0xFE8E };
    expect_cps("shaping: marhaba", out, marhaba, 5);

    /* Single letter: isolated form. */
    shape("ب", out);
    const uint32_t beh[] = { 0xFE8F };
    expect_cps("shaping: isolated beh", out, beh, 1);

    /* "سلام": seen initial, lam-alef final ligature (lam joins the seen),
     * meem isolated (alef does not join forward). */
    shape("سلام", out);
    const uint32_t salam[] = { 0xFEB3, 0xFEFC, 0xFEE1 };
    expect_cps("shaping: salam (lam-alef ligature)", out, salam, 3);

    /* "لا" alone: isolated lam-alef ligature. */
    shape("لا", out);
    const uint32_t la[] = { 0xFEFB };
    expect_cps("shaping: isolated lam-alef", out, la, 1);

    /* Teh marbuta at the end of "ساعة": seen initial, alef final,
     * ain initial, teh marbuta final. */
    shape("ساعة", out);
    const uint32_t saa[] = { 0xFEB3, 0xFE8E, 0xFECB, 0xFE94 };
    expect_cps("shaping: saa (teh marbuta)", out, saa, 4);

    /* Latin and digits pass through unchanged. */
    shape("GTS2 100%", out);
    const uint32_t latin[] = { 'G', 'T', 'S', '2', ' ', '1', '0', '0', '%' };
    expect_cps("shaping: latin unchanged", out, latin, 9);
}

static void test_bidi(void)
{
    char out[512];

    /* Pure Arabic, RTL paragraph: visual order is the reverse of logical. */
    lv_bidi_process("ابت", out, LV_BASE_DIR_RTL);
    const uint32_t rev[] = { 0x062A, 0x0628, 0x0627 };
    expect_cps("bidi: arabic run reversed", out, rev, 3);

    /* Digits inside Arabic keep their own left-to-right order. */
    lv_bidi_process("ب 12 ت", out, LV_BASE_DIR_RTL);
    const uint32_t mixed[] = { 0x062A, ' ', '1', '2', ' ', 0x0628 };
    expect_cps("bidi: digits stay LTR inside RTL", out, mixed, 6);

    /* Base direction detection. NOTE: LVGL returns RTL when the text holds
     * ANY Arabic letter; Unicode (UAX #9 rule P2) uses the FIRST strong
     * letter, so "hello مرحبا" differs. The OS sets the direction from the
     * language setting instead of relying on detection (docs/GAPS.md). */
    checks++;
    lv_base_dir_t d1 = lv_bidi_detect_base_dir("مرحبا hello");
    lv_base_dir_t d2 = lv_bidi_detect_base_dir("hello 123");
    lv_base_dir_t d3 = lv_bidi_detect_base_dir("hello مرحبا");
    if (d1 == LV_BASE_DIR_RTL && d2 == LV_BASE_DIR_LTR && d3 == LV_BASE_DIR_RTL) {
        printf("ok   bidi: base direction detection (LVGL rule: any Arabic letter -> RTL)\n");
    } else {
        failures++;
        printf("FAIL bidi: base direction detection (%d, %d, %d)\n", d1, d2, d3);
    }
}

static void test_glyphs(void)
{
    /* Every presentation form produced above must exist in the UI fonts. */
    static const uint32_t needed[] = { 0xFEE3, 0xFEAE, 0xFEA3, 0xFE92, 0xFE8E, 0xFE8F, 0xFEB3,
                                       0xFEFC, 0xFEE1, 0xFEFB, 0xFECB, 0xFE94, 0x0660, 0x0669 };
    const lv_font_t *fonts[] = { &gts2_font_20, &gts2_font_26, &gts2_font_34_bold };
    const char *names[] = { "gts2_font_20", "gts2_font_26", "gts2_font_34_bold" };
    for (unsigned f = 0; f < 3; f++) {
        int missing = 0;
        for (unsigned i = 0; i < sizeof needed / sizeof needed[0]; i++) {
            lv_font_glyph_dsc_t g;
            if (!lv_font_get_glyph_dsc(fonts[f], &g, needed[i], 0)) {
                printf("  %s: no glyph U+%04X\n", names[f], (unsigned)needed[i]);
                missing++;
            }
        }
        checks++;
        if (missing) {
            failures++;
            printf("FAIL glyphs: %s\n", names[f]);
        } else {
            printf("ok   glyphs: %s has all forms used\n", names[f]);
        }
    }
}

void gts2_lv_assert(const char *file, int line)
{
    printf("LV_ASSERT %s:%d\n", file, line);
    failures++;
}

int main(void)
{
    lv_init();
    test_shaping();
    test_bidi();
    test_glyphs();
    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
