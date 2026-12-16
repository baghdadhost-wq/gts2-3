# DBGMCU stub (Renode Python peripheral). IDCODE reports DEV_ID 0x470
# (STM32L4R/L4S); other registers are a plain register file.

if request.IsInit:
    regs = {}
elif request.IsWrite:
    regs[request.Offset] = request.Value
elif request.IsRead:
    if request.Offset == 0x0:
        request.Value = 0x10016470
    else:
        request.Value = regs.get(request.Offset, 0) & 0xFFFFFFFF
