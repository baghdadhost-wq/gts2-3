# STM32L4R9 RCC stub (Renode Python peripheral, IronPython 2.7).
# Stores every register and mirrors the "ON" bits into the matching "RDY"
# bits so clock-setup code (HAL or bare-metal) does not spin forever.
#
# HCLK tracking: on every write to CR, CFGR or PLLCFGR the AHB clock is
# computed from the registers (RM0432 section 6.4: SW, MSIRANGE, PLLSRC/M/N/R,
# HPRE) and the Cortex-M SysTick of the NVIC model is set to it, so SysTick
# (clock source = processor clock) runs at the rate the firmware configured.
# HSE is the 8 MHz crystal used by the stock firmware (docs/DRIVERS.md).

if request.IsInit:
    regs = {}
    regs[0x00] = 0x00000063      # CR: MSION | MSIRDY | MSIRANGE=6 (4 MHz)
    regs[0x08] = 0x00000000      # CFGR

    regs[0x0C] = 0x00001000      # PLLCFGR reset value (PLLN = 16)

    def mirror(value, on_bit, rdy_bit):
        if value & (1 << on_bit):
            return value | (1 << rdy_bit)
        return value & ~(1 << rdy_bit)

    MSI_HZ = [100000, 200000, 400000, 800000, 1000000, 2000000, 4000000, 8000000,
              16000000, 24000000, 32000000, 48000000]
    HSI_HZ = 16000000
    HSE_HZ = 8000000

    def msi_hz():
        cr = regs.get(0x00, 0)
        if cr & (1 << 3):                       # MSIRGSEL: range in CR
            rng = (cr >> 4) & 0xF
        else:                                   # range in CSR.MSISRANGE (after standby)
            rng = (regs.get(0x94, 0) >> 8) & 0xF
            if rng < 4 or rng > 7:
                rng = 6
        return MSI_HZ[rng] if rng < len(MSI_HZ) else 4000000

    def hclk_hz():
        cfgr = regs.get(0x08, 0)
        sw = cfgr & 0x3
        if sw == 0:
            sysclk = msi_hz()
        elif sw == 1:
            sysclk = HSI_HZ
        elif sw == 2:
            sysclk = HSE_HZ
        else:
            pll = regs.get(0x0C, 0)
            src = pll & 0x3
            fin = {1: msi_hz(), 2: HSI_HZ, 3: HSE_HZ}.get(src, 0)
            m = ((pll >> 4) & 0xF) + 1
            n = (pll >> 8) & 0x7F
            r = 2 * (((pll >> 25) & 0x3) + 1)
            sysclk = fin * n // (m * r) if fin else 0
        hpre = (cfgr >> 4) & 0xF
        div = {8: 2, 9: 4, 10: 8, 11: 16, 12: 64, 13: 128, 14: 256, 15: 512}.get(hpre, 1)
        return sysclk // div

    state = {'hclk': 0}

    def update_systick():
        hz = hclk_hz()
        if hz <= 0 or hz == state['hclk']:
            return
        state['hclk'] = hz
        try:
            ok, m = emulationManager.Instance.CurrentEmulation.TryGetMachineForPeripheral(self)
            if ok:
                m["sysbus.nvic"].Frequency = hz
                self.Log(LogLevel.Info, "HCLK = %d Hz (SysTick follows)" % hz)
        except Exception as e:
            self.Log(LogLevel.Warning, "cannot update SysTick frequency: %s" % e)

elif request.IsWrite:
    regs[request.Offset] = request.Value
    if request.Offset in (0x00, 0x08, 0x0C):
        update_systick()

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
