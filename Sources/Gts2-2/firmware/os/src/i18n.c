/*
 * Strings are stored as UTF-8 in logical order. LVGL turns Arabic letters
 * into their contextual forms and lays the text out right-to-left.
 * Diacritics (harakat) are avoided on purpose: combining marks are not
 * positioned by LVGL's simple shaper.
 * Month names follow the usage in Iraq and the Levant (كانون الثاني ...).
 */
#include "i18n.h"
#include "settings.h"

static const char *const ar[STR_COUNT] = {
    [STR_APPS]           = "التطبيقات",
    [STR_SETTINGS]       = "الإعدادات",
    [STR_SENSORS]        = "المستشعرات",
    [STR_BATTERY]        = "البطارية",
    [STR_ABOUT]          = "حول الساعة",
    [STR_DEVELOPER]      = "المطور",
    [STR_LANGUAGE]       = "اللغة",
    [STR_LANGUAGE_VALUE] = "العربية",
    [STR_BRIGHTNESS]     = "السطوع",
    [STR_SCREEN_TIMEOUT] = "إطفاء الشاشة بعد",
    [STR_SECONDS]        = "ثانية",
    [STR_DEV_MODE]       = "وضع المطور",
    [STR_LEVEL]          = "المستوى",
    [STR_VOLTAGE]        = "الجهد",
    [STR_CHARGING]       = "قيد الشحن",
    [STR_NOT_CHARGING]   = "لا يشحن",
    [STR_UNKNOWN]        = "غير معروف",
    [STR_ACCEL]          = "التسارع",
    [STR_GYRO]           = "الدوران",
    [STR_PRESSURE]       = "الضغط",
    [STR_TEMPERATURE]    = "الحرارة",
    [STR_SYSTEM_INFO]    = "معلومات النظام",
    [STR_LOGS]           = "السجلات",
    [STR_DISPLAY_TEST]   = "اختبار الشاشة",
    [STR_TOUCH_TEST]     = "اختبار اللمس",
    [STR_SENSOR_TEST]    = "اختبار المستشعرات",
    [STR_MONITOR]        = "مراقبة الأداء",
    [STR_BLUETOOTH]      = "البلوتوث",
    [STR_UPDATE]         = "التحديث",
    [STR_VERSION]        = "الإصدار",
    [STR_FREE_MEMORY]    = "الذاكرة الحرة",
    [STR_CPU_LOAD]       = "حمل المعالج",
    [STR_UPTIME]         = "مدة التشغيل",
    [STR_ON]             = "مفعل",
    [STR_OFF]            = "متوقف",
    [STR_APP_ASKS]       = "يطلب هذا التطبيق:",
    [STR_PERM_SENSORS]   = "قراءة المستشعرات",
    [STR_PERM_SETTINGS]  = "قراءة الإعدادات",
    [STR_PERM_BATTERY]   = "مستوى البطارية",
    [STR_ALLOW]          = "سماح",
    [STR_DENY]           = "رفض",
};

static const char *const en[STR_COUNT] = {
    [STR_APPS]           = "Apps",
    [STR_SETTINGS]       = "Settings",
    [STR_SENSORS]        = "Sensors",
    [STR_BATTERY]        = "Battery",
    [STR_ABOUT]          = "About",
    [STR_DEVELOPER]      = "Developer",
    [STR_LANGUAGE]       = "Language",
    [STR_LANGUAGE_VALUE] = "English",
    [STR_BRIGHTNESS]     = "Brightness",
    [STR_SCREEN_TIMEOUT] = "Screen off after",
    [STR_SECONDS]        = "s",
    [STR_DEV_MODE]       = "Developer mode",
    [STR_LEVEL]          = "Level",
    [STR_VOLTAGE]        = "Voltage",
    [STR_CHARGING]       = "Charging",
    [STR_NOT_CHARGING]   = "Not charging",
    [STR_UNKNOWN]        = "Unknown",
    [STR_ACCEL]          = "Accel",
    [STR_GYRO]           = "Gyro",
    [STR_PRESSURE]       = "Pressure",
    [STR_TEMPERATURE]    = "Temperature",
    [STR_SYSTEM_INFO]    = "System info",
    [STR_LOGS]           = "Logs",
    [STR_DISPLAY_TEST]   = "Display test",
    [STR_TOUCH_TEST]     = "Touch test",
    [STR_SENSOR_TEST]    = "Sensor test",
    [STR_MONITOR]        = "Monitor",
    [STR_BLUETOOTH]      = "Bluetooth",
    [STR_UPDATE]         = "Update",
    [STR_VERSION]        = "Version",
    [STR_FREE_MEMORY]    = "Free memory",
    [STR_CPU_LOAD]       = "CPU load",
    [STR_UPTIME]         = "Uptime",
    [STR_ON]             = "On",
    [STR_OFF]            = "Off",
    [STR_APP_ASKS]       = "This app asks for:",
    [STR_PERM_SENSORS]   = "Read the sensors",
    [STR_PERM_SETTINGS]  = "Read the settings",
    [STR_PERM_BATTERY]   = "Battery level",
    [STR_ALLOW]          = "Allow",
    [STR_DENY]           = "Deny",
};

static const char *const ar_days[7] = {
    "الأحد", "الاثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت",
};
static const char *const en_days[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

static const char *const ar_months[12] = {
    "كانون الثاني", "شباط", "آذار", "نيسان", "أيار", "حزيران",
    "تموز", "آب", "أيلول", "تشرين الأول", "تشرين الثاني", "كانون الأول",
};
static const char *const en_months[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
};

int i18n_is_rtl(void)
{
    return settings_get(SET_LANGUAGE) == LANG_AR;
}

const char *tr(str_id_t id)
{
    if ((unsigned)id >= STR_COUNT) {
        return "?";
    }
    const char *s = i18n_is_rtl() ? ar[id] : en[id];
    return s ? s : en[id];
}

const char *tr_day(int wday)
{
    wday = ((wday % 7) + 7) % 7;
    return i18n_is_rtl() ? ar_days[wday] : en_days[wday];
}

const char *tr_month(int month)
{
    if (month < 1 || month > 12) {
        return "?";
    }
    return i18n_is_rtl() ? ar_months[month - 1] : en_months[month - 1];
}
