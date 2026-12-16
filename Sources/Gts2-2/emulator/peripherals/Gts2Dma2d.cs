//
// Gts2Dma2d - STM32L4+ Chrom-ART (DMA2D) model.
//
// Written because the stock firmware's HAL_DMA2D_IRQHandler only clears
// flags whose interrupt is enabled, and needs the interrupt line to follow
// (ISR & enables) exactly as the hardware does; otherwise the CPU loops in
// the DMA2D interrupt forever.
//
//   * Modes: M2M, M2M_PFC, M2M_BLEND, R2M (CR.MODE[17:16]).
//   * Input formats: ARGB8888, RGB888, RGB565, ARGB1555, ARGB4444, L8, AL44,
//     AL88, L4, A8, A4 (with CLUT for L8/L4/AL44/AL88; colour register for
//     A8/A4). Alpha modes none/replace/multiply, alpha invert, R/B swap.
//   * Output formats: ARGB8888, RGB888, RGB565, ARGB1555, ARGB4444.
//   * CLUT loading (FGPFCCR/BGPFCCR.START) from CMAR, CTCIF on completion.
//   * Transfers complete at once; START self-clears, TCIF is set.
//   * IRQ = ISR & CR[13:8] (TE, TC, TW, CAE, CTC, CE); IFCR clears.
//
// Licensed under the MIT License.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.DMA
{
    public class Gts2Dma2d : IDoubleWordPeripheral, IKnownSize
    {
        public Gts2Dma2d(IMachine machine)
        {
            this.machine = machine;
            IRQ = new GPIO();
            Reset();
        }

        public GPIO IRQ { get; private set; }
        public long Size { get { return 0x1000; } }
        public int Transfers { get; private set; }
        public int ClutLoads { get; private set; }

        // "mode/fgCM/bgCM/outCM=count" for every transfer kind seen.
        public string Stats
        {
            get
            {
                var parts = new System.Collections.Generic.List<string>();
                foreach(var kv in stats)
                {
                    parts.Add(kv.Key + "=" + kv.Value);
                }
                return string.Join(" ", parts);
            }
        }

        public void Reset()
        {
            Array.Clear(regs, 0, regs.Length);
            Array.Clear(fgClut, 0, fgClut.Length);
            Array.Clear(bgClut, 0, bgClut.Length);
            isr = 0;
            Update();
        }

        public uint ReadDoubleWord(long offset)
        {
            if(offset == Isr)
            {
                return isr;
            }
            if(offset >= 0x400 && offset < 0x800)
            {
                return fgClut[(offset - 0x400) / 4];
            }
            if(offset >= 0x800 && offset < 0xC00)
            {
                return bgClut[(offset - 0x800) / 4];
            }
            return offset < 0x50 ? regs[offset / 4] : 0u;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset >= 0x400 && offset < 0x800)
            {
                fgClut[(offset - 0x400) / 4] = value;
                return;
            }
            if(offset >= 0x800 && offset < 0xC00)
            {
                bgClut[(offset - 0x800) / 4] = value;
                return;
            }
            if(offset >= 0x50)
            {
                return;
            }
            switch(offset)
            {
            case Isr:
                return;
            case Ifcr:
                isr &= ~(value & 0x3F);
                Update();
                return;
            case Cr:
                regs[0] = value & ~0x7u;
                if((value & 0x4) != 0)                          // ABORT
                {
                    Update();
                    return;
                }
                if((value & 0x1) != 0)
                {
                    RunTransfer();
                }
                Update();
                return;
            case FgPfccr:
            case BgPfccr:
                regs[offset / 4] = value & ~(1u << 5);
                if((value & (1u << 5)) != 0)
                {
                    LoadClut(offset == FgPfccr);
                }
                return;
            default:
                regs[offset / 4] = value;
                return;
            }
        }

        // ------------------------------------------------------------------ transfers
        private void LoadClut(bool foreground)
        {
            var pfccr = regs[(foreground ? FgPfccr : BgPfccr) / 4];
            var cmar = regs[(foreground ? FgCmar : BgCmar) / 4];
            var count = (int)((pfccr >> 8) & 0xFF) + 1;
            var rgb888 = (pfccr & (1u << 4)) != 0;
            var clut = foreground ? fgClut : bgClut;
            var bus = machine.SystemBus;
            var data = bus.ReadBytes(cmar, count * (rgb888 ? 3 : 4));
            for(var i = 0; i < count; i++)
            {
                clut[i] = rgb888
                    ? 0xFF000000u | (uint)(data[3 * i] | (data[3 * i + 1] << 8) | (data[3 * i + 2] << 16))
                    : BitConverter.ToUInt32(data, 4 * i);
            }
            ClutLoads++;
            isr |= CtcIf;
            Update();
        }

        private void RunTransfer()
        {
            var mode = (regs[0] >> 16) & 0x3;
            var key = string.Format("{0}/{1}/{2}/{3}", mode, regs[FgPfccr / 4] & 0xF, regs[BgPfccr / 4] & 0xF, regs[Opfccr / 4] & 0x7);
            this.Log(LogLevel.Debug, "transfer {0} FGMAR 0x{1:X8} FGCMAR 0x{2:X8} FGPFCCR 0x{3:X8} BGMAR 0x{4:X8} OMAR 0x{5:X8} NLR 0x{6:X8} clut[1]=0x{7:X8}",
                     key, regs[FgMar / 4], regs[FgCmar / 4], regs[FgPfccr / 4], regs[BgMar / 4], regs[Omar / 4], regs[Nlr / 4], fgClut[1]);
            int seen;
            stats.TryGetValue(key, out seen);
            stats[key] = seen + 1;
            var nlr = regs[Nlr / 4];
            var width = (int)((nlr >> 16) & 0x3FFF);
            var height = (int)(nlr & 0xFFFF);
            var opfccr = regs[Opfccr / 4];
            var outCm = (int)(opfccr & 0x7);
            var outBpp = OutBytes(outCm);
            var omar = regs[Omar / 4];
            var oor = regs[Oor / 4] & 0xFFFF;
            var bus = machine.SystemBus;

            if(width == 0 || height == 0 || outBpp == 0)
            {
                isr |= TcIf;
                Transfers++;
                return;
            }

            var outPitch = (width + (int)oor) * outBpp;
            var line = new byte[width * outBpp];
            var fg = new uint[width];
            var bg = new uint[width];
            for(var y = 0; y < height; y++)
            {
                var outAddr = (ulong)omar + (ulong)(y * outPitch);
                if(mode == 3)                                       // R2M
                {
                    var c = OcolrToArgb(regs[Ocolr / 4], outCm, opfccr);
                    for(var x = 0; x < width; x++)
                    {
                        fg[x] = c;
                    }
                }
                else
                {
                    ReadLayer(true, y, width, fg);
                    if(mode == 2)
                    {
                        ReadLayer(false, y, width, bg);
                        for(var x = 0; x < width; x++)
                        {
                            fg[x] = Blend(fg[x], bg[x]);
                        }
                    }
                }
                for(var x = 0; x < width; x++)
                {
                    StorePixel(line, x * outBpp, outCm, opfccr, fg[x]);
                }
                bus.WriteBytes(line, outAddr);
            }
            Transfers++;
            isr |= TcIf;
        }

        private void ReadLayer(bool foreground, int y, int width, uint[] dst)
        {
            var pfccr = regs[(foreground ? FgPfccr : BgPfccr) / 4];
            var mar = regs[(foreground ? FgMar : BgMar) / 4];
            var lineSkip = regs[(foreground ? FgOr : BgOr) / 4] & 0xFFFF;
            var colr = regs[(foreground ? FgColr : BgColr) / 4] & 0xFFFFFF;
            var clut = foreground ? fgClut : bgClut;
            var cm = (int)(pfccr & 0xF);
            var am = (pfccr >> 16) & 0x3;
            var alpha = pfccr >> 24;
            var invert = (pfccr & (1u << 20)) != 0;
            var swapRb = (pfccr & (1u << 21)) != 0;
            var bus = machine.SystemBus;

            // Bits per pixel, so 4-bit formats can be addressed per line.
            var bits = InBits(cm);
            var pixelsPerLine = (long)width + lineSkip;
            var lineStartBit = (long)y * pixelsPerLine * bits;
            var startByte = lineStartBit / 8;
            var nibbleStart = (int)(lineStartBit % 8) / 4;          // 4-bit formats only
            var bytes = (int)((width * bits + 7) / 8 + 1);
            var data = bus.ReadBytes((ulong)(mar + startByte), bytes);

            for(var x = 0; x < width; x++)
            {
                uint argb;
                int i;
                switch(cm)
                {
                case 0:   // ARGB8888
                    argb = BitConverter.ToUInt32(data, 4 * x);
                    break;
                case 1:   // RGB888
                    i = 3 * x;
                    argb = 0xFF000000u | (uint)(data[i] | (data[i + 1] << 8) | (data[i + 2] << 16));
                    break;
                case 2:   // RGB565
                    argb = From565((uint)(data[2 * x] | (data[2 * x + 1] << 8)));
                    break;
                case 3:   // ARGB1555
                {
                    var v = (uint)(data[2 * x] | (data[2 * x + 1] << 8));
                    argb = ((v & 0x8000) != 0 ? 0xFF000000u : 0) | (Expand5((v >> 10) & 0x1F) << 16)
                           | (Expand5((v >> 5) & 0x1F) << 8) | Expand5(v & 0x1F);
                    break;
                }
                case 4:   // ARGB4444
                {
                    var v = (uint)(data[2 * x] | (data[2 * x + 1] << 8));
                    argb = (((v >> 12) & 0xF) * 0x11u << 24) | (((v >> 8) & 0xF) * 0x11u << 16)
                           | (((v >> 4) & 0xF) * 0x11u << 8) | ((v & 0xF) * 0x11u);
                    break;
                }
                case 5:   // L8
                    argb = clut[data[x]];
                    break;
                case 6:   // AL44
                {
                    var v = data[x];
                    argb = ((uint)((v >> 4) * 0x11) << 24) | (clut[v & 0xF] & 0xFFFFFF);
                    break;
                }
                case 7:   // AL88
                    argb = ((uint)data[2 * x + 1] << 24) | (clut[data[2 * x]] & 0xFFFFFF);
                    break;
                case 8:   // L4
                    argb = clut[Nibble(data, nibbleStart + x)];
                    break;
                case 9:   // A8
                    argb = ((uint)data[x] << 24) | colr;
                    break;
                case 10:  // A4
                    argb = ((uint)(Nibble(data, nibbleStart + x) * 0x11) << 24) | colr;
                    break;
                default:
                    argb = 0;
                    break;
                }
                var a = argb >> 24;
                if(invert)
                {
                    a = 255 - a;
                }
                if(am == 1)
                {
                    a = alpha;
                }
                else if(am == 2)
                {
                    a = (a * alpha) / 255;
                }
                argb = (a << 24) | (argb & 0xFFFFFF);
                if(swapRb)
                {
                    argb = (argb & 0xFF00FF00u) | ((argb >> 16) & 0xFF) | ((argb & 0xFF) << 16);
                }
                dst[x] = argb;
            }
        }

        private static uint Blend(uint fg, uint bg)
        {
            var af = fg >> 24;
            var ab = bg >> 24;
            var mult = af * ab / 255;
            var ar = af + ab - mult;
            if(ar == 0)
            {
                return 0;
            }
            uint result = ar << 24;
            for(var shift = 0; shift <= 16; shift += 8)
            {
                var cf = (fg >> shift) & 0xFF;
                var cb = (bg >> shift) & 0xFF;
                var c = (cf * af + cb * ab - cb * mult) / ar;
                result |= Math.Min(c, 255u) << shift;
            }
            return result;
        }

        private static void StorePixel(byte[] line, int i, int cm, uint opfccr, uint argb)
        {
            if((opfccr & (1u << 21)) != 0)                         // RBS
            {
                argb = (argb & 0xFF00FF00u) | ((argb >> 16) & 0xFF) | ((argb & 0xFF) << 16);
            }
            if((opfccr & (1u << 20)) != 0)                         // AI
            {
                argb ^= 0xFF000000u;
            }
            uint a = argb >> 24, r = (argb >> 16) & 0xFF, g = (argb >> 8) & 0xFF, b = argb & 0xFF;
            uint v;
            switch(cm)
            {
            case 0:
                line[i] = (byte)b; line[i + 1] = (byte)g; line[i + 2] = (byte)r; line[i + 3] = (byte)a;
                return;
            case 1:
                line[i] = (byte)b; line[i + 1] = (byte)g; line[i + 2] = (byte)r;
                return;
            case 2:
                v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
                break;
            case 3:
                v = ((a >> 7) << 15) | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
                break;
            default:
                v = ((a >> 4) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4);
                break;
            }
            line[i] = (byte)v;
            line[i + 1] = (byte)(v >> 8);
        }

        private static uint OcolrToArgb(uint ocolr, int cm, uint opfccr)
        {
            // OCOLR is given in the output format; convert to ARGB8888 so the
            // common store path writes it back unchanged.
            uint argb;
            switch(cm)
            {
            case 0: argb = ocolr; break;
            case 1: argb = 0xFF000000u | (ocolr & 0xFFFFFF); break;
            case 2: argb = From565(ocolr & 0xFFFF); break;
            case 3:
                argb = ((ocolr & 0x8000) != 0 ? 0xFF000000u : 0) | (Expand5((ocolr >> 10) & 0x1F) << 16)
                       | (Expand5((ocolr >> 5) & 0x1F) << 8) | Expand5(ocolr & 0x1F);
                break;
            default:
                argb = (((ocolr >> 12) & 0xF) * 0x11u << 24) | (((ocolr >> 8) & 0xF) * 0x11u << 16)
                       | (((ocolr >> 4) & 0xF) * 0x11u << 8) | ((ocolr & 0xF) * 0x11u);
                break;
            }
            // Undo the swaps StorePixel applies, so R2M writes OCOLR verbatim.
            if((opfccr & (1u << 20)) != 0)
            {
                argb ^= 0xFF000000u;
            }
            if((opfccr & (1u << 21)) != 0)
            {
                argb = (argb & 0xFF00FF00u) | ((argb >> 16) & 0xFF) | ((argb & 0xFF) << 16);
            }
            return argb;
        }

        private static uint From565(uint v)
        {
            var r = (v >> 11) & 0x1F;
            var g = (v >> 5) & 0x3F;
            var b = v & 0x1F;
            return 0xFF000000u | (Expand5(r) << 16) | (((g << 2) | (g >> 4)) << 8) | Expand5(b);
        }

        private static uint Expand5(uint v)
        {
            return (v << 3) | (v >> 2);
        }

        private static int Nibble(byte[] data, int index)
        {
            var b = data[index / 2];
            return (index & 1) == 0 ? (b & 0xF) : (b >> 4);
        }

        private static int InBits(int cm)
        {
            switch(cm)
            {
            case 0: return 32;
            case 1: return 24;
            case 2: case 3: case 4: case 7: return 16;
            case 8: case 10: return 4;
            default: return 8;
            }
        }

        private static int OutBytes(int cm)
        {
            switch(cm)
            {
            case 0: return 4;
            case 1: return 3;
            case 2: case 3: case 4: return 2;
            default: return 0;
            }
        }

        private void Update()
        {
            IRQ.Set((isr & ((regs[0] >> 8) & 0x3F)) != 0);
        }

        private readonly IMachine machine;
        private readonly uint[] regs = new uint[0x50 / 4];
        private readonly uint[] fgClut = new uint[256];
        private readonly uint[] bgClut = new uint[256];
        private uint isr;
        private readonly System.Collections.Generic.SortedDictionary<string, int> stats = new System.Collections.Generic.SortedDictionary<string, int>();

        private const long Cr = 0x00, Isr = 0x04, Ifcr = 0x08, FgMar = 0x0C, FgOr = 0x10, BgMar = 0x14,
            BgOr = 0x18, FgPfccr = 0x1C, FgColr = 0x20, BgPfccr = 0x24, BgColr = 0x28, FgCmar = 0x2C,
            BgCmar = 0x30, Opfccr = 0x34, Ocolr = 0x38, Omar = 0x3C, Oor = 0x40, Nlr = 0x44;
        private const uint TcIf = 1u << 1, CtcIf = 1u << 4;
    }
}
