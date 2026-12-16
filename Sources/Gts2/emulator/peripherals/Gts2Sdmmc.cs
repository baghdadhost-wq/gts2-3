//
// Gts2Sdmmc - STM32L4R/L4S SDMMC (v2 IP, with IDMA) + attached eMMC device.
//
// Implements what STM32 HAL_MMC / BSP_MMC and FatFs need:
//   * CPSM: CMD0/1/2/3/6/7/8/9/10/12/13/16/17/18/23/24/25/35/36/38 with
//     R1, R1b, R2 and R3 responses (eMMC 5.1 card in TRAN state).
//   * DPSM: block reads/writes through the FIFO (polling) or IDMA (DMA mode).
//   * EXT_CSD (512 bytes) with SEC_COUNT, CSD/CID registers.
//   * Interrupt line = (STA & MASK) != 0.
//   * Storage: sparse in memory, optionally backed by a raw image file
//     (read-only base; writes stay in memory unless SaveImage is called).
//
// Licensed under the MIT License.
//
using System;
using System.Collections.Generic;
using System.IO;
using Antmicro.Renode.Core;
using Antmicro.Renode.Logging;
using Antmicro.Renode.Peripherals.Bus;

namespace Antmicro.Renode.Peripherals.SD
{
    public class Gts2Sdmmc : IDoubleWordPeripheral, IKnownSize
    {
        public Gts2Sdmmc(IMachine machine, long capacityMegabytes = 3728)
        {
            this.machine = machine;
            IRQ = new GPIO();
            sectorCount = capacityMegabytes * 1024L * 1024L / BlockSize;
            Reset();
        }

        public long Size { get { return 0x400; } }
        public GPIO IRQ { get; private set; }

        public void Reset()
        {
            power = clkcr = arg = cmd = respcmd = dtimer = dlen = dctrl = mask = idmactrl = idmabase0 = idmabase1 = idmabsize = 0;
            sta = 0;
            resp = new uint[4];
            rxFifo.Clear();
            txBuffer.Clear();
            rca = 0;
            pendingWrite = null;
            UpdateIrq();
        }

        // ------------------------------------------------------------------ monitor API
        public void LoadImage(string path)
        {
            imagePath = path;
            this.Log(LogLevel.Info, "eMMC backed by image {0} ({1} bytes)", path, new FileInfo(path).Length);
        }

        public void SaveImage(string path)
        {
            // Sparse output: the base image (if any) is copied, then every
            // sector written during emulation is patched in place.
            if(imagePath != null && Path.GetFullPath(imagePath) != Path.GetFullPath(path))
            {
                File.Copy(imagePath, path, true);
            }
            using(var outFile = new FileStream(path, FileMode.OpenOrCreate, FileAccess.Write))
            {
                if(outFile.Length < sectorCount * BlockSize)
                {
                    outFile.SetLength(sectorCount * BlockSize);
                }
                foreach(var entry in sectors)
                {
                    outFile.Seek(entry.Key * BlockSize, SeekOrigin.Begin);
                    outFile.Write(entry.Value, 0, BlockSize);
                }
            }
            this.Log(LogLevel.Info, "eMMC image saved to {0} ({1} written sectors)", path, sectors.Count);
        }

        public long WrittenSectorCount { get { return sectors.Count; } }

        public int CommandCount { get; private set; }
        public int SectorsRead { get; private set; }
        public int SectorsWritten { get; private set; }

        // ------------------------------------------------------------------ registers
        public uint ReadDoubleWord(long offset)
        {
            if(offset >= FifoStart && offset < FifoEnd)
            {
                return PopFifo();
            }
            switch(offset)
            {
            case 0x00: return power;
            case 0x04: return clkcr;
            case 0x08: return arg;
            case 0x0C: return cmd;
            case 0x10: return respcmd;
            case 0x14: return resp[0];
            case 0x18: return resp[1];
            case 0x1C: return resp[2];
            case 0x20: return resp[3];
            case 0x24: return dtimer;
            case 0x28: return dlen;
            case 0x2C: return dctrl;
            case 0x30: return (uint)(rxFifo.Count * 4);
            case 0x34: return Status();
            case 0x3C: return mask;
            case 0x50: return idmactrl;
            case 0x54: return idmabsize;
            case 0x58: return idmabase0;
            case 0x5C: return idmabase1;
            case 0x3F4: return 0x00000000;           // IPIDR / version
            default:
                return 0;
            }
        }

        public void WriteDoubleWord(long offset, uint value)
        {
            if(offset >= FifoStart && offset < FifoEnd)
            {
                PushFifo(value);
                return;
            }
            switch(offset)
            {
            case 0x00: power = value; break;
            case 0x04: clkcr = value; break;
            case 0x08: arg = value; break;
            case 0x0C:
                cmd = value;
                if((value & CmdCpsmEn) != 0)
                {
                    ExecuteCommand(value);
                }
                break;
            case 0x24: dtimer = value; break;
            case 0x28: dlen = value & 0x01FFFFFF; break;
            case 0x2C:
                dctrl = value;
                break;
            case 0x38: sta &= ~value; UpdateIrq(); break;   // ICR
            case 0x3C: mask = value; UpdateIrq(); break;
            case 0x50: idmactrl = value; break;
            case 0x54: idmabsize = value; break;
            case 0x58: idmabase0 = value; break;
            case 0x5C: idmabase1 = value; break;
            default:
                break;
            }
        }

        // ------------------------------------------------------------------ command path
        private void ExecuteCommand(uint value)
        {
            var index = (int)(value & 0x3F);
            var waitResp = (value >> 8) & 0x3;
            var transfer = (value & CmdTrans) != 0;
            CommandCount++;
            respcmd = (uint)index;
            resp[0] = resp[1] = resp[2] = resp[3] = 0;

            uint status = CardStatusTran;
            switch(index)
            {
            case 0:                     // GO_IDLE_STATE
                rca = 0;
                break;
            case 1:                     // SEND_OP_COND (R3)
                resp[0] = 0xC0FF8080;   // ready, sector mode, 2.7-3.6 V
                break;
            case 2:                     // ALL_SEND_CID (R2)
                SetLong(Cid());
                break;
            case 3:                     // SET_RELATIVE_ADDR
                rca = arg >> 16;
                resp[0] = 0x00000500;   // state IDENT -> STBY, READY_FOR_DATA
                break;
            case 9:                     // SEND_CSD (R2)
                SetLong(Csd());
                break;
            case 10:                    // SEND_CID (R2)
                SetLong(Cid());
                break;
            case 8:                     // SEND_EXT_CSD (R1 + 512 data)
                resp[0] = status;
                StartRead(ExtCsd(), 1);
                break;
            case 13:                    // SEND_STATUS
                resp[0] = status;
                break;
            case 17:                    // READ_SINGLE_BLOCK
            case 18:                    // READ_MULTIPLE_BLOCK
                resp[0] = status;
                if(transfer || index == 17 || index == 18)
                {
                    var blocks = Math.Max(1, (int)(dlen / BlockSize));
                    var data = new byte[blocks * BlockSize];
                    for(var b = 0; b < blocks; b++)
                    {
                        ReadSector(arg + (long)b, data, b * BlockSize);
                    }
                    SectorsRead += blocks;
                    StartRead(data, blocks);
                }
                break;
            case 24:                    // WRITE_BLOCK
            case 25:                    // WRITE_MULTIPLE_BLOCK
                resp[0] = status;
                StartWrite(arg, Math.Max(1, (int)(dlen / BlockSize)));
                break;
            default:                    // 6, 7, 12, 16, 23, 35, 36, 38 ...: R1/R1b OK
                resp[0] = status;
                break;
            }

            sta &= ~(StaCmdRend | StaCmdSent | StaCtimeout | StaCcrcFail);
            sta |= waitResp == 0 ? StaCmdSent : StaCmdRend;
            sta |= StaBusyD0End;        // R1b busy already released
            this.Log(LogLevel.Debug, "CMD{0} arg=0x{1:X8} -> resp 0x{2:X8}", index, arg, resp[0]);
            UpdateIrq();
        }

        private void StartRead(byte[] data, int blocks)
        {
            if((idmactrl & 0x1) != 0)
            {
                machine.SystemBus.WriteBytes(data, idmabase0);
                rxFifo.Clear();
                FinishData();
                return;
            }
            rxFifo.Clear();
            for(var i = 0; i + 3 < data.Length; i += 4)
            {
                rxFifo.Enqueue(BitConverter.ToUInt32(data, i));
            }
            sta |= StaDpsmAct;
            UpdateIrq();
        }

        private void StartWrite(long firstSector, int blocks)
        {
            if((idmactrl & 0x1) != 0)
            {
                var data = machine.SystemBus.ReadBytes(idmabase0, blocks * BlockSize);
                for(var b = 0; b < blocks; b++)
                {
                    WriteSector(firstSector + b, data, b * BlockSize);
                }
                SectorsWritten += blocks;
                FinishData();
                return;
            }
            pendingWrite = new PendingWrite { Sector = firstSector, Blocks = blocks };
            txBuffer.Clear();
            sta |= StaDpsmAct;
            UpdateIrq();
        }

        private uint PopFifo()
        {
            if(rxFifo.Count == 0)
            {
                return 0;
            }
            var v = rxFifo.Dequeue();
            if(rxFifo.Count == 0)
            {
                FinishData();
            }
            return v;
        }

        private void PushFifo(uint value)
        {
            if(pendingWrite == null)
            {
                return;
            }
            txBuffer.AddRange(BitConverter.GetBytes(value));
            if(txBuffer.Count >= pendingWrite.Blocks * BlockSize)
            {
                var data = txBuffer.ToArray();
                for(var b = 0; b < pendingWrite.Blocks; b++)
                {
                    WriteSector(pendingWrite.Sector + b, data, b * BlockSize);
                }
                SectorsWritten += pendingWrite.Blocks;
                pendingWrite = null;
                txBuffer.Clear();
                FinishData();
            }
        }

        private void FinishData()
        {
            sta &= ~StaDpsmAct;
            sta |= StaDataEnd | StaDbckEnd;
            UpdateIrq();
        }

        private uint Status()
        {
            var s = sta & ~(StaRxFifoHf | StaRxFifoE | StaRxFifoF | StaTxFifoHe | StaTxFifoE | StaTxFifoF);
            if(rxFifo.Count >= 8)
            {
                s |= StaRxFifoHf;
            }
            if(rxFifo.Count >= 16)
            {
                s |= StaRxFifoF;
            }
            if(rxFifo.Count == 0)
            {
                s |= StaRxFifoE;
            }
            if(pendingWrite != null)
            {
                s |= StaTxFifoHe | StaTxFifoE;
            }
            return s;
        }

        private void UpdateIrq()
        {
            IRQ.Set((Status() & mask) != 0);
        }

        // ------------------------------------------------------------------ storage
        private void ReadSector(long sector, byte[] destination, int offset)
        {
            byte[] stored;
            if(sectors.TryGetValue(sector, out stored))
            {
                Array.Copy(stored, 0, destination, offset, BlockSize);
                return;
            }
            Array.Clear(destination, offset, BlockSize);
            if(imagePath != null)
            {
                using(var f = new FileStream(imagePath, FileMode.Open, FileAccess.Read, FileShare.ReadWrite))
                {
                    var pos = sector * BlockSize;
                    if(pos + BlockSize <= f.Length)
                    {
                        f.Seek(pos, SeekOrigin.Begin);
                        f.Read(destination, offset, BlockSize);
                    }
                }
            }
        }

        private void WriteSector(long sector, byte[] source, int offset)
        {
            var copy = new byte[BlockSize];
            Array.Copy(source, offset, copy, 0, BlockSize);
            sectors[sector] = copy;
        }

        // ------------------------------------------------------------------ card registers
        private void SetLong(byte[] reg128)
        {
            // reg128 is big-endian [127:0]; RESP1 = [127:96]
            for(var w = 0; w < 4; w++)
            {
                resp[w] = (uint)(reg128[w * 4] << 24 | reg128[w * 4 + 1] << 16 | reg128[w * 4 + 2] << 8 | reg128[w * 4 + 3]);
            }
        }

        private static void SetBits(byte[] reg128, int high, int low, uint value)
        {
            for(var bit = low; bit <= high; bit++)
            {
                var v = (value >> (bit - low)) & 1;
                var byteIndex = 15 - bit / 8;
                var bitIndex = bit % 8;
                if(v != 0)
                {
                    reg128[byteIndex] |= (byte)(1 << bitIndex);
                }
                else
                {
                    reg128[byteIndex] &= (byte)~(1 << bitIndex);
                }
            }
        }

        private static byte[] Csd()
        {
            var r = new byte[16];
            SetBits(r, 127, 126, 3);        // CSD_STRUCTURE: version in EXT_CSD
            SetBits(r, 125, 122, 4);        // SPEC_VERS 4.x+
            SetBits(r, 119, 112, 0x27);     // TAAC
            SetBits(r, 111, 104, 0x01);     // NSAC
            SetBits(r, 103, 96, 0x32);      // TRAN_SPEED 26 MHz
            SetBits(r, 95, 84, 0x8F5);      // CCC
            SetBits(r, 83, 80, 9);          // READ_BL_LEN 512
            SetBits(r, 73, 62, 0xFFF);      // C_SIZE: > 2 GB, use SEC_COUNT
            SetBits(r, 61, 50, 0xFFF);      // VDD currents
            SetBits(r, 49, 47, 7);          // C_SIZE_MULT
            SetBits(r, 46, 42, 0x1F);       // ERASE_GRP_SIZE
            SetBits(r, 41, 37, 0x1F);       // ERASE_GRP_MULT
            SetBits(r, 36, 32, 0x0F);       // WP_GRP_SIZE
            SetBits(r, 31, 31, 1);          // WP_GRP_ENABLE
            SetBits(r, 28, 26, 2);          // R2W_FACTOR
            SetBits(r, 25, 22, 9);          // WRITE_BL_LEN 512
            SetBits(r, 0, 0, 1);
            return r;
        }

        private static byte[] Cid()
        {
            var r = new byte[16];
            SetBits(r, 127, 120, 0x15);     // MID (example manufacturer)
            SetBits(r, 113, 112, 1);        // CBX: BGA
            SetBits(r, 111, 104, 0x01);     // OID
            var name = new byte[] { (byte)'G', (byte)'T', (byte)'S', (byte)'2', (byte)'E', (byte)'M' };
            for(var i = 0; i < 6; i++)
            {
                SetBits(r, 103 - i * 8, 96 - i * 8, name[i]);
            }
            SetBits(r, 55, 48, 0x10);       // PRV
            SetBits(r, 47, 16, 0x47545332); // PSN
            SetBits(r, 15, 8, 0xC6);        // MDT
            SetBits(r, 0, 0, 1);
            return r;
        }

        private byte[] ExtCsd()
        {
            var e = new byte[512];
            e[192] = 8;                     // EXT_CSD_REV: eMMC 5.1
            e[194] = 2;                     // CSD_STRUCTURE
            e[196] = 0x57;                  // DEVICE_TYPE
            e[183] = 0;                     // BUS_WIDTH (host switches it)
            e[185] = 1;                     // HS_TIMING
            e[226] = 0x20;                  // BOOT_SIZE_MULT (4 MB)
            e[224] = 0x10;                  // HC_ERASE_GRP_SIZE
            e[221] = 0x10;                  // HC_WP_GRP_SIZE
            e[504] = 0x01;                  // S_CMD_SET
            var sc = (uint)sectorCount;
            e[212] = (byte)sc;
            e[213] = (byte)(sc >> 8);
            e[214] = (byte)(sc >> 16);
            e[215] = (byte)(sc >> 24);
            return e;
        }

        // ------------------------------------------------------------------ state
        private class PendingWrite
        {
            public long Sector;
            public int Blocks;
        }

        private readonly IMachine machine;
        private readonly long sectorCount;
        private readonly Dictionary<long, byte[]> sectors = new Dictionary<long, byte[]>();
        private readonly Queue<uint> rxFifo = new Queue<uint>();
        private readonly List<byte> txBuffer = new List<byte>();
        private PendingWrite pendingWrite;
        private string imagePath;
        private uint[] resp;
        private uint power, clkcr, arg, cmd, respcmd, dtimer, dlen, dctrl, sta, mask;
        private uint idmactrl, idmabase0, idmabase1, idmabsize, rca;

        private const int BlockSize = 512;
        private const long FifoStart = 0x80;
        private const long FifoEnd = 0x100;
        private const uint CmdTrans = 1u << 6;
        private const uint CmdCpsmEn = 1u << 12;
        private const uint CardStatusTran = 0x00000900;   // CURRENT_STATE=TRAN, READY_FOR_DATA

        private const uint StaCcrcFail = 1u << 0;
        private const uint StaCtimeout = 1u << 2;
        private const uint StaCmdRend = 1u << 6;
        private const uint StaCmdSent = 1u << 7;
        private const uint StaDataEnd = 1u << 8;
        private const uint StaDbckEnd = 1u << 10;
        private const uint StaDpsmAct = 1u << 12;
        private const uint StaTxFifoHe = 1u << 14;
        private const uint StaRxFifoHf = 1u << 15;
        private const uint StaTxFifoF = 1u << 16;
        private const uint StaRxFifoF = 1u << 17;
        private const uint StaTxFifoE = 1u << 18;
        private const uint StaRxFifoE = 1u << 19;
        private const uint StaBusyD0End = 1u << 21;
    }
}
