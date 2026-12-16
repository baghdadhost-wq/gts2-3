/* Screen of an installed (SDK) app, with the permission prompt shown
 * before its first run. */
#include "ui.h"

#include "../i18n.h"
#include "../log.h"
#include "../sdk/sdk.h"

static void allow_clicked(lv_event_t *e)
{
    (void)e;
    ui_click_log("allow");
    int slot = sdk_current_slot();
    sdk_app_info_t a;
    if (sdk_app_info(slot, &a) == 0 && sdk_grant(slot, a.perms_requested) == 0) {
        ui_goto(SCR_APP);
    }
}

static void deny_clicked(lv_event_t *e)
{
    (void)e;
    ui_click_log("deny");
    log_event("GTS2:APP:DENIED %s", sdk_current_name());
    ui_goto(SCR_DEV_APPS);
}

static void consent_build(lv_obj_t *scr)
{
    ui_title(scr, sdk_current_name());
    lv_obj_t *list = ui_list(scr);
    lv_obj_t *l = lv_label_create(list);
    lv_label_set_text(l, tr(STR_APP_ASKS));
    uint32_t p = sdk_missing_perms();
    static const struct { uint32_t bit; str_id_t s; } perms[] = {
        { SDK_PERM_SENSORS, STR_PERM_SENSORS },
        { SDK_PERM_SETTINGS, STR_PERM_SETTINGS },
        { SDK_PERM_BATTERY, STR_PERM_BATTERY },
    };
    for (unsigned i = 0; i < sizeof perms / sizeof perms[0]; i++) {
        if (p & perms[i].bit) {
            lv_obj_t *x = lv_label_create(list);
            lv_label_set_text_fmt(x, "• %s", tr(perms[i].s));
            lv_obj_set_style_text_color(x, ui_accent, 0);
        }
    }
    ui_list_button(list, tr(STR_ALLOW), "allow", allow_clicked, NULL);
    ui_list_button(list, tr(STR_DENY), "deny", deny_clicked, NULL);
    log_event("GTS2:APP:CONSENT %s perms=%u", sdk_current_name(), (unsigned)p);
}

static void app_build(lv_obj_t *scr)
{
    if (sdk_current_slot() < 0) {
        ui_title(scr, "-");
        return;
    }
    if (sdk_needs_consent()) {
        consent_build(scr);
        return;
    }
    sdk_build_screen(scr);
}

static void app_leave(void)
{
    sdk_close();
}

static void app_tick(void)
{
    if (!sdk_needs_consent()) {
        sdk_tick();
    }
}

const screen_def_t screen_app = {
    .name = "app", .parent = SCR_DEV_APPS, .build = app_build, .tick = app_tick, .leave = app_leave,
};
