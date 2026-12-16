//
// Gts2SpiDevice - generic register-file SPI target for the GTS 2 board model.
// Protocols (constructor "protocol"):
//   "st"     ST MEMS style: first byte = address | 0x80 for read, then data
//            with auto-increment (LSM6DSO, LPS27HHW ...).
//   "maxim"  Maxim/ADI style: [register][0x80 read | 0x00 write][data...]
//            (MAX86171).
// Every transaction is logged at Debug level and counted, so unknown chips
// can be identified from the stock firmware's traffic.
//
// Licensed under the MIT License.
//
using System;
using System.Collections.Generic;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.SPI;

namespace Antmicro.Renode.Peripherals.Sensors
{
    public class Gts2SpiDevice : ISPIPeripheral
    {
        public Gts2SpiDevice(string chipName = "unknown", string protocol = "st",
                             int idRegister = -1, int idValue = 0)
        {
            ChipName = chipName;
            maxim = protocol == "maxim";
            this.idRegister = idRegister;
            this.idValue = idValue;
            Reset();
        }

        public void Reset()
        {
            Array.Clear(regs, 0, regs.Length);
            if(idRegister >= 0)
            {
                regs[idRegister & 0xFF] = (byte)idValue;
            }
            position = 0;
            TransactionCount = 0;
            current.Clear();
        }

        public byte Transmit(byte data)
        {
            current.Add(data);
            byte result = 0;
            if(!maxim)
            {
                if(position == 0)
                {
                    reading = (data & 0x80) != 0;
                    pointer = data & 0x7F;
                }
                else
                {
                    if(reading)
                    {
                        result = regs[pointer & 0xFF];
                    }
                    else
                    {
                        regs[pointer & 0xFF] = data;
                    }
                    pointer++;
                }
            }
            else
            {
                if(position == 0)
                {
                    pointer = data;
                }
                else if(position == 1)
                {
                    reading = (data & 0x80) != 0;
                }
                else
                {
                    if(reading)
                    {
                        result = regs[pointer & 0xFF];
                    }
                    else
                    {
                        regs[pointer & 0xFF] = data;
                    }
                    pointer++;
                }
            }
            position++;
            return result;
        }

        public void FinishTransmission()
        {
            if(current.Count > 0)
            {
                TransactionCount++;
                this.Log(LogLevel.Debug, "{0}: [{1}]", ChipName, BitConverter.ToString(current.ToArray()));
            }
            current.Clear();
            position = 0;
        }

        public void SetRegister(int register, int value)
        {
            regs[register & 0xFF] = (byte)value;
        }

        public string ChipName { get; private set; }
        public int TransactionCount { get; private set; }

        private readonly byte[] regs = new byte[256];
        private readonly List<byte> current = new List<byte>();
        private readonly bool maxim;
        private readonly int idRegister;
        private readonly int idValue;
        private int position;
        private int pointer;
        private bool reading;
    }
}
