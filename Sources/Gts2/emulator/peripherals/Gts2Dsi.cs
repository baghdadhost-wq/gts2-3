//
// Gts2Dsi - STM32L4R9 DSI host (adapted command mode) + GTS 2 AMOLED panel.
//
//   * Host: PLL lock / regulator ready, FIFOs always empty, generic and DCS
//     reads answered from a small panel register map (ID 00 91 90).
//   * Refresh: setting WCR.LTDCEN (HAL_DSI_Refresh) completes immediately:
//     WISR.ERIF is set, LTDCEN clears, IRQ raised when WIER.ERIE.
//   * Tearing effect: after DCS TEON (0x35) the TE output pin pulses at
//     60 Hz (GTS 2: PF11). WISR.TEIF is only set when TeOverLink is true
//     (the GTS 2 panel signals TE on the GPIO, not over the DSI link).
//   * Frame capture: on every refresh the LTDC layer-1 configuration and
//     framebuffer are read from the bus and written as
//     <FrameDirectory>/frame_NNNN.raw (header + pixels). Convert with
//     tools/frame_to_png.py. Enabled while FrameDirectory is non-empty.
//   * Every DSI packet is appended to gts2_dsi_dcs.log (same format as the
//     earlier Python stub).
//
// Licensed under the MIT License.
//
using System;
using System.Collections.Generic;
using System.IO;
using System.Text;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;

namespace Antmicro.Renode.Peripherals.Video
{
    public class Gts2Dsi : IDoubleWordPeripheral, IKnownSize
    {
        public Gts2Dsi(IMachine machine, ulong ltdcBase = 0x40016800)
        {
            this.machine = machine;
            this.ltdcBase = ltdcBase;
            IRQ = new GPIO();
            TE = new GPIO();
            panel = new Dictionary<int, byte>
            {
                { 0xDA, 0x00 }, { 0xDB, 0x91 }, { 0xDC, 0x90 },
                { 0x0A, 0x9C }, { 0x0C, 0x77 }, { 0x0E, 0x00 }, { 0x0F, 0xC0 }
            };
            teTimer = new LimitTimer(machine.ClockSource, 60, this, "te", limit: 1,
                                     enabled: true, eventEnabled: true, autoUpdate: true);
            teTimer.LimitReached += () =>
            {
                if(teEnabled)
                {
                    // Panel TE pin (GTS 2: PF11, rising edge)
                    TE.Set(true);
                    TE.Set(false);
                    TeCount++;
                }
                if(TeOverLink && (Reg(Wier) & 0x1) != 0)
                {
                    wisr |= 0x1;
                    Update();
                }
            };
            TeOverLink = false;
            LogPath = "gts2_dsi_dcs.log";
            FrameDirectory = "";
            MaxFrames = 50;
            Reset();
        }

        public GPIO IRQ { get; private set; }
        public GPIO TE { get; private set; }
        public bool TeOverLink { get; set; }
        public int TeCount { get; private set; }
        public long Size { get { return 0x800; } }
        public string LogPath { get; set; }
        public string FrameDirectory { get; set; }
        public int MaxFrames { get; set; }
        public int Refreshes { get; private set; }
        public int FramesSaved { get; private set; }
        public int Packets { get; private set; }
        public int DisplayOnCount { get; private set; }

        public void SetPanelRegister(int register, int value)
        {
            panel[register & 0xFF] = (byte)value;
        }

        public void Reset()
        {
            regs.Clear();
            payload.Clear();
            readback.Clear();
            wisr = 0;
            teEnabled = false;
            Refreshes = 0;
            Update();
        }

        public uint ReadDoubleWord(long offset)
        {
            switch(offset)
            {
            case Gpsr:
                return readback.Count > 0 ? 0x05u : 0x15u;      // CMDFE|PWRFE (+PRDFE when empty)
            case Gpdr:
                if(readback.Count > 0)
                {
                    var v = readback[0];
                    readback.RemoveAt(0);
                    return v;
                }
                return 0;
            case Wisr:
                return wisr | (1u << 8) | (1u << 12);           // PLLLS | RRS
            case Wcr:
                return Reg(Wcr);
            default:
                return Reg(offset);
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            switch(offset)
            {
            case Gpdr:
                payload.Add(value);
                return;
            case Ghcr:
                regs[offset] = value;
                HandlePacket(value);
                return;
            case Wifcr:
                wisr &= ~value;
                Update();
                return;
            case Wcr:
                regs[offset] = value;
                if((value & (1u << 2)) != 0)                    // LTDCEN: refresh request
                {
                    Refresh();
                    regs[offset] = value & ~(1u << 2);
                }
                return;
            case Wier:
                regs[offset] = value;
                Update();
                return;
            default:
                regs[offset] = value;
                return;
            }
        }

        // ------------------------------------------------------------------ packets
        private void HandlePacket(uint ghcr)
        {
            Packets++;
            var dt = (int)(ghcr & 0x3F);
            var p0 = (int)((ghcr >> 8) & 0xFF);
            var p1 = (int)((ghcr >> 16) & 0xFF);
            if(dt == 0x04 || dt == 0x14 || dt == 0x24 || dt == 0x06)
            {
                byte value;
                panel.TryGetValue(p0, out value);
                readback.Add(value);
                LogLine(string.Format("READ  DT=0x{0:X2} reg=0x{1:X2} -> 0x{2:X2}", dt, p0, value));
            }
            else if(dt == 0x29 || dt == 0x39)
            {
                var data = new List<byte>();
                foreach(var w in payload)
                {
                    data.Add((byte)w);
                    data.Add((byte)(w >> 8));
                    data.Add((byte)(w >> 16));
                    data.Add((byte)(w >> 24));
                }
                var count = p0 | (p1 << 8);
                if(data.Count > count)
                {
                    data.RemoveRange(count, data.Count - count);
                }
                var cmd = data.Count > 0 ? data[0] : 0;
                var sb = new StringBuilder();
                for(var i = 1; i < data.Count; i++)
                {
                    sb.Append(i > 1 ? " " : "").Append(data[i].ToString("X2"));
                }
                LogLine(string.Format("LONG  DT=0x{0:X2} cmd=0x{1:X2} data=[{2}]", dt, cmd, sb));
            }
            else
            {
                if(p0 == 0x29)
                {
                    DisplayOnCount++;                       // DISPON
                }
                if(p0 == 0x35)
                {
                    teEnabled = true;                       // TEON
                }
                else if(p0 == 0x34)
                {
                    teEnabled = false;                      // TEOFF
                }
                LogLine(string.Format("SHORT DT=0x{0:X2} cmd=0x{1:X2} param=0x{2:X2}", dt, p0, p1));
            }
            payload.Clear();
        }

        // ------------------------------------------------------------------ refresh
        private void Refresh()
        {
            Refreshes++;
            if(!string.IsNullOrEmpty(FrameDirectory) && FramesSaved < MaxFrames)
            {
                try
                {
                    CaptureFrame();
                }
                catch(Exception e)
                {
                    this.Log(LogLevel.Warning, "frame capture failed: {0}", e.Message);
                }
            }
            wisr |= 0x2;                                       // ERIF
            Update();
            // Tell the LTDC model the frame transfer finished (line/reload IRQ)
            machine.SystemBus.WriteDoubleWord(ltdcBase + 0x3FC, 1);
        }

        private void CaptureFrame()
        {
            var bus = machine.SystemBus;
            var l1 = ltdcBase + 0x84;
            var whpcr = bus.ReadDoubleWord(l1 + 0x04);
            var wvpcr = bus.ReadDoubleWord(l1 + 0x08);
            var pfcr = bus.ReadDoubleWord(l1 + 0x10) & 0x7;
            var cfbar = bus.ReadDoubleWord(l1 + 0x28);
            var cfblr = bus.ReadDoubleWord(l1 + 0x2C);
            var cfblnr = bus.ReadDoubleWord(l1 + 0x30) & 0x7FF;
            var pitch = (cfblr >> 16) & 0x1FFF;
            var lineLength = (cfblr & 0x1FFF) - 3;
            var hStart = whpcr & 0xFFF;
            var hStop = (whpcr >> 16) & 0xFFF;
            var vStart = wvpcr & 0x7FF;
            var vStop = (wvpcr >> 16) & 0x7FF;
            if(cfbar == 0 || pitch == 0 || cfblnr == 0 || cfblnr > 2048 || pitch > 16384)
            {
                this.Log(LogLevel.Debug, "refresh without a valid layer (CFBAR 0x{0:X8})", cfbar);
                return;
            }
            byte[] pixels;
            if(cfbar >= GfxmmuVirtualBase && cfbar < GfxmmuVirtualBase + 0x1000000)
            {
                // Framebuffer behind the GFXMMU. In the emulator the virtual
                // window is plain memory that the firmware (CPU and DMA2D)
                // draws into, so read it directly with the virtual line pitch;
                // fall back to the LUT translation if that window is empty.
                var cr = bus.ReadDoubleWord(GfxmmuBase);
                var virtualPitch = (cr & (1u << 6)) != 0 ? 3072u : 4096u;
                pixels = new byte[lineLength * cfblnr];
                var any = false;
                for(uint y = 0; y < cfblnr; y++)
                {
                    var row = bus.ReadBytes(cfbar + y * virtualPitch, (int)lineLength);
                    Array.Copy(row, 0, pixels, y * lineLength, row.Length);
                    if(!any && Array.Exists(row, b => b != 0))
                    {
                        any = true;
                    }
                }
                if(!any)
                {
                    pixels = ReadThroughGfxmmu(bus, cfbar, lineLength, cfblnr);
                }
                pitch = lineLength;
            }
            else
            {
                pixels = bus.ReadBytes(cfbar, (int)(pitch * cfblnr));
            }
            Directory.CreateDirectory(FrameDirectory);
            var path = Path.Combine(FrameDirectory, string.Format("frame_{0:D4}.raw", FramesSaved));
            using(var f = new BinaryWriter(File.Create(path)))
            {
                f.Write(Encoding.ASCII.GetBytes("GTS2FRM1"));
                f.Write(pfcr);
                f.Write(pitch);
                f.Write(lineLength);
                f.Write(cfblnr);
                f.Write(cfbar);
                f.Write(hStart);
                f.Write(hStop);
                f.Write(vStart);
                f.Write(vStop);
                f.Write(pixels);
            }
            FramesSaved++;
            this.Log(LogLevel.Info, "frame {0} saved: {1} ({2} lines x pitch {3}, format {4})",
                     FramesSaved, path, cfblnr, pitch, pfcr);
        }

        private byte[] ReadThroughGfxmmu(IBusController bus, uint cfbar, uint lineLength, uint lines)
        {
            var cr = bus.ReadDoubleWord(GfxmmuBase + 0x00);
            var lineBytes = (cr & (1u << 6)) != 0 ? 3072u : 4096u;      // 192BM
            var offset = cfbar - GfxmmuVirtualBase;
            var buffer = offset >> 22;
            var firstLine = (offset & 0x3FFFFF) / lineBytes;
            var startInLine = (offset & 0x3FFFFF) % lineBytes;
            var bufferBase = bus.ReadDoubleWord(GfxmmuBase + 0x20 + 4 * buffer) & 0xFFFFFFF0u;
            var result = new byte[lineLength * lines];
            for(uint y = 0; y < lines; y++)
            {
                var line = firstLine + y;
                if(line >= 1024)
                {
                    break;
                }
                var lutLow = bus.ReadDoubleWord(GfxmmuBase + 0x1000 + 8 * line);
                var lutHigh = bus.ReadDoubleWord(GfxmmuBase + 0x1004 + 8 * line);
                if((lutLow & 1) == 0)
                {
                    continue;                                          // line disabled
                }
                var fvb = (lutLow >> 8) & 0xFF;
                var lvb = (lutLow >> 16) & 0xFF;
                long lineOffset = lutHigh & 0x3FFFF0;
                if((lineOffset & 0x200000) != 0)
                {
                    lineOffset -= 0x400000;                            // two's complement
                }
                for(uint x = 0; x < lineLength; x += 16)
                {
                    var block = (startInLine + x) / 16;
                    if(block < fvb || block > lvb)
                    {
                        continue;
                    }
                    var phys = (ulong)((long)bufferBase + lineOffset + block * 16);
                    var chunk = bus.ReadBytes(phys, (int)Math.Min(16, lineLength - x));
                    Array.Copy(chunk, 0, result, y * lineLength + x, chunk.Length);
                }
            }
            return result;
        }

        // ------------------------------------------------------------------ helpers
        private void Update()
        {
            var wier = Reg(Wier);
            IRQ.Set(((wisr & 0x1) != 0 && (wier & 0x1) != 0) || ((wisr & 0x2) != 0 && (wier & 0x2) != 0));
        }

        private uint Reg(long offset)
        {
            uint v;
            return regs.TryGetValue(offset, out v) ? v : 0u;
        }

        private void LogLine(string text)
        {
            if(string.IsNullOrEmpty(LogPath))
            {
                return;
            }
            try
            {
                File.AppendAllText(LogPath, text + "\n");
            }
            catch(Exception)
            {
            }
        }

        private readonly IMachine machine;
        private readonly ulong ltdcBase;
        private readonly LimitTimer teTimer;
        private readonly Dictionary<long, uint> regs = new Dictionary<long, uint>();
        private readonly Dictionary<int, byte> panel;
        private readonly List<uint> payload = new List<uint>();
        private readonly List<uint> readback = new List<uint>();
        private uint wisr;
        private bool teEnabled;

        private const ulong GfxmmuBase = 0x4002C000;
        private const uint GfxmmuVirtualBase = 0x30000000;
        private const long Ghcr = 0x6C, Gpdr = 0x70, Gpsr = 0x74;
        private const long Wcr = 0x404, Wier = 0x408, Wisr = 0x40C, Wifcr = 0x410;
    }
}
