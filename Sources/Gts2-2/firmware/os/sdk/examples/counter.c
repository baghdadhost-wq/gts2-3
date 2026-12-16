/* Example app "Counter": a label and two buttons. No permissions. */
#include "gts2_app.h"

static int count;
static int label, plus, reset;

static void show(void)
{
    char buf[16];
    gts2_itoa(count, buf);
    ui_set_text(label, buf);
}

GTS2_EXPORT(app_start) void app_start(void)
{
    int title = ui_label(20, 20, 308, language() == 0 ? "عداد" : "Counter");
    ui_set_font(title, 34);
    label = ui_label(140, 110, 0, "0");
    ui_set_font(label, 96);
    plus = ui_button(40, 260, 268, 64, "+1");
    reset = ui_button(40, 340, 268, 64, language() == 0 ? "تصفير" : "Reset");
    ui_set_color(reset, 0x8B1E1E);
    log("started");
}

GTS2_EXPORT(app_event) void app_event(int id)
{
    if (id == plus) {
        count++;
    } else if (id == reset) {
        count = 0;
    }
    show();
    char buf[24] = "count=";
    gts2_itoa(count, buf + 6);
    log(buf);
}
