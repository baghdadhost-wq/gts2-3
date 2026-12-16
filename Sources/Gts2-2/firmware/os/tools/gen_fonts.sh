#!/bin/sh
# Regenerate the LVGL bitmap fonts in fonts/ from the Noto TTFs in fonts/src.
#   npm install -g lv_font_conv@1.5.3     (version recorded in TOOLCHAIN.lock)
#   sh tools/gen_fonts.sh                 (run from firmware/os)
#
# Glyphs are pre-rendered at 4 bpp: no TrueType rasteriser runs on the watch.
# Arabic letters are stored in their contextual presentation forms
# (U+FE70-U+FEFF and the Persian ones in U+FB50-U+FBFF): LVGL picks the right
# form at run time (LV_USE_ARABIC_PERSIAN_CHARS), then lays the line out
# right-to-left (LV_USE_BIDI).
set -eu
cd "$(dirname "$0")/.."

SRC=fonts/src
LATIN_R=$SRC/NotoSans-latin-Regular.ttf
LATIN_B=$SRC/NotoSans-latin-Bold.ttf
ARABIC_R=$SRC/NotoSansArabic-Regular.ttf
ARABIC_B=$SRC/NotoSansArabic-Bold.ttf

# Latin: ASCII, no-break space, degree, plus-minus, middle dot, times, bullet, ellipsis.
LATIN=0x20-0x7E,0xA0,0xB0,0xB1,0xB7,0xD7,0x2022,0x2026
# Arabic: comma, semicolon, question mark, letters, tatweel, harakat, Arabic-Indic
# digits and separators, superscript alef, the Persian letters LVGL shapes,
# Extended Arabic-Indic digits, then the presentation forms.
ARABIC=0x060C,0x061B,0x061F,0x0621-0x063A,0x0640-0x0655,0x0660-0x066C,0x0670
ARABIC=$ARABIC,0x067E,0x0686,0x0698,0x06A9,0x06AF,0x06CC,0x06F0-0x06F9
ARABIC=$ARABIC,0xFB56-0xFB59,0xFB7A-0xFB7D,0xFB8A-0xFB8B,0xFB8E-0xFB95,0xFBFC-0xFBFF
ARABIC=$ARABIC,0xFE70-0xFE74,0xFE76-0xFEFC

gen() {  # name size latin_ttf arabic_ttf
    lv_font_conv --no-compress --no-prefilter --bpp 4 --size "$2" --format lvgl \
        --lv-include lvgl.h --lv-font-name "$1" \
        --font "$3" -r "$LATIN" \
        --font "$4" -r "$ARABIC" \
        -o "fonts/$1.c"
}

gen gts2_font_20 20 "$LATIN_R" "$ARABIC_R"
gen gts2_font_26 26 "$LATIN_R" "$ARABIC_R"
gen gts2_font_34_bold 34 "$LATIN_B" "$ARABIC_B"

# Watch face digits only.
lv_font_conv --no-compress --no-prefilter --bpp 4 --size 96 --format lvgl \
    --lv-include lvgl.h --lv-font-name gts2_font_clock_96 \
    --font "$LATIN_B" -r 0x30-0x3A \
    -o fonts/gts2_font_clock_96.c

ls -l fonts/*.c
