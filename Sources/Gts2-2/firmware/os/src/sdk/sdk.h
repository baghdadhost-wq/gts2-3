/*
 * GTS2-OS app SDK: installable apps run as WebAssembly in the wasm3
 * interpreter (MIT). An app only reaches the watch through the functions
 * of the "gts2" import module (firmware/os/sdk/include/gts2_app.h); each
 * sensitive function needs a permission the app declares in its package
 * and the user grants before the first run.
 *
 * Package (.gapp), little endian:
 *     0  "GTS2APP1"
 *     8  u32 header size (64)
 *    12  u32 permissions requested (SDK_PERM_*)
 *    16  u32 wasm size
 *    20  u32 CRC-32 of the wasm bytes
 *    24  char name[32] (UTF-8, NUL-terminated)
 *    56  u32 version
 *    60  u32 permissions granted (0 in a new package; set on the watch)
 *    64  wasm module
 *
 * Storage: 8 slots of 64 KB in the eMMC app area (storage.h, ST_APPS).
 * Install (developer mode only) through the console:
 *     app install <slot> <size>    then    app data <hex> ...    then    app end
 *
 * Limits: one app runs at a time, inside the UI task, with 64 KB of linear
 * memory. A call that does not return within SDK_CALL_BUDGET_MS is stopped
 * the next time the app calls a function; a loop that calls nothing
 * cannot be interrupted (docs/GAPS.md).
 */
#ifndef GTS2_OS_SDK_H
#define GTS2_OS_SDK_H

#include <stdint.h>

#define SDK_MAX_APPS          8
#define SDK_SLOT_SECTORS      128u               /* 64 KB */
#define SDK_HEADER_SIZE       64u
#define SDK_MAX_WASM          (SDK_SLOT_SECTORS * 512u - SDK_HEADER_SIZE)
#define SDK_CALL_BUDGET_MS    250u

#define SDK_PERM_SENSORS      (1u << 0)          /* motion, pressure, magnetometer */
#define SDK_PERM_SETTINGS     (1u << 1)          /* read system settings */
#define SDK_PERM_BATTERY      (1u << 2)          /* battery level */
#define SDK_PERM_ALL          0x7u

typedef struct {
    char name[32];
    uint32_t version;
    uint32_t perms_requested;
    uint32_t perms_granted;
    uint32_t wasm_size;
} sdk_app_info_t;

void sdk_init(void);
int sdk_app_count(void);                         /* number of slots in use */
int sdk_app_info(int index, sdk_app_info_t *out);/* index among the used slots */
int sdk_open_app(int index);                     /* load into the runtime; 0 = ok */
int sdk_grant(int index, uint32_t perms);

/* Called by the app screen (UI task). */
void sdk_build_screen(void *lv_screen);
void sdk_event(int id);
void sdk_tick(void);
void sdk_close(void);
int sdk_needs_consent(void);                     /* opened app lacks a granted permission */
uint32_t sdk_missing_perms(void);
const char *sdk_current_name(void);
int sdk_current_slot(void);

/* Package checks (also used by the host tool's tests). */
int sdk_check_package(const uint8_t *hdr, const uint8_t *wasm, uint32_t total);

#endif
