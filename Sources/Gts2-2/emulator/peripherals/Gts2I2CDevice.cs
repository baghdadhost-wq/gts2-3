//
// Gts2I2CDevice - generic register-file I2C target used for every chip on the
// GTS 2 board model. It behaves like a typical sensor:
//   * the first `addressBytes` bytes of each write select a register,
//   * remaining bytes are written with auto-increment,
//   * reads return bytes from the selected register with auto-increment,
//   * `dataBytes` > 1 models chips whose registers are 16-bit (e.g. MAX1726x,
//     little-endian), so register N lives at byte offset N * dataBytes.
// It also counts transactions so tests can prove the firmware really talked
// to each chip.
//
// Licensed under the MIT License.
//
using System;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.I2C;

namespace Antmicro.Renode.Peripherals.Sensors
{
    public class Gts2I2CDevice : II2CPeripheral
    {
        public Gts2I2CDevice(string chipName = "unknown", int addressBytes = 1, int dataBytes = 1,
                             int idRegister = -1, int idValue = 0, int idBytes = 1)
        {
            if(addressBytes < 1 || addressBytes > 2)
            {
                throw new ArgumentException("addressBytes must be 1 or 2");
            }
            if(dataBytes != 1 && dataBytes != 2 && dataBytes != 4)
            {
                throw new ArgumentException("dataBytes must be 1, 2 or 4");
            }
            ChipName = chipName;
            this.addressBytes = addressBytes;
            this.dataBytes = dataBytes;
            this.idRegister = idRegister;
            this.idValue = idValue;
            this.idBytes = idBytes;
            memory = new byte[(1 << (8 * addressBytes)) * dataBytes];
            Reset();
        }

        public virtual void Reset()
        {
            Array.Clear(memory, 0, memory.Length);
            pointer = 0;
            addressReceived = 0;
            addressAccumulator = 0;
            TransactionCount = 0;
            BytesWritten = 0;
            BytesRead = 0;
            if(idRegister >= 0)
            {
                var baseOffset = idRegister * dataBytes;
                for(var i = 0; i < idBytes; i++)
                {
                    Poke(baseOffset + i, (byte)((idValue >> (8 * i)) & 0xFF));
                }
            }
        }

        public void Write(byte[] data)
        {
            if(data == null || data.Length == 0)
            {
                return;
            }
            TransactionCount++;
            var i = 0;
            // Renode may deliver one I2C write as several Write() calls; the
            // register address is only taken from the first bytes of a
            // transaction (until STOP/FinishTransmission or a read).
            for(; i < data.Length && addressReceived < addressBytes; i++)
            {
                addressAccumulator = (addressAccumulator << 8) | data[i];
                addressReceived++;
                if(addressReceived == addressBytes)
                {
                    pointer = addressAccumulator * dataBytes;
                }
            }
            var register = addressAccumulator;
            for(; i < data.Length; i++)
            {
                Poke(pointer, data[i]);
                pointer++;
                BytesWritten++;
                if(pointer % dataBytes == 0)
                {
                    OnRegisterWritten((pointer / dataBytes - 1) & RegisterMask);
                }
            }
            var payload = data.Length > addressBytes ? BitConverter.ToString(data, addressBytes) : "";
            this.Log(LogLevel.Debug, "{0}: W reg=0x{1:X} data=[{2}]", ChipName, register, payload);
        }

        public byte[] Read(int count = 1)
        {
            TransactionCount++;
            addressReceived = 0;
            addressAccumulator = 0;
            var result = new byte[count];
            for(var i = 0; i < count; i++)
            {
                if(pointer % dataBytes == 0)
                {
                    OnRegisterRead((pointer / dataBytes) & RegisterMask);
                }
                result[i] = Peek(pointer);
                pointer++;
            }
            BytesRead += count;
            this.Log(LogLevel.Debug, "{0}: R {1} bytes=[{2}]", ChipName, count, BitConverter.ToString(result));
            return result;
        }

        public void FinishTransmission()
        {
            // Register pointer is kept between transactions, like most sensors;
            // the next write starts with a register address again.
            addressReceived = 0;
            addressAccumulator = 0;
        }

        // ---- monitor / test helpers -------------------------------------
        public void SetRegister(int register, int value)
        {
            var baseOffset = register * dataBytes;
            for(var i = 0; i < dataBytes; i++)
            {
                Poke(baseOffset + i, (byte)((value >> (8 * i)) & 0xFF));
            }
        }

        public void SetRegister16(int register, int value)
        {
            var baseOffset = register * dataBytes;
            Poke(baseOffset, (byte)(value & 0xFF));
            Poke(baseOffset + 1, (byte)((value >> 8) & 0xFF));
        }

        public int GetRegister(int register)
        {
            var baseOffset = register * dataBytes;
            var value = 0;
            for(var i = 0; i < dataBytes; i++)
            {
                value |= Peek(baseOffset + i) << (8 * i);
            }
            return value;
        }

        public string ChipName { get; private set; }
        public int TransactionCount { get; private set; }
        public int BytesWritten { get; private set; }
        public int BytesRead { get; private set; }

        // ---- hooks for chip models with behaviour --------------------------
        // Called after the firmware has written the last byte of a register.
        protected virtual void OnRegisterWritten(int register)
        {
        }

        // Called before the first byte of a register is returned to the firmware.
        protected virtual void OnRegisterRead(int register)
        {
        }

        protected int RegisterMask => (1 << (8 * addressBytes)) - 1;

        protected int Reg(int register)
        {
            return GetRegister(register);
        }

        protected void SetReg(int register, int value)
        {
            SetRegister(register, value);
        }

        // Signed 16-bit little-endian value into two consecutive 8-bit registers.
        protected void SetLe16(int register, int value)
        {
            value = Math.Max(-32768, Math.Min(32767, value));
            SetRegister(register, value & 0xFF);
            SetRegister(register + 1, (value >> 8) & 0xFF);
        }

        protected void Poke(int offset, byte value)
        {
            memory[offset & (memory.Length - 1)] = value;
        }

        protected byte Peek(int offset)
        {
            return memory[offset & (memory.Length - 1)];
        }

        private int pointer;
        private int addressReceived;
        private int addressAccumulator;
        private readonly byte[] memory;
        private readonly int addressBytes;
        private readonly int dataBytes;
        private readonly int idRegister;
        private readonly int idValue;
        private readonly int idBytes;
    }
}
