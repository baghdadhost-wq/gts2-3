//
// Gts2Ltdc - STM32 LTDC register model with interrupts, for DSI adapted
// command mode (no continuous video timing).
//
//   * All registers are stored and read back.
//   * IER/ISR/ICR: LIF (line), FUIF, TERRIF, RRIF (register reload).
//   * SRCR: a reload request (IMR or VBR) completes at once and sets RRIF.
//   * Frame transfer: the DSI model writes the emulator-only register
//     FRAME_DONE (offset 0x3FC) when it has pushed a frame; this raises the
//     line interrupt (LIF) and completes a pending vertical-blanking reload.
//   * CDSR reports VDES/HDES set (display enable) so polling loops end.
//   * IRQ  -> global LTDC interrupt (LIF, RRIF), ErrorIRQ -> FUIF/TERRIF.
//
// Licensed under the MIT License.
//
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.Video
{
    public class Gts2Ltdc : IDoubleWordPeripheral, IKnownSize
    {
        public Gts2Ltdc()
        {
            IRQ = new GPIO();
            ErrorIRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; private set; }
        public GPIO ErrorIRQ { get; private set; }
        public long Size { get { return 0x400; } }
        public int FramesDone { get; private set; }
        public int LineInterrupts { get; private set; }

        public void Reset()
        {
            regs.Clear();
            isr = 0;
            reloadPending = false;
            Update();
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case Isr: return isr;
            case Cdsr: return 0x0F;                         // VDES|HDES|VSYNCS|HSYNCS
            case Srcr: return reloadPending ? 2u : 0u;
            default:
                uint v;
                return regs.TryGetValue(offset, out v) ? v : 0u;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case Icr:
                isr &= ~value;
                Update();
                return;
            case Ier:
                regs[offset] = value;
                Update();
                return;
            case Srcr:
                if((value & 1) != 0)                        // IMR: immediate reload
                {
                    isr |= RrIf;
                    Update();
                }
                if((value & 2) != 0)                        // VBR: at next frame
                {
                    reloadPending = true;
                }
                return;
            case FrameDone:
                OnFrameDone();
                return;
            default:
                regs[offset] = value;
                return;
            }
        }

        private void OnFrameDone()
        {
            FramesDone++;
            isr |= LIf;
            LineInterrupts++;
            if(reloadPending)
            {
                reloadPending = false;
                isr |= RrIf;
            }
            Update();
        }

        private void Update()
        {
            uint ier;
            regs.TryGetValue(Ier, out ier);
            IRQ.Set((isr & ier & (LIf | RrIf)) != 0);
            ErrorIRQ.Set((isr & ier & 0x6) != 0);
        }

        private readonly Dictionary<long, uint> regs = new Dictionary<long, uint>();
        private uint isr;
        private bool reloadPending;

        private const long Srcr = 0x24, Ier = 0x34, Isr = 0x38, Icr = 0x3C, Cdsr = 0x48, FrameDone = 0x3FC;
        private const uint LIf = 1u << 0, RrIf = 1u << 3;
    }
}
