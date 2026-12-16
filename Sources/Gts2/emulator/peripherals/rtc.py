# STM32L4 RTC stub (Renode Python peripheral, IronPython 2.7).
# ISR always reports init-mode entered and calendar synchronised so
# HAL_RTC_Init() / HAL_RTC_WaitForSynchro() return immediately.
# Time does NOT advance.

if request.IsInit:
    regs = {}
elif request.IsWrite:
    regs[request.Offset] = request.Value
elif request.IsRead:
    off = request.Offset
    v = regs.get(off, 0)
    if off == 0x0C:               # ISR: ALRAWF|ALRBWF|WUTWF|RSF|INITF
        v = v | 0x67
    request.Value = v & 0xFFFFFFFF
