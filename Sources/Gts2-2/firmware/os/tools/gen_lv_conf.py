#!/usr/bin/env python3
"""Regenerate firmware/os/lv_conf.h from LVGL's own template.

Run from firmware/os after updating the LVGL submodule:
    python3 tools/gen_lv_conf.py
Every change from the template is listed here, so the configuration can be
reviewed in one place and carried to a new LVGL version.
"""
import re
import sys

TEMPLATE = 'third_party/lvgl/lv_conf_template.h'
OUT = 'include/lv_conf.h'

text = open(TEMPLATE).read()


def define(name, value):
    global text
    pat = re.compile(r'(^\s*#define ' + re.escape(name) + r')(\s+)(\S.*?)$', re.M)
    if not pat.search(text):
        sys.exit('lv_conf_template.h has no #define ' + name)
    text = pat.sub(lambda m: m.group(1) + ' ' + value, text, count=1)


text = text.replace(
    '#if 0 /* Set this to "1" to enable content */',
    '#if 1 /* GTS 2 OS configuration (generated from lv_conf_template.h, see tools/gen_lv_conf.py) */', 1)

# Memory: LVGL heap in PSRAM on the watch; a static array on the host.
define('LV_MEM_SIZE', '(512u * 1024u)  /* LVGL heap; on the watch it lives in PSRAM (LV_MEM_ADR) */')
define('LV_MEM_ADR', 'GTS2_LV_MEM_ADR  /* 0x60200000 on target, 0 (static array) on the host */')
define('LV_DPI_DEF', '200  /* 348x442 at 341 ppi; 200 keeps the default theme readable */')

# Only the pixel formats the UI uses (RGB565 framebuffer, A8 glyphs, ARGB layers).
for fmt in ['RGB565_SWAPPED', 'RGB888', 'XRGB8888', 'ARGB8888_PREMULTIPLIED', 'AL88', 'I1', 'L8']:
    define('LV_DRAW_SW_SUPPORT_' + fmt, '0')

# Arabic: bidirectional text and contextual letter forms.
define('LV_USE_BIDI', '1')
define('LV_BIDI_BASE_DIR_DEF', 'LV_BASE_DIR_AUTO')
define('LV_USE_ARABIC_PERSIAN_CHARS', '1')

# Fonts: our own Noto Sans / Noto Sans Arabic fonts (fonts/, OFL-1.1).
define('LV_FONT_MONTSERRAT_14', '0')
define('LV_FONT_USE_CUSTOM_INCLUDE', '1')
define('LV_FONT_CUSTOM_INCLUDE', '"gts2_fonts.h"')
define('LV_USE_CUSTOM_FONT_DEFAULT', '1\n#define LV_FONT_DEFAULT &gts2_font_26  /* lv_conf_internal.h checks this before the custom include */')

# Diagnostics go to the system log (os/log.c).
define('LV_USE_LOG', '1')
define('LV_LOG_LEVEL', 'LV_LOG_LEVEL_WARN')
define('LV_USE_ASSERT', '1')
define('LV_USE_ASSERT_NULL', '1')
define('LV_USE_ASSERT_MALLOC', '1')
define('LV_ASSERT_USE_CUSTOM_INCLUDE', '1')
define('LV_ASSERT_CUSTOM_INCLUDE', '"gts2_lv_assert.h"')

# Widgets the watch UI does not use (flash budget).
for w in ['ANIMIMG', 'ARCLABEL', 'CALENDAR', 'CANVAS', 'CHART', 'IMAGEBUTTON', 'KEYBOARD', 'LED',
          'MENU', 'MSGBOX', 'SPAN', 'SPINBOX', 'TEXTAREA', 'TABLE', 'TABVIEW', 'TILEVIEW', 'WIN',
          'DROPDOWN', 'ROLLER', 'BUTTONMATRIX', 'SCALE', 'LINE', 'SPINNER', 'CHECKBOX']:
    define('LV_USE_' + w, '0')

open(OUT, 'w').write(text)
print('wrote', OUT)
