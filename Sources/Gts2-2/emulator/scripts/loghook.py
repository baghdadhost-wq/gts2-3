# CPU hook for the stock firmware's log function (0x0801121C).
# Used by the peripheral survey: messages at the [I] level are filtered out
# by the firmware before they reach its SRAM log, so the hook records the
# format string and the first arguments of every call instead.
# Executed with execfile() from the hook; `self` is the CPU, `machine` the
# machine.
try:
    def _rd(a):
        return machine.SystemBus.ReadByte(a) & 0xFF

    def _str(a):
        if not (0x08000000 <= a < 0x08200000 or 0 < a < 0x00300000 or 0x20000000 <= a < 0x200A0000):
            return None
        out = []
        for i in range(160):
            c = _rd(a + i)
            if c == 0:
                break
            if c < 9 or c > 126:
                return None
            out.append(chr(c))
        s = ''.join(out)
        return s if len(s) >= 3 else None

    _regs = []
    for _i in range(4):
        try:
            _regs.append(int(self.GetRegisterUnsafe(_i).RawValue))
        except Exception:
            _regs.append(int(self.GetRegister(_i).RawValue))
    _parts = []
    for _v in _regs:
        _s = _str(_v)
        _parts.append(repr(_s) if _s is not None else '0x%X' % _v)
    _f = open(LOGHOOK_OUT, 'a')
    _f.write(' | '.join(_parts) + '\n')
    _f.close()
except Exception as _e:
    try:
        _f = open(LOGHOOK_OUT, 'a')
        _f.write('hook error: %s\n' % _e)
        _f.close()
    except Exception:
        pass
