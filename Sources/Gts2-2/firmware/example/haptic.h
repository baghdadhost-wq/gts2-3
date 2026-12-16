/* AW86225 haptic driver (I2C4 0x58).
 *
 * Register sequences, write order and read-modify-write masks are taken
 * from the stock firmware 4.4.1.1 (traced at runtime, see docs/DRIVERS.md):
 *   haptic_stop()      = aw86225_haptic_stop (0x080D03E0)
 *   haptic_ram_load()  = aw86225_ram_init (RAM upload part)
 *   haptic_config()    = aw86225_haptic_misc_para_init
 *   haptic_play()      = aw86225_haptic_play, RAM mode
 *
 * The waveform RAM content is NOT part of this project (the stock one is
 * Huami data): haptic_play() only vibrates after haptic_ram_load() was
 * called with a waveform library of your own.
 */
#ifndef GTS2_HAPTIC_H
#define GTS2_HAPTIC_H

#include <stdint.h>

#define HAPTIC_GAIN_MAX 0xB3u   /* stock clamps the RAM gain (reg 0x07) here */

int haptic_stop(uint32_t bus);
int haptic_ram_load(uint32_t bus, const uint8_t *data, uint32_t len);
int haptic_config(uint32_t bus);
int haptic_play(uint32_t bus, uint8_t wave_id, uint8_t gain);

#endif
