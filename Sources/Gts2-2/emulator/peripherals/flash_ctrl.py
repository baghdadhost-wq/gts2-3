# STM32L4R9 FLASH interface (Renode Python peripheral, IronPython 2.7).
#
# Models the parts of RM0432 section 3.7 that firmware updates use:
#   * KEYR unlock sequence 0x45670123, 0xCDEF89AB; a wrong key keeps CR
#     locked until reset; CR.LOCK = 1 locks again.
#   * Page erase: CR.PER + PNB + BKER + STRT fills the page with 0xFF.
#     Page size follows OPTR.DBANK: 4 KB pages in two 1 MB banks (DBANK = 1)
#     or 8 KB pages in one bank (DBANK = 0).
#   * Mass erase: MER1 / MER2 (+ STRT).
#   * SR: EOP (only with CR.EOPIE), PGSERR when STRT is set without an
#     erase request or with PG set too; flags clear by writing 1.
#   * CR writes while locked are ignored.
#   * OPTR reads as RDP level 0 (0xAA) with DBANK = 1. The real watch's
#     option bytes are NOT known (docs/HARDWARE.md); this is the model's
#     value, not a measurement.
# Not modelled: programming itself. Writes to the flash memory go straight
# to the memory model, so programming without PG or over non-erased
# double-words is NOT rejected here as on silicon (docs/GAPS.md). Firmware
# must verify what it programmed (CRC) - which also catches it on silicon.
# Every other register is stored and read back (ACR latency etc.).

FLASH_BASE = 0x08000000
KEY1 = 0x45670123
KEY2 = 0xCDEF89AB

if request.IsInit:
    regs = {}
    st = {'cr': 0x80000000, 'sr': 0, 'key_stage': 0, 'key_fail': False,
          'erases': 0, 'optr': 0x000000AA | (1 << 22)}

    def machine_bus():
        ok, m = emulationManager.Instance.CurrentEmulation.TryGetMachineForPeripheral(self)
        return m.SystemBus

    def fill(addr, size):
        from System import Array, Byte
        bus = machine_bus()
        chunk = Array[Byte]([0xFF] * 1024)
        for off in range(0, size, 1024):
            bus.WriteBytes(chunk, addr + off)

    def do_strt(cr):
        dbank = (st['optr'] >> 22) & 1
        per = cr & (1 << 1)
        mer1 = cr & (1 << 2)
        mer2 = cr & (1 << 15)
        pg = cr & 1
        if pg or not (per or mer1 or mer2):
            st['sr'] |= (1 << 7)                      # PGSERR
            return
        if per:
            pnb = (cr >> 3) & 0xFF
            if dbank:
                bank = (cr >> 11) & 1
                addr = FLASH_BASE + bank * 0x100000 + pnb * 0x1000
                size = 0x1000
            else:
                addr = FLASH_BASE + pnb * 0x2000
                size = 0x2000
            fill(addr, size)
            st['erases'] += 1
            self.Log(LogLevel.Debug, "page erase 0x%08X (%d bytes)" % (addr, size))
        if mer1:
            fill(FLASH_BASE, 0x100000)
        if mer2:
            fill(FLASH_BASE + 0x100000, 0x100000)
        if cr & (1 << 24):                            # EOPIE
            st['sr'] |= 1                             # EOP

elif request.IsWrite:
    off = request.Offset
    v = request.Value
    if off == 0x08:                                   # KEYR
        if st['key_fail']:
            pass
        elif st['key_stage'] == 0 and v == KEY1:
            st['key_stage'] = 1
        elif st['key_stage'] == 1 and v == KEY2:
            st['cr'] &= ~0x80000000                   # unlocked
            st['key_stage'] = 0
        else:
            st['key_fail'] = True                     # locked until reset
            st['key_stage'] = 0
    elif off == 0x10:                                 # SR: write 1 to clear
        st['sr'] &= ~(v & 0x0000C3FB)
    elif off == 0x14:                                 # CR
        if st['cr'] & 0x80000000:
            pass                                      # locked: ignored
        else:
            st['cr'] = v & ~(1 << 16)                 # STRT reads back 0
            if v & (1 << 16):
                do_strt(v)
    elif off == 0x20:                                 # OPTR: writes need the option unlock; ignored
        pass
    else:
        regs[off] = v

elif request.IsRead:
    off = request.Offset
    if off == 0x10:
        request.Value = st['sr']                      # BSY always 0: operations complete at once
    elif off == 0x14:
        request.Value = st['cr']
    elif off == 0x20:
        request.Value = st['optr']
    elif off == 0x3F0:                                # test hook: number of page erases (reserved offset)
        request.Value = st['erases']
    else:
        request.Value = regs.get(off, 0) & 0xFFFFFFFF
