# STM32L4 ADC1 stub (Renode Python peripheral, IronPython 2.7).
# Covers ADC1 (0x000-0x0FF) and the common block (0x300-0x3FF).
#  - CR: ADCAL self-clears, ADEN -> ISR.ADRDY, ADDIS clears ADEN,
#        ADSTART -> ISR.EOC|EOS and DR holds a sample, then ADSTART clears.
#  - Each conversion returns CONVERSION_VALUE (12-bit), e.g. the battery-ID
#    divider the stock firmware reads in batid_adc_init().
# Needed by the stock firmware: without it batid_adc_init() panics (line 1111).

if request.IsInit:
    regs = {}
    ISR = 0x00
    CR = 0x08
    DR = 0x40
    CONVERSION_VALUE = 0x800
    regs[CR] = 0x20000000        # DEEPPWD set after reset

elif request.IsWrite:
    off = request.Offset
    v = request.Value
    if off == ISR:               # write 1 to clear
        regs[ISR] = regs.get(ISR, 0) & ~v
    elif off == CR:
        if v & (1 << 1):         # ADDIS
            v = v & ~0x3
            regs[ISR] = regs.get(ISR, 0) & ~0x1
        if v & 0x1:              # ADEN
            regs[ISR] = regs.get(ISR, 0) | 0x1
        if v & (1 << 2):         # ADSTART: conversion completes immediately
            regs[DR] = CONVERSION_VALUE
            regs[ISR] = regs.get(ISR, 0) | (1 << 2) | (1 << 3)
            v = v & ~(1 << 2)
        v = v & ~(1 << 31)       # ADCAL done
        regs[CR] = v
    else:
        regs[off] = v

elif request.IsRead:
    off = request.Offset
    v = regs.get(off, 0)
    if off == DR:
        regs[ISR] = regs.get(ISR, 0) & ~(1 << 2)   # reading DR clears EOC
    request.Value = v & 0xFFFFFFFF
