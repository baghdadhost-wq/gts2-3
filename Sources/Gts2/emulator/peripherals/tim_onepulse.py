# General-purpose timer stub for PWM / one-pulse use (Renode Python
# peripheral, IronPython 2.7). Used for TIM5, which the stock firmware drives
# as a PWM/one-pulse timer: its tim_stop() waits until CNT == 0, which
# Renode's STM32_Timer never reaches because it does not stop in one-pulse
# mode. Here the pulse is treated as already finished: CNT reads 0, the
# update flag is set and CEN self-clears in one-pulse mode (CR1.OPM).

if request.IsInit:
    regs = {}
    CR1 = 0x00
    SR = 0x10
    CNT = 0x24
elif request.IsWrite:
    off = request.Offset
    v = request.Value
    if off == SR:
        regs[SR] = regs.get(SR, 0) & v          # rc_w0 flags
    else:
        if off == CR1 and (v & 0x1) and (v & 0x8):
            regs[SR] = regs.get(SR, 0) | 0x1    # pulse done: UIF
            v = v & ~0x1                        # OPM clears CEN
        regs[off] = v
elif request.IsRead:
    off = request.Offset
    if off == CNT:
        request.Value = 0
    else:
        request.Value = regs.get(off, 0) & 0xFFFFFFFF
