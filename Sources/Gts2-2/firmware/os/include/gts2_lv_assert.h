/* LVGL assertion handler: record it in the system log, then stop. */
#ifndef GTS2_LV_ASSERT_H
#define GTS2_LV_ASSERT_H

void gts2_lv_assert(const char *file, int line);

#define LV_ASSERT_HANDLER gts2_lv_assert(__FILE__, __LINE__);

#endif
