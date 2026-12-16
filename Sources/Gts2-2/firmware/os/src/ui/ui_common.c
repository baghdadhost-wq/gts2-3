/* Shared widgets and layout for the GTS 2 screens (348 x 442, black AMOLED). */
#include <stdarg.h>

#include "ui.h"
#include "../i18n.h"

lv_color_t ui_accent;   /* set by ui_task() before the theme is created */

void ui_apply_direction(lv_obj_t *scr)
{
    lv_obj_set_style_base_dir(scr, i18n_is_rtl() ? LV_BASE_DIR_RTL : LV_BASE_DIR_LTR, 0);
}

lv_obj_t *ui_title(lv_obj_t *scr, const char *text)
{
    lv_obj_t *t = lv_label_create(scr);
    lv_label_set_text(t, text);
    lv_obj_set_style_text_font(t, &gts2_font_34_bold, 0);
    lv_obj_set_style_text_color(t, ui_accent, 0);
    lv_obj_set_width(t, 300);
    lv_obj_set_style_text_align(t, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 14);
    return t;
}

lv_obj_t *ui_list(lv_obj_t *scr)
{
    lv_obj_t *list = lv_obj_create(scr);
    lv_obj_set_size(list, 348, 442 - 70);
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, 70);
    lv_obj_set_style_bg_opa(list, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(list, 0, 0);
    lv_obj_set_style_pad_all(list, 8, 0);
    lv_obj_set_style_pad_row(list, 8, 0);
    lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_scroll_dir(list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_OFF);
    return list;
}

lv_obj_t *ui_list_button(lv_obj_t *list, const char *text, const char *id, lv_event_cb_t cb, void *user)
{
    lv_obj_t *b = lv_button_create(list);
    lv_obj_set_size(b, lv_pct(100), 64);
    lv_obj_set_style_radius(b, 18, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x202428), 0);
    lv_obj_set_style_shadow_width(b, 0, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_label_set_text(l, text);
    lv_obj_set_width(l, lv_pct(100));
    lv_obj_align(l, LV_ALIGN_LEFT_MID, 0, 0);   /* mirrored to the right in RTL */
    if (cb) {
        lv_obj_add_event_cb(b, cb, LV_EVENT_CLICKED, user);
    }
    ui_item(b, id);
    return b;
}

lv_obj_t *ui_row(lv_obj_t *list, const char *label, const char *value)
{
    lv_obj_t *row = lv_obj_create(list);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(row, 0, 0);
    lv_obj_set_style_pad_all(row, 2, 0);
    lv_obj_set_scrollable(row, false);
    lv_obj_t *k = lv_label_create(row);
    lv_label_set_text(k, label);
    lv_obj_set_style_text_font(k, &gts2_font_20, 0);
    lv_obj_set_style_text_color(k, lv_color_hex(0x9AA0A6), 0);
    lv_obj_align(k, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_t *v = lv_label_create(row);
    lv_label_set_text(v, value);
    lv_obj_set_width(v, lv_pct(100));
    lv_obj_align(v, LV_ALIGN_TOP_LEFT, 0, 26);
    return v;
}

void ui_set_text_fmt(lv_obj_t *label, const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    lv_vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    lv_label_set_text(label, buf);
}
