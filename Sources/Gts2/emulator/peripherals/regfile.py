# Generic register file (Renode Python peripheral, IronPython 2.7).
# Every write is stored and read back unchanged; unwritten registers read 0.
# Used for PWR, FLASH interface, GFXMMU, OCTOSPIM and other blocks whose
# status bits are "ready/idle" when zero.

if request.IsInit:
    regs = {}
elif request.IsWrite:
    regs[request.Offset] = request.Value
elif request.IsRead:
    request.Value = regs.get(request.Offset, 0) & 0xFFFFFFFF
