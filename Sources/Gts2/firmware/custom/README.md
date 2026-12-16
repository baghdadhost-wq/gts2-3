# Your firmware

Put your own build here as `gts2.elf` (preferred) or `gts2.bin` (raw image
linked at `0x08000000`). CI will run every hardware test in
`tests/gts2_hardware.robot` against it.

Your firmware must print the lines described in `docs/TEST_CONTRACT.md`
on the debug UART (`UART4` in the current board model; USART2 is the Bluetooth HCI link).
