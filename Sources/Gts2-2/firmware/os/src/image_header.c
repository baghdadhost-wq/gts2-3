/*
 * OS image header (update_format.h). Placed at vector table + 0x200 when
 * the OS is linked for the loader's slot (make image); tools/gts2_image.py
 * fills image_size and crc32 and appends the signature. In the plain build
 * (emulator, no loader) it sits in .rodata and is only read for the version.
 */
#include "update_format.h"
#include "sysinfo.h"

#ifndef GTS2_BUILD_NUMBER
#define GTS2_BUILD_NUMBER 1
#endif

__attribute__((section(".image_header"), used))
const gts2_image_header_t gts2_image_header = {
    .magic = IMAGE_MAGIC,
    .header_version = 1,
    .image_size = 0,
    .crc32 = 0,
    .version = GTS2_BUILD_NUMBER,
    .version_str = OS_VERSION,
};
