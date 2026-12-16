# STM32 OCTOSPI register-block stub (Renode Python peripheral, IronPython 2.7).
# SR always reports: not busy, transfer complete, FIFO threshold reached.
# Data is served directly from the memory-mapped window (ospi1_mem), so the
# indirect-mode data register only returns 0. Commands are logged to
# gts2_octospi.log to help identify the external flash part.

if request.IsInit:
    regs = {}
    SR = 0x20
    IR = 0x110

    def log_line(text):
        try:
            f = open("gts2_octospi.log", "a")
            f.write(text + "\n")
            f.close()
        except Exception:
            pass

elif request.IsWrite:
    regs[request.Offset] = request.Value
    if request.Offset == IR:
        log_line("CMD 0x%08X CCR=0x%08X AR=0x%08X" % (request.Value, regs.get(0x100, 0), regs.get(0x48, 0)))

elif request.IsRead:
    off = request.Offset
    v = regs.get(off, 0)
    if off == SR:
        v = 0x6                   # FTF | TCF, BUSY = 0
    request.Value = v & 0xFFFFFFFF
