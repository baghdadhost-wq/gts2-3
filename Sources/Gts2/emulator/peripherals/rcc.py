# STM32L4R9 RCC stub (Renode Python peripheral, IronPython 2.7).
# Stores every register and mirrors the "ON" bits into the matching "RDY"
# bits so clock-setup code (HAL or bare-metal) does not spin forever.

if request.IsInit:
    regs = {}
    regs[0x00] = 0x00000063      # CR: MSION | MSIRDY | MSIRANGE=6 (4 MHz)
    regs[0x08] = 0x00000000      # CFGR

    def mirror(value, on_bit, rdy_bit):
        if value & (1 << on_bit):
            return value | (1 << rdy_bit)
        return value & ~(1 << rdy_bit)

elif request.IsWrite:
    regs[request.Offset] = request.Value

elif request.IsRead:
    off = request.Offset
    v = regs.get(off, 0)
    if off == 0x00:              # CR
        v = mirror(v, 0, 1)      # MSION   -> MSIRDY
        v = mirror(v, 8, 10)     # HSION   -> HSIRDY
        v = mirror(v, 16, 17)    # HSEON   -> HSERDY
        v = mirror(v, 24, 25)    # PLLON   -> PLLRDY
        v = mirror(v, 26, 27)    # PLLSAI1ON -> RDY
        v = mirror(v, 28, 29)    # PLLSAI2ON -> RDY
    elif off == 0x08:            # CFGR: SWS = SW
        v = (v & ~0xC) | ((v & 0x3) << 2)
    elif off == 0x90:            # BDCR: LSERDY = LSEON
        v = mirror(v, 0, 1)
    elif off == 0x94:            # CSR: LSIRDY = LSION
        v = mirror(v, 0, 1)
    elif off == 0x98:            # CRRCR: HSI48RDY = HSI48ON
        v = mirror(v, 0, 1)
    request.Value = v & 0xFFFFFFFF
