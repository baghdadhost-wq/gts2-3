//
// Gts2HciController - minimal HCI (H4 over UART) model of the CYW43012
// Bluetooth controller, enough for a host stack to get past initialisation:
//   * parses H4 command packets (0x01, opcode, length, params),
//   * answers every command with an HCI_Command_Complete event, status 0,
//   * fills realistic return parameters for the common read commands,
//   * records the opcodes it saw (Opcodes / Log) so the boot sequence,
//     including any patchram download (vendor 0xFC4C / 0xFC4E), is visible.
// Connect it to the MCU UART through a UART hub (see gts2.resc).
//
// Licensed under the MIT License.
//
using System;
using System.Collections.Generic;
using System.Linq;
using Antmicro.Migrant;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;
using Antmicro.Renode.Peripherals.UART;

namespace Antmicro.Renode.Peripherals.UART
{
    public class Gts2HciController : IUART, IDoubleWordPeripheral, IKnownSize
    {
        public Gts2HciController()
        {
            Reset();
        }

        public void Reset()
        {
            rx.Clear();
        }

        public void WriteChar(byte value)
        {
            rx.Add(value);
            Process();
        }

        // Debug window (not part of the real SoC): 0x0 = commands handled.
        public long Size { get { return 0x10; } }

        public uint ReadDoubleWord(long offset)
        {
            return offset == 0 ? (uint)CommandCount : 0u;
        }

        public void WriteDoubleWord(long offset, uint value)
        {
        }

        public uint BaudRate { get { return 115200; } }
        public Bits StopBits { get { return Bits.One; } }
        public Parity ParityBit { get { return Parity.None; } }

        [field: Transient]
        public event Action<byte> CharReceived;

        public int CommandCount { get; private set; }

        public string Opcodes
        {
            get { return string.Join(" ", seen.Select(o => o.ToString("X4"))); }
        }

        private void Process()
        {
            while(rx.Count > 0)
            {
                if(rx[0] != 0x01)
                {
                    // Not a command packet (ACL data 0x02 etc.): drop the byte.
                    rx.RemoveAt(0);
                    continue;
                }
                if(rx.Count < 4)
                {
                    return;
                }
                var length = rx[3];
                if(rx.Count < 4 + length)
                {
                    return;
                }
                var opcode = (ushort)(rx[1] | (rx[2] << 8));
                var parameters = rx.Skip(4).Take(length).ToArray();
                rx.RemoveRange(0, 4 + length);
                Handle(opcode, parameters);
            }
        }

        private void Handle(ushort opcode, byte[] parameters)
        {
            CommandCount++;
            if(seen.Count < 4096)
            {
                seen.Add(opcode);
            }
            this.Log(LogLevel.Debug, "HCI command 0x{0:X4} ({1} bytes)", opcode, parameters.Length);

            var ret = new List<byte> { 0x00 };          // status: success
            switch(opcode)
            {
            case 0x1001:                                // Read_Local_Version_Information
                ret.AddRange(new byte[] { 0x09, 0x00, 0x00, 0x09, 0x31, 0x01, 0x00, 0x22 });
                break;
            case 0x1002:                                // Read_Local_Supported_Commands
                ret.AddRange(Enumerable.Repeat((byte)0xFF, 64));
                break;
            case 0x1003:                                // Read_Local_Supported_Features
            case 0x2003:                                // LE_Read_Local_Supported_Features
                ret.AddRange(new byte[] { 0xFF, 0xFE, 0x8F, 0xFE, 0xDB, 0xFF, 0x5B, 0x87 });
                break;
            case 0x1004:                                // Read_Local_Extended_Features
                ret.AddRange(new byte[] { parameters.Length > 0 ? parameters[0] : (byte)0, 0x02 });
                ret.AddRange(new byte[8]);
                break;
            case 0x1005:                                // Read_Buffer_Size
                ret.AddRange(new byte[] { 0xFD, 0x03, 0x40, 0x08, 0x00, 0x00, 0x00 });
                break;
            case 0x1009:                                // Read_BD_ADDR
                ret.AddRange(new byte[] { 0x32, 0x53, 0x54, 0x47, 0x1A, 0x88 });
                break;
            case 0x0C14:                                // Read_Local_Name
                var name = new byte[248];
                var text = System.Text.Encoding.ASCII.GetBytes("CYW43012 (emulated)");
                Array.Copy(text, name, text.Length);
                ret.AddRange(name);
                break;
            case 0x2002:                                // LE_Read_Buffer_Size
                ret.AddRange(new byte[] { 0xFB, 0x00, 0x08 });
                break;
            case 0x200F:                                // LE_Read_Filter_Accept_List_Size
                ret.Add(0x08);
                break;
            case 0x201C:                                // LE_Read_Supported_States
                ret.AddRange(Enumerable.Repeat((byte)0xFF, 8));
                break;
            case 0x2018:                                // LE_Rand
                ret.AddRange(new byte[] { 0x5A, 0x3C, 0x11, 0x99, 0x42, 0x07, 0xE1, 0x6B });
                break;
            }

            var evt = new List<byte> { 0x04, 0x0E, (byte)(3 + ret.Count), 0x01, (byte)opcode, (byte)(opcode >> 8) };
            evt.AddRange(ret);
            var handler = CharReceived;
            if(handler != null)
            {
                foreach(var b in evt)
                {
                    handler(b);
                }
            }
        }

        private readonly List<byte> rx = new List<byte>();
        private readonly List<ushort> seen = new List<ushort>();
    }
}
