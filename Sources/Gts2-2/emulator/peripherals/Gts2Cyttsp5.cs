//
// Gts2Cyttsp5 - Cypress/Parade CYTTSP5 (TrueTouch Gen5) touch controller,
// HID-over-I2C + PIP protocol, enough for a host driver to identify it.
//
//   * INT (active low) is an output GPIO: it goes low whenever a response
//     is pending and returns high once the host has read the whole report.
//   * Input 0 is the reset line (XRES): a rising edge produces the HID
//     "sentinel" report, like a real controller after reset.
//   * Registers (little-endian 16-bit address in the first two bytes):
//       0x0001 HID descriptor   0x0002 report descriptor
//       0x0003 input register   0x0004 output register (PIP commands)
//       0x0005 command register (HID RESET / SET_POWER)
//   * PIP commands answered: every command gets a response report
//     [len][0x1F][0][cmd][status 0 ...]; GET_SYSINFO (0x02) returns a
//     system-information block with configurable firmware version.
//   * Every transfer is logged at Debug level for protocol bring-up.
//
// Licensed under the MIT License.
//
using System;
using System.Collections.Generic;
using System.Linq;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.I2C;

namespace Antmicro.Renode.Peripherals.Sensors
{
    public class Gts2Cyttsp5 : II2CPeripheral, IGPIOReceiver
    {
        public Gts2Cyttsp5()
        {
            IRQ = new GPIO();
            FirmwareMajor = 1;
            FirmwareMinor = 10;
            ConfigVersion = 1;
            Reset();
        }

        public GPIO IRQ { get; private set; }

        public void Reset()
        {
            pending.Clear();
            readOffset = 0;
            lastReset = false;
            TransactionCount = 0;
            CommandCount = 0;
            Raise();
        }

        public int TransactionCount { get; private set; }
        public int CommandCount { get; private set; }
        public int FirmwareMajor { get; set; }
        public int FirmwareMinor { get; set; }
        public int ConfigVersion { get; set; }

        // Monitor helper: inject a sentinel/report as if the chip was reset.
        public void ResetChip()
        {
            pending.Clear();
            registerData = null;
            readOffset = 0;
            Queue(new byte[] { 0x00, 0x00 });
        }

        // ------------------------------------------------------------------ touch input
        // Screen coordinates (0..347, 0..441). The GTS 2 panel is mounted
        // rotated: the stock driver (0x080EADDC) maps screen_x = raw_y and
        // screen_y = 442 - raw_x, so the model applies the inverse.
        // Touch and Release come from the monitor thread. They are run in
        // the machine's synced state, like other external events, so the
        // report queue is never changed while the CPU is reading it over
        // I2C (an unsynchronised change hung a CI run).
        public void Touch(int x, int y)
        {
            OnMachine(() =>
            {
                var rawX = ScreenHeight - y;
                var rawY = x;
                var eventId = touching ? 2 : 1;                 // 1 = down, 2 = move
                touching = true;
                QueueTouchReport(1, eventId, rawX, rawY);
            });
        }

        public void Release()
        {
            // The stock driver treats "touch count == 0" as finger up.
            OnMachine(() =>
            {
                touching = false;
                QueueTouchReport(0, 0, 0, 0);                   // no touches
            });
        }

        private void OnMachine(Action action)
        {
            IMachine machine;
            if(EmulationManager.Instance.CurrentEmulation.TryGetMachineForPeripheral(this, out machine))
            {
                machine.LocalTimeSource.ExecuteInNearestSyncedState(_ => action());
            }
            else
            {
                action();
            }
        }

        public int TouchReports { get; private set; }

        private void QueueTouchReport(int touches, int eventId, int rawX, int rawY)
        {
            var length = 7 + 10 * touches;
            var r = new byte[length];
            r[0] = (byte)length;
            r[1] = 0;
            r[2] = 0x01;                                        // touch report ID
            r[3] = (byte)reportTime;
            r[4] = (byte)(reportTime >> 8);
            r[5] = (byte)(touches & 0x1F);
            r[6] = (byte)((reportCounter++ & 0x3) << 6);
            if(touches > 0)
            {
                r[7] = 0x00;                                    // finger
                r[8] = (byte)((eventId == 3 ? 0x00 : 0x80) | ((eventId & 3) << 5));
                r[9] = (byte)rawX;
                r[10] = (byte)(rawX >> 8);
                r[11] = (byte)rawY;
                r[12] = (byte)(rawY >> 8);
                r[13] = 0x40;                                   // pressure
                r[14] = 0x08;                                   // major axis
                r[15] = 0x08;                                   // minor axis
                r[16] = 0x00;
                lastRawX = rawX;
                lastRawY = rawY;
            }
            reportTime += 10;
            TouchReports++;
            Queue(r);
        }

        private const int ScreenHeight = 442;
        private bool touching;
        private int lastRawX, lastRawY, reportTime, reportCounter;

        public void OnGPIO(int number, bool value)
        {
            if(number == 0)
            {
                if(value && !lastReset)
                {
                    this.Log(LogLevel.Debug, "XRES released: sending sentinel");
                    ResetChip();
                }
                lastReset = value;
            }
        }

        public void Write(byte[] data)
        {
            TransactionCount++;
            this.Log(LogLevel.Debug, "W [{0}]", BitConverter.ToString(data));
            if(data.Length < 2)
            {
                return;
            }
            var reg = data[0] | (data[1] << 8);
            switch(reg)
            {
            case 0x0001:
                // HID descriptor: returned by the next read directly
                // (register semantics), INT is pulsed for drivers that wait.
                registerData = HidDescriptor();
                Pulse();
                break;
            case 0x0002:
                registerData = ReportDescriptor();
                Pulse();
                break;
            case 0x0003:
                // read of input register: nothing to prepare
                break;
            case 0x0004:
                HandleOutputReport(data.Skip(2).ToArray());
                break;
            case 0x0005:
                HandleHidCommand(data.Skip(2).ToArray());
                break;
            default:
                this.Log(LogLevel.Debug, "write to unknown register 0x{0:X4}", reg);
                break;
            }
        }

        public byte[] Read(int count = 1)
        {
            TransactionCount++;
            var result = new byte[count];
            if(registerData != null)
            {
                for(var i = 0; i < count; i++)
                {
                    var idx = readOffset + i;
                    result[i] = idx < registerData.Length ? registerData[idx] : (byte)0;
                }
                readOffset += count;
                if(readOffset >= registerData.Length)
                {
                    registerData = null;
                    readOffset = 0;
                    if(pending.Count == 0)
                    {
                        Raise();
                    }
                }
            }
            else if(pending.Count > 0)
            {
                var report = pending.Peek();
                for(var i = 0; i < count; i++)
                {
                    var idx = readOffset + i;
                    result[i] = idx < report.Length ? report[idx] : (byte)0;
                }
                readOffset += count;
                if(readOffset >= report.Length)
                {
                    pending.Dequeue();
                    readOffset = 0;
                    if(pending.Count == 0)
                    {
                        Raise();
                    }
                    else
                    {
                        Pulse();        // new falling edge for the next report
                    }
                }
            }
            this.Log(LogLevel.Debug, "R {0} -> [{1}]", count, BitConverter.ToString(result));
            return result;
        }

        public void FinishTransmission()
        {
            // A new read transaction starts from the beginning of the report
            // (HID input register semantics) unless the report was consumed.
            readOffset = 0;
        }

        // ------------------------------------------------------------------ protocol
        private void HandleHidCommand(byte[] p)
        {
            CommandCount++;
            if(p.Length >= 2)
            {
                var opcode = p[1] & 0x0F;
                if(opcode == 0x01)          // RESET
                {
                    ResetChip();
                }
                // SET_POWER (0x08) and others: no response report
            }
        }

        private void HandleOutputReport(byte[] p)
        {
            CommandCount++;
            // p: [len lo][len hi][report id 0x2F][rsvd][cmd][params...]
            if(p.Length < 5)
            {
                return;
            }
            var cmd = p[4] & 0x7F;
            var body = new List<byte> { 0x1F, 0x00, (byte)cmd };
            switch(cmd)
            {
            case 0x02:                      // GET_SYSINFO
                body.AddRange(SysInfo());
                break;
            case 0x00:                      // NULL / ping
            case 0x01:                      // START_BOOTLOADER
            case 0x03:                      // SUSPEND_SCANNING
            case 0x04:                      // RESUME_SCANNING
            default:
                body.Add(0x00);             // status OK
                break;
            }
            var len = body.Count + 2;
            var report = new List<byte> { (byte)len, (byte)(len >> 8) };
            report.AddRange(body);
            Respond(report.ToArray());
        }

        private byte[] SysInfo()
        {
            // Layout as parsed by the stock GTS 2 driver (bytes after the
            // command byte). Versions match the controller firmware bundled
            // in the stock image (fw 1.10, revctrl e5:ba:0e:00, config 1),
            // so the driver logs "no need upgrade" instead of reflashing.
            var d = new List<byte>
            {
                0x01, 0x07,                             // PIP version 1.7
                0x05, 0x26,                             // fw product id
                (byte)FirmwareMajor, (byte)FirmwareMinor,
                0xE5, 0xBA, 0x0E, 0x00,                 // revctrl (fwctrl)
                (byte)ConfigVersion, 0x00,              // config version
                0x01, 0x00,                             // bootloader version
                0x69, 0x24, 0x00, 0x00,                 // jtag id
                0x47, 0x54, 0x53, 0x32, 0x00, 0x00, 0x00, 0x00, // mfg id
                0x00, 0x00,                             // post code
                0x12, 0x0F,                             // electrodes x/y
                0x5C, 0x01, 0xBA, 0x01,                 // len x / len y (348, 442)
                0x5B, 0x01, 0xB9, 0x01,                 // res x / res y
                0xFF, 0x00,                             // max z
                0x00, 0x00, 0x00, 0x00,                 // origin, panel id
                0x00, 0x00                              // buttons
            };
            return d.ToArray();
        }

        private byte[] HidDescriptor()
        {
            ushort[] words =
            {
                0x0020,                 // wHIDDescLength
                0x00F7,                 // packet id 0xF7 = application mode, reserved
                0x0100,                 // bcdVersion
                (ushort)ReportDescriptor().Length,
                0x0002,                 // report descriptor register
                0x0003,                 // input register
                0x0100,                 // max input length
                0x0004,                 // output register
                0x0100,                 // max output length
                0x0005,                 // command register
                0x0006,                 // data register
                0x04B4,                 // vendor id (Cypress)
                0xC101,                 // product id
                0x0100,                 // version id
                0x0000, 0x0000          // reserved
            };
            var b = new List<byte>();
            foreach(var w in words)
            {
                b.Add((byte)w);
                b.Add((byte)(w >> 8));
            }
            return b.ToArray();
        }

        private static byte[] ReportDescriptor()
        {
            // Minimal vendor-defined descriptor; length prefixed like a report.
            var body = new byte[] { 0x06, 0xB4, 0x04, 0x09, 0x01, 0xA1, 0x01, 0x85, 0x01, 0xC0 };
            return body;
        }

        private void Respond(byte[] data)
        {
            Queue(data);
        }

        private void Queue(byte[] data)
        {
            pending.Enqueue(data);
            this.Log(LogLevel.Debug, "queue [{0}] -> INT low", BitConverter.ToString(data));
            Pulse();
        }

        // Produce a fresh falling edge on INT (EXTI is edge-triggered).
        private void Pulse()
        {
            IRQ.Set(true);
            IRQ.Set(false);             // active low
        }

        private void Raise()
        {
            IRQ.Set(true);
        }

        private readonly Queue<byte[]> pending = new Queue<byte[]>();
        private byte[] registerData;
        private int readOffset;
        private bool lastReset;
    }
}
