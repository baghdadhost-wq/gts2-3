/*
 * Bluetooth: HCI transport (H4 over USART2) to the CYW43012 controller and
 * the controller bring-up: reset, version, address, LE buffer size, then
 * LE advertising as "GTS2-OS" when Bluetooth is enabled in the settings.
 *
 * Status (docs/GAPS.md):
 *   - There is no host stack yet (no L2CAP/ATT/GATT, no pairing): the watch
 *     advertises but a phone cannot connect to a service. NimBLE
 *     (Apache-2.0) is the intended host stack.
 *   - The CYW43012 needs a firmware patch (.hcd "patchram") after reset.
 *     It is Infineon/Huami data and is not part of this project; without it
 *     the real controller may not work. bt_patchram_status() reports it.
 *   - NOTE(real hardware): the BT_REG_ON / power pin and the USART2 pins
 *     are not known yet; the stock firmware's USART2 settings (115200,
 *     RTS/CTS) are used.
 */
#ifndef GTS2_OS_BT_H
#define GTS2_OS_BT_H

#include <stdint.h>

typedef enum {
    BT_OFF,
    BT_STARTING,
    BT_READY,          /* controller answered, not advertising */
    BT_ADVERTISING,
    BT_ERROR,
} bt_state_t;

typedef struct {
    bt_state_t state;
    uint8_t addr[6];           /* little endian, as HCI returns it */
    uint8_t hci_version;
    uint16_t manufacturer;
    uint16_t lmp_subversion;
    uint16_t le_acl_len;
    uint8_t le_acl_count;
    uint32_t commands, events, errors;
} bt_info_t;

void bt_init(void);
void bt_task(void *arg);
void bt_get(bt_info_t *out);
const char *bt_state_name(void);
void bt_enable(int on);

/* H4 framing helpers (exposed for host unit tests). */
int hci_build_command(uint8_t *out, uint16_t opcode, const uint8_t *params, uint8_t len);
/* Builds LE advertising data: flags + complete local name. Returns length. */
int bt_build_adv_data(uint8_t *out, int max, const char *name);

#endif
