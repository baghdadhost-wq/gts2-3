//
// Gts2Dma - STM32L4 DMA controller (channel-based, 7 channels) for Renode.
//
// Renode's STM32 I2C/USART/SPI models do not raise DMA requests, so this
// model derives the request from each channel's peripheral address (CPAR):
//   I2Cx RXDR  -> transfer when ISR.RXNE,   I2Cx TXDR -> when ISR.TXIS
//   USART RDR  -> when ISR.RXNE,           USART TDR -> when ISR.TXE
//   SPI DR     -> RX when SR.RXNE / TX when SR.TXE
//   ADC DR     -> when ISR.EOC
//   anything else (or MEM2MEM) -> transfer immediately
// A periodic timer services enabled channels. TC/HT/GIF flags and the
// per-channel interrupt lines behave as on silicon (CNDTR, PINC/MINC, CIRC,
// PSIZE/MSIZE). DMAMUX request routing is not needed by this approach.
//
// Licensed under the MIT License.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.Timers;
using Antmicro.Renode.Time;

namespace Antmicro.Renode.Peripherals.DMA
{
    public class Gts2Dma : IDoubleWordPeripheral, IKnownSize, INumberedGPIOOutput
    {
        public Gts2Dma(IMachine machine, int numberOfChannels = 7, long serviceFrequency = 200000)
        {
            this.machine = machine;
            channels = new Channel[numberOfChannels];
            var gpios = new Dictionary<int, IGPIO>();
            for(var i = 0; i < numberOfChannels; i++)
            {
                channels[i] = new Channel();
                gpios[i] = new GPIO();
            }
            Connections = gpios;
            timer = new LimitTimer(machine.ClockSource, (ulong)serviceFrequency, this, "dma-service",
                                   limit: 1, enabled: true, eventEnabled: true, autoUpdate: true);
            timer.LimitReached += Service;
            Reset();
        }

        public long Size { get { return 0x400; } }
        public IReadOnlyDictionary<int, IGPIO> Connections { get; private set; }
        public int TransfersCompleted { get; private set; }

        public void Reset()
        {
            foreach(var c in channels)
            {
                c.Ccr = c.Cndtr = c.Cpar = c.Cmar = 0;
                c.Flags = 0;
                c.Remaining = 0;
                c.PeripheralPointer = c.MemoryPointer = 0;
            }
            UpdateIrqs();
        }

        public uint ReadDoubleWord(long offset)
        {
            if(offset == 0x00)
            {
                uint isr = 0;
                for(var i = 0; i < channels.Length; i++)
                {
                    isr |= (channels[i].Flags & 0xF) << (4 * i);
                }
                return isr;
            }
            if(offset == 0x04)
            {
                return 0;
            }
            Channel ch;
            int reg;
            if(!Decode(offset, out ch, out reg))
            {
                return 0;
            }
            switch(reg)
            {
            case 0: return ch.Ccr;
            case 1: return (ch.Ccr & 1) != 0 ? (uint)ch.Remaining : ch.Cndtr;
            case 2: return ch.Cpar;
            case 3: return ch.Cmar;
            default: return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset == 0x04)                               // IFCR
            {
                for(var i = 0; i < channels.Length; i++)
                {
                    var bits = (value >> (4 * i)) & 0xF;
                    if((bits & 1) != 0)
                    {
                        bits = 0xF;                          // CGIF clears all
                    }
                    channels[i].Flags &= ~bits;
                }
                UpdateIrqs();
                return;
            }
            Channel ch;
            int reg;
            if(!Decode(offset, out ch, out reg))
            {
                return;
            }
            switch(reg)
            {
            case 0:
                var wasEnabled = (ch.Ccr & 1) != 0;
                ch.Ccr = value;
                if(!wasEnabled && (value & 1) != 0)
                {
                    ch.Remaining = (int)(ch.Cndtr & 0xFFFF);
                    ch.PeripheralPointer = ch.Cpar;
                    ch.MemoryPointer = ch.Cmar;
                    ch.Base = (ulong)(ch.Cpar & ~0x3FFu);
                    ch.Kind = Classify(ch.Cpar, (value & DirMemToPeriph) != 0, (value & Mem2Mem) != 0);
                }
                break;
            case 1: ch.Cndtr = value & 0xFFFF; break;
            case 2: ch.Cpar = value; break;
            case 3: ch.Cmar = value; break;
            }
            UpdateIrqs();
        }

        // ------------------------------------------------------------------ engine
        private void Service()
        {
            var sysbus = machine.SystemBus;
            var changed = false;
            for(var i = 0; i < channels.Length; i++)
            {
                var ch = channels[i];
                if((ch.Ccr & 1) == 0 || ch.Remaining <= 0)
                {
                    continue;
                }
                // Move as many items as the peripheral currently allows.
                for(var guard = 0; guard < 4096 && ch.Remaining > 0; guard++)
                {
                    if(!Ready(sysbus, ch))
                    {
                        break;
                    }
                    MoveOne(sysbus, ch);
                    ch.Remaining--;
                    changed = true;
                    var total = (int)(ch.Cndtr & 0xFFFF);
                    if(ch.Remaining == total / 2 && (ch.Ccr & HtIe) != 0)
                    {
                        ch.Flags |= FlagHt | FlagGif;
                    }
                    else if(ch.Remaining == total / 2)
                    {
                        ch.Flags |= FlagHt;
                    }
                    if(ch.Remaining == 0)
                    {
                        ch.Flags |= FlagTc | FlagGif;
                        TransfersCompleted++;
                        if((ch.Ccr & Circular) != 0)
                        {
                            ch.Remaining = total;
                            ch.PeripheralPointer = ch.Cpar;
                            ch.MemoryPointer = ch.Cmar;
                        }
                        break;
                    }
                }
            }
            if(changed)
            {
                UpdateIrqs();
            }
        }

        private bool Ready(IBusController sysbus, Channel ch)
        {
            switch(ch.Kind)
            {
            case Kind.I2cRx: return (sysbus.ReadDoubleWord(ch.Base + 0x18) & (1u << 2)) != 0;
            case Kind.I2cTx: return (sysbus.ReadDoubleWord(ch.Base + 0x18) & (1u << 1)) != 0;
            case Kind.UsartRx: return (sysbus.ReadDoubleWord(ch.Base + 0x1C) & (1u << 5)) != 0;
            case Kind.UsartTx: return (sysbus.ReadDoubleWord(ch.Base + 0x1C) & (1u << 7)) != 0;
            case Kind.SpiRx: return (sysbus.ReadDoubleWord(ch.Base + 0x08) & (1u << 0)) != 0;
            case Kind.SpiTx: return (sysbus.ReadDoubleWord(ch.Base + 0x08) & (1u << 1)) != 0;
            case Kind.AdcRx: return (sysbus.ReadDoubleWord(ch.Base + 0x00) & (1u << 2)) != 0;
            default: return true;
            }
        }

        private void MoveOne(IBusController sysbus, Channel ch)
        {
            var toPeripheral = (ch.Ccr & DirMemToPeriph) != 0 && (ch.Ccr & Mem2Mem) == 0;
            var pSize = 1 << (int)((ch.Ccr >> 8) & 3);
            var mSize = 1 << (int)((ch.Ccr >> 10) & 3);
            ulong src = toPeripheral ? ch.MemoryPointer : ch.PeripheralPointer;
            ulong dst = toPeripheral ? ch.PeripheralPointer : ch.MemoryPointer;
            var srcSize = toPeripheral ? mSize : pSize;
            var dstSize = toPeripheral ? pSize : mSize;
            uint value;
            switch(srcSize)
            {
            case 1: value = sysbus.ReadByte(src); break;
            case 2: value = sysbus.ReadWord(src); break;
            default: value = sysbus.ReadDoubleWord(src); break;
            }
            switch(dstSize)
            {
            case 1: sysbus.WriteByte(dst, (byte)value); break;
            case 2: sysbus.WriteWord(dst, (ushort)value); break;
            default: sysbus.WriteDoubleWord(dst, value); break;
            }
            if((ch.Ccr & PInc) != 0)
            {
                ch.PeripheralPointer += (uint)pSize;
            }
            if((ch.Ccr & MInc) != 0)
            {
                ch.MemoryPointer += (uint)mSize;
            }
        }

        private static Kind Classify(uint cpar, bool memToPeriph, bool mem2mem)
        {
            if(mem2mem)
            {
                return Kind.Immediate;
            }
            var block = cpar & ~0x3FFu;
            var offset = cpar & 0x3FF;
            foreach(var i2c in new uint[] { 0x40005400, 0x40005800, 0x40005C00, 0x40008400 })
            {
                if(block == i2c && offset == 0x24) { return Kind.I2cRx; }
                if(block == i2c && offset == 0x28) { return Kind.I2cTx; }
            }
            foreach(var usart in new uint[] { 0x40013800, 0x40004400, 0x40004800, 0x40004C00, 0x40005000, 0x40008000 })
            {
                if(block == usart && offset == 0x24) { return Kind.UsartRx; }
                if(block == usart && offset == 0x28) { return Kind.UsartTx; }
            }
            foreach(var spi in new uint[] { 0x40013000, 0x40003800, 0x40003C00 })
            {
                if(block == spi && offset == 0x0C) { return memToPeriph ? Kind.SpiTx : Kind.SpiRx; }
            }
            if(block == 0x50040000 && offset == 0x40)
            {
                return Kind.AdcRx;
            }
            return Kind.Immediate;
        }

        private bool Decode(long offset, out Channel ch, out int reg)
        {
            ch = null;
            reg = -1;
            if(offset < 0x08)
            {
                return false;
            }
            var index = (int)((offset - 0x08) / 0x14);
            reg = (int)(((offset - 0x08) % 0x14) / 4);
            if(index >= channels.Length || reg > 3)
            {
                return false;
            }
            ch = channels[index];
            return true;
        }

        private void UpdateIrqs()
        {
            for(var i = 0; i < channels.Length; i++)
            {
                var ch = channels[i];
                var active = ((ch.Flags & FlagTc) != 0 && (ch.Ccr & TcIe) != 0)
                          || ((ch.Flags & FlagHt) != 0 && (ch.Ccr & HtIe) != 0)
                          || ((ch.Flags & FlagTe) != 0 && (ch.Ccr & TeIe) != 0);
                Connections[i].Set(active);
            }
        }

        private enum Kind { Immediate, I2cRx, I2cTx, UsartRx, UsartTx, SpiRx, SpiTx, AdcRx }

        private class Channel
        {
            public uint Ccr, Cndtr, Cpar, Cmar, Flags;
            public int Remaining;
            public uint PeripheralPointer, MemoryPointer;
            public ulong Base;
            public Kind Kind;
        }

        private readonly IMachine machine;
        private readonly Channel[] channels;
        private readonly LimitTimer timer;

        private const uint TcIe = 1u << 1, HtIe = 1u << 2, TeIe = 1u << 3, DirMemToPeriph = 1u << 4;
        private const uint Circular = 1u << 5, PInc = 1u << 6, MInc = 1u << 7, Mem2Mem = 1u << 14;
        private const uint FlagGif = 1u << 0, FlagTc = 1u << 1, FlagHt = 1u << 2, FlagTe = 1u << 3;
    }
}
