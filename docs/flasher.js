/* flasher.js — bms_custom web flasher (ST-Link/V2 via WebUSB)
 *
 * The RP-13S-35A-007 boards carry an MCU marked STM32L431CCT6. Depending on the
 * board it identifies over SWD either as STM32F07x (DEV_ID 0x448, Cortex-M0) or
 * as a genuine STM32L43x (DEV_ID 0x435, Cortex-M4). Both flash controllers are
 * supported here.
 *
 * Uses the low-level ST-Link USB code of webstlink (MIT, Devan Lai, ported from
 * pystlink by Pavel Revak) from ./lib. The MCU specific part below (connect
 * under reset, RDP level 1 -> 0, page erase, programming via a small SRAM stub,
 * verify) is written for this project.
 */

import { Connector, filters } from './lib/stlinkusb.js';
import Stlink from './lib/stlinkv2.js';

const sleep = ms => new Promise(r => setTimeout(r, ms));
const hex8 = v => '0x' + (v >>> 0).toString(16).padStart(8, '0');

// ---- Cortex-M debug ------------------------------------------------------
const CPUID = 0xe000ed00;
const DHCSR = 0xe000edf0, DEMCR = 0xe000edfc, AIRCR = 0xe000ed0c;
const DHCSR_KEY = 0xa05f0000;
const DHCSR_HALTED = 1 << 17, DHCSR_LOCKUP = 1 << 19;
const R = { R0: 0, R1: 1, R2: 2, R3: 3, R4: 4, R5: 5, R6: 6, SP: 13, LR: 14, PC: 15, PSR: 16, MSP: 17 };

const FLASH_START = 0x08000000;
const PAGE = 2048;
const SRAM = 0x20000000;
const STUB_ADDR = SRAM;            // stub code
const BUF_ADDR = SRAM + 256;       // data buffer (max 1024 B)
const BLOCK = 1024;
const CFG_PAGES_START = 0x0801f000; // bms_custom internal config pages: never touched
const KEY1 = 0x45670123, KEY2 = 0xcdef89ab;

// ---- STM32F0 (DEV_ID 0x448) ---------------------------------------------
// Half-word copy loop (from webstlink/pystlink): R0 src, R1 dst, R2 size,
// R4 &FLASH_SR, R5 BSY, R6 EOP; ends with BKPT.
const STUB_F0 = new Uint8Array([
    0x03, 0x88, 0x0b, 0x80, 0x23, 0x68, 0x2b, 0x42, 0xfc, 0xd1, 0x33, 0x42,
    0x04, 0xd0, 0x02, 0x30, 0x02, 0x31, 0x02, 0x3a, 0x00, 0x2a, 0xf3, 0xd1,
    0x00, 0xbe, 0x00, 0xbf,
]);

const F0 = {
    name: 'STM32F07x',
    devId: 0x448,
    idcode: 0x40015800,
    flashSizeReg: 0x1ffff7cc,
    unit: 2,
    KEYR: 0x40022004, OPTKEYR: 0x40022008, SR: 0x4002200c, CR: 0x40022010, AR: 0x40022014,
    OBR: 0x4002201c, WRPR: 0x40022020,
    CR_PG: 1 << 0, CR_PER: 1 << 1, CR_OPTPG: 1 << 4, CR_OPTER: 1 << 5, CR_STRT: 1 << 6,
    CR_LOCK: 1 << 7, CR_OPTWRE: 1 << 9, CR_OBL_LAUNCH: 1 << 13,
    SR_BSY: 1 << 0, SR_ERR: (1 << 2) | (1 << 4), SR_CLR: (1 << 2) | (1 << 4) | (1 << 5), SR_EOP: 1 << 5,
    stub: STUB_F0,
    async debugKeepAlive(st) {
        await st.set_debugreg32(0x40021018, (await st.get_debugreg32(0x40021018)) | (1 << 22)); // RCC_APB2ENR.DBGMCUEN
        await st.set_debugreg32(0x40015804, 0x6);                                            // DBG_STOP | DBG_STANDBY
    },
    async rdp(st) {
        const obr = await st.get_debugreg32(this.OBR);
        return (obr >>> 1) & 0x3; // 0 = level 0, 1 = level 1, 3 = level 2
    },
    async stubRegs(fl) {
        await fl.st.set_reg(R.R4, this.SR);
        await fl.st.set_reg(R.R5, this.SR_BSY);
        await fl.st.set_reg(R.R6, this.SR_EOP);
    },
    async erasePage(fl, addr) {
        await fl.st.set_debugreg32(this.CR, this.CR_PER);
        await fl.st.set_debugreg32(this.AR, addr);
        await fl.st.set_debugreg32(this.CR, this.CR_PER | this.CR_STRT);
        await fl.waitBusy(200, `Erase ${hex8(addr)}`);
        await fl.st.set_debugreg32(this.CR, 0);
    },
    async removeRdp(fl) {
        const st = fl.st;
        const obr = await st.get_debugreg32(this.OBR);
        const wrpr = await st.get_debugreg32(this.WRPR);
        const user = (obr >>> 8) & 0xff, data0 = (obr >>> 16) & 0xff, data1 = (obr >>> 24) & 0xff;
        fl.log(`Option bytes now: OBR=${hex8(obr)} WRPR=${hex8(wrpr)}`);
        await fl.unlockFlash();
        await st.set_debugreg32(this.OPTKEYR, KEY1);
        await st.set_debugreg32(this.OPTKEYR, KEY2);
        const cr = await st.get_debugreg32(this.CR);
        if (!(cr & this.CR_OPTWRE)) throw new Error('Could not unlock the option bytes');
        fl.log('Erasing option bytes…');
        await st.set_debugreg32(this.CR, this.CR_OPTWRE | this.CR_OPTER);
        await st.set_debugreg32(this.CR, this.CR_OPTWRE | this.CR_OPTER | this.CR_STRT);
        await fl.waitBusy(1000, 'Option byte erase');
        // RDP = 0xAA (level 0); keep USER, DATA0/1 and WRP (the complement bytes are written by hardware)
        const ob = new Uint8Array(16);
        const put = (i, v) => { ob[i] = v; ob[i + 1] = 0x00; };
        put(0, 0xaa); put(2, user); put(4, data0); put(6, data1);
        put(8, wrpr & 0xff); put(10, (wrpr >>> 8) & 0xff); put(12, (wrpr >>> 16) & 0xff); put(14, (wrpr >>> 24) & 0xff);
        fl.log(`Writing option bytes: RDP=0xAA USER=0x${user.toString(16)}`);
        await st.set_debugreg32(this.CR, this.CR_OPTWRE | this.CR_OPTPG);
        await fl.prepareStub();
        await fl.runStub(0x1ffff800, ob);
        await st.set_debugreg32(this.CR, this.CR_OPTWRE);
        fl.log('Reloading option bytes (the MCU resets and erases its flash)…');
        try { await st.set_debugreg32(this.CR, this.CR_OPTWRE | this.CR_OBL_LAUNCH); } catch (e) { /* reset */ }
    },
};

// ---- STM32L43x (DEV_ID 0x435) -------------------------------------------
// Double-word copy loop: R0 src, R1 dst, R2 size (multiple of 8),
// R4 &FLASH_SR, R5 BSY mask, R6 error mask; ends with BKPT. Thumb-1 only.
const STUB_L4 = new Uint8Array([
    0x03, 0x68,  // 00 loop: ldr  r3, [r0]
    0x0b, 0x60,  // 02       str  r3, [r1]
    0x43, 0x68,  // 04       ldr  r3, [r0, #4]
    0x4b, 0x60,  // 06       str  r3, [r1, #4]
    0x23, 0x68,  // 08 wait: ldr  r3, [r4]
    0x2b, 0x42,  // 0a       tst  r3, r5
    0xfc, 0xd1,  // 0c       bne  wait
    0x33, 0x42,  // 0e       tst  r3, r6
    0x03, 0xd1,  // 10       bne  exit
    0x08, 0x30,  // 12       adds r0, #8
    0x08, 0x31,  // 14       adds r1, #8
    0x08, 0x3a,  // 16       subs r2, #8
    0xf2, 0xd1,  // 18       bne  loop
    0x00, 0xbe,  // 1a exit: bkpt
    0x00, 0xbf, 0x00, 0xbf,
]);

const L4 = {
    name: 'STM32L43x',
    devId: 0x435,
    idcode: 0xe0042000,
    flashSizeReg: 0x1fff75e0,
    unit: 8,
    KEYR: 0x40022008, OPTKEYR: 0x4002200c, SR: 0x40022010, CR: 0x40022014, OPTR: 0x40022020,
    CR_PG: 1 << 0, CR_PER: 1 << 1, CR_STRT: 1 << 16, CR_OPTSTRT: 1 << 17, CR_OBL_LAUNCH: 1 << 27,
    CR_OPTLOCK: 1 << 30, CR_LOCK: 1 << 31,
    SR_BSY: 1 << 16, SR_ERR: 0x000003fa, SR_CLR: 0x0000c3fb,   // OPTVERR/RDERR may be set from reset: not counted as errors
    stub: STUB_L4,
    async debugKeepAlive(st) {
        await st.set_debugreg32(0xe0042004, 0x6);   // DBGMCU_CR: DBG_STOP | DBG_STANDBY
    },
    async rdp(st) {
        const rdp = (await st.get_debugreg32(this.OPTR)) & 0xff;
        return rdp === 0xaa ? 0 : (rdp === 0xcc ? 3 : 1);
    },
    async stubRegs(fl) {
        await fl.st.set_reg(R.R4, this.SR);
        await fl.st.set_reg(R.R5, this.SR_BSY);
        await fl.st.set_reg(R.R6, this.SR_ERR);
    },
    async erasePage(fl, addr) {
        const page = (addr - FLASH_START) / PAGE;
        await fl.st.set_debugreg32(this.SR, this.SR_CLR);
        await fl.st.set_debugreg32(this.CR, this.CR_PER | (page << 3));
        await fl.st.set_debugreg32(this.CR, this.CR_PER | (page << 3) | this.CR_STRT);
        await fl.waitBusy(200, `Erase ${hex8(addr)}`);
        await fl.st.set_debugreg32(this.CR, 0);
    },
    async removeRdp(fl) {
        const st = fl.st;
        const optr = await st.get_debugreg32(this.OPTR);
        fl.log(`Option bytes now: OPTR=${hex8(optr)}`);
        await fl.unlockFlash();
        await st.set_debugreg32(this.OPTKEYR, 0x08192a3b);
        await st.set_debugreg32(this.OPTKEYR, 0x4c5d6e7f);
        if ((await st.get_debugreg32(this.CR)) & this.CR_OPTLOCK) throw new Error('Could not unlock the option bytes');
        await st.set_debugreg32(this.SR, this.SR_CLR);
        const nopt = ((optr & 0xffffff00) | 0xaa) >>> 0;   // RDP = 0xAA, everything else kept
        fl.log(`Writing OPTR=${hex8(nopt)} (RDP level 0)`);
        await st.set_debugreg32(this.OPTR, nopt);
        await st.set_debugreg32(this.CR, this.CR_OPTSTRT);
        await fl.waitBusy(2000, 'Option byte write (mass erase)');
        fl.log('Reloading option bytes (the MCU resets)…');
        try { await st.set_debugreg32(this.CR, this.CR_OBL_LAUNCH); } catch (e) { /* reset */ }
    },
};

const FAMILIES = { 0xc20: F0, 0xc24: L4 };

// ---- Intel HEX -------------------------------------------------------------
export function parseIntelHex(text) {
    const mem = new Map();
    let base = 0, min = Infinity, max = -Infinity;
    const lines = text.split(/\r?\n/);
    for (let n = 0; n < lines.length; n++) {
        const l = lines[n].trim();
        if (!l) continue;
        if (l[0] !== ':') throw new Error(`HEX line ${n + 1}: missing ':'`);
        const b = [];
        for (let i = 1; i < l.length; i += 2) b.push(parseInt(l.substr(i, 2), 16));
        const len = b[0], addr = (b[1] << 8) | b[2], type = b[3];
        if (b.length !== len + 5) throw new Error(`HEX line ${n + 1}: bad length`);
        if ((b.reduce((s, v) => s + v, 0) & 0xff) !== 0) throw new Error(`HEX line ${n + 1}: bad checksum`);
        if (type === 0) {
            for (let i = 0; i < len; i++) {
                const a = base + addr + i;
                mem.set(a, b[4 + i]);
                if (a < min) min = a;
                if (a > max) max = a;
            }
        } else if (type === 1) {
            break;
        } else if (type === 2) {
            base = ((b[4] << 8) | b[5]) << 4;
        } else if (type === 4) {
            base = (((b[4] << 8) | b[5]) << 16) >>> 0;
        } // 3, 5: start address, ignored
    }
    if (!mem.size) throw new Error('HEX file contains no data');
    const start = min - (min % 8);
    const end = max + 1 + ((8 - ((max + 1) % 8)) % 8);
    const data = new Uint8Array(end - start).fill(0xff);
    for (const [a, v] of mem) data[a - start] = v;
    return { start, data };
}

// ---- Flasher -------------------------------------------------------------
export class Flasher {
    constructor(log, progress) {
        this.log = log;
        this.progress = progress || (() => {});
        this.dev = null;
        this.conn = null;
        this.st = null;
        this.fam = null;
    }

    static supported() {
        return !!navigator.usb;
    }

    async requestDevice() {
        this.dev = await navigator.usb.requestDevice({ filters });
    }

    async connect() {
        if (!this.dev) throw new Error('No ST-Link selected');
        const quiet = { debug() {}, info() {}, warning: m => this.log(m, 'warn'), verbose() {} };
        this.conn = new Connector(this.dev, null);
        await this.conn.connect();
        this.st = new Stlink(this.conn, quiet);
        await this.st.read_version();
        await this.st.leave_state();
        await this.st.read_target_voltage();
        this.log(`ST-Link ${this.st.ver_str}, target ${this.st.target_voltage ? this.st.target_voltage.toFixed(2) : '?'} V`);
        if (this.st.ver_jtag >= 22) await this.st.set_swd_freq(480000);
        try {
            await this.connectUnderReset();
        } catch (e) {
            this.log(`First attempt failed (${e.message || e}), retrying…`, 'warn');
            try { await this.st.leave_state(); } catch (e2) { /* ignore */ }
            await sleep(100);
            await this.connectUnderReset();
        }
    }

    async nrst(level) {
        // STLINK_DEBUG_APIV2_DRIVE_NRST: 0 = low, 1 = high, 2 = pulse
        await this.conn.xfer([0xf2, 0x3c, level], { rx_len: 2 });
    }

    // Enter SWD with NRST held low, set reset vector catch, release NRST, plus a
    // software reset (works even if a clone's RST pin does not reach NRST).
    async connectUnderReset() {
        let underReset = true;
        try { await this.nrst(0); } catch (e) { underReset = false; }
        await sleep(20);
        await this.st.enter_debug_swd();
        await this.st.read_coreid();
        if (!this.st.coreid) {
            if (underReset) await this.nrst(1).catch(() => {});
            throw new Error('No response on SWD. Check the wiring (GND, NRST, SWCLK, SWDIO) and wake the pack.');
        }
        await this.st.set_debugreg32(DHCSR, DHCSR_KEY | 0x3);   // debug enable + halt
        await this.st.set_debugreg32(DEMCR, 0x1);               // VC_CORERESET
        if (underReset) { await this.nrst(1); await sleep(20); }
        try { await this.st.set_debugreg32(AIRCR, 0x05fa0004); } catch (e) { /* ignore */ }
        await sleep(30);
        await this.waitHalted(500);
        await this.st.set_debugreg32(DEMCR, 0x0);

        const cpuid = await this.st.get_debugreg32(CPUID);
        const part = (cpuid >>> 4) & 0xfff;
        this.fam = FAMILIES[part] || null;
        if (!cpuid) {
            throw new Error('The MCU does not answer memory reads (probably asleep in STOP mode, or NRST not connected). Touch the display to wake the pack and click Connect again within a few seconds.');
        }
        if (!this.fam) throw new Error(`Unsupported core (CPUID ${hex8(cpuid)})`);
        await this.fam.debugKeepAlive(this.st);
    }

    async waitHalted(ms) {
        const end = Date.now() + ms;
        while (Date.now() < end) {
            const d = await this.st.get_debugreg32(DHCSR);
            if (d & DHCSR_HALTED) return d;
            await this.st.set_debugreg32(DHCSR, DHCSR_KEY | 0x3);
            await sleep(10);
        }
        throw new Error('Core did not halt');
    }

    async disconnect() {
        if (this.conn) {
            try { await this.conn.xfer([0xf2, 0x21]); } catch (e) { /* ignore */ }
            try { await this.st.clean_exit(); } catch (e) { /* ignore */ }
            try { await this.conn.disconnect(); } catch (e) { /* ignore */ }
        }
        this.conn = null;
        this.st = null;
    }

    async info() {
        const f = this.fam;
        const id = await this.st.get_debugreg32(f.idcode);
        const devId = id & 0xfff;
        const rdp = await f.rdp(this.st);
        let flashKb = null;
        if (rdp === 0) {
            const a = f.flashSizeReg;
            let v = await this.st.get_debugreg32(a & ~3);
            flashKb = (a & 2) ? (v >>> 16) : (v & 0xffff);
        }
        return { family: f.name, expected: f.devId, idcode: id, devId, rdp, flashKb };
    }

    // ---- flash controller helpers ----
    async unlockFlash() {
        const f = this.fam;
        let cr = await this.st.get_debugreg32(f.CR);
        if (cr & f.CR_LOCK) {
            await this.st.set_debugreg32(f.KEYR, KEY1);
            await this.st.set_debugreg32(f.KEYR, KEY2);
            cr = await this.st.get_debugreg32(f.CR);
        }
        if (cr & f.CR_LOCK) throw new Error('Could not unlock the flash controller');
        await this.st.set_debugreg32(f.SR, f.SR_CLR);
    }

    async lockFlash() {
        await this.st.set_debugreg32(this.fam.CR, this.fam.CR_LOCK);
    }

    async waitBusy(ms, what) {
        const f = this.fam;
        const end = Date.now() + ms;
        while (Date.now() < end) {
            const sr = await this.st.get_debugreg32(f.SR);
            if (!(sr & f.SR_BSY)) {
                await this.st.set_debugreg32(f.SR, f.SR_CLR);
                if (sr & f.SR_ERR) throw new Error(`${what}: flash error, FLASH_SR=${hex8(sr)}`);
                return sr;
            }
            await sleep(2);
        }
        throw new Error(`${what}: timeout`);
    }

    async prepareStub() {
        await this.st.set_mem32(STUB_ADDR, this.fam.stub);
        await this.fam.stubRegs(this);
    }

    // Program `bytes` at `dst` with the SRAM stub. CR must already have PG (or OPTPG on F0).
    async runStub(dst, bytes) {
        const f = this.fam;
        let buf = bytes;
        const pad = (8 - (bytes.length % 8)) % 8;
        if (pad) {
            buf = new Uint8Array(bytes.length + pad).fill(0xff);
            buf.set(bytes);
        }
        const len = f.unit === 8 ? buf.length : bytes.length;
        await this.st.set_mem32(BUF_ADDR, buf);
        await this.st.set_reg(R.R0, BUF_ADDR);
        await this.st.set_reg(R.R1, dst);
        await this.st.set_reg(R.R2, len);
        await this.st.set_reg(R.MSP, SRAM + 0x2000);
        await this.st.set_reg(R.PSR, 0x01000000);   // Thumb bit
        await this.st.set_reg(R.PC, STUB_ADDR);
        await this.st.set_debugreg32(DHCSR, DHCSR_KEY | 0x1); // run
        const end = Date.now() + 2000;
        let d;
        do {
            d = await this.st.get_debugreg32(DHCSR);
            if (d & DHCSR_LOCKUP) throw new Error('Flash stub crashed (lockup)');
            if (d & DHCSR_HALTED) break;
            await sleep(1);
        } while (Date.now() < end);
        if (!(d & DHCSR_HALTED)) {
            await this.st.set_debugreg32(DHCSR, DHCSR_KEY | 0x3);
            throw new Error('Flash stub timeout');
        }
        const sr = await this.st.get_debugreg32(f.SR);
        await this.st.set_debugreg32(f.SR, f.SR_CLR);
        if (sr & f.SR_ERR) throw new Error(`Programming error at ${hex8(dst)}, FLASH_SR=${hex8(sr)}`);
    }

    // ---- RDP level 1 -> level 0 (mass erases the whole flash!) ----
    async removeReadProtection() {
        await this.fam.removeRdp(this);
        await sleep(300);
        try { await this.st.leave_state(); } catch (e) { /* ignore */ }
        await this.connectUnderReset();
        const after = await this.info();
        if (after.rdp !== 0) throw new Error('Read protection still active. Power-cycle the board (or retry) and connect again.');
        this.log('Read protection removed, flash is empty.', 'ok');
        return after;
    }

    // ---- program an image ----
    async program(start, data) {
        const f = this.fam;
        if (start < FLASH_START || start + data.length > CFG_PAGES_START) {
            throw new Error(`Image ${hex8(start)}..${hex8(start + data.length)} is outside the application area`);
        }
        await this.unlockFlash();

        const firstPage = start - ((start - FLASH_START) % PAGE);
        const pages = [];
        for (let p = firstPage; p < start + data.length; p += PAGE) pages.push(p);
        for (let i = 0; i < pages.length; i++) {
            this.progress('erase', i / pages.length);
            await f.erasePage(this, pages[i]);
        }
        this.progress('erase', 1);
        this.log(`Erased ${pages.length} pages (${pages.length * 2} KB)`);

        await this.prepareStub();
        await this.st.set_debugreg32(f.CR, f.CR_PG);
        for (let off = 0; off < data.length; off += BLOCK) {
            this.progress('write', off / data.length);
            const blk = data.subarray(off, Math.min(off + BLOCK, data.length));
            if (blk.every(b => b === 0xff)) continue;
            await this.runStub(start + off, blk);
        }
        await this.st.set_debugreg32(f.CR, 0);
        this.progress('write', 1);
        this.log(`Written ${data.length} bytes`);

        for (let off = 0; off < data.length; off += BLOCK) {
            this.progress('verify', off / data.length);
            const len = Math.min(BLOCK, data.length - off);
            const rx = await this.st.get_mem32(start + off, len);
            const got = new Uint8Array(rx.buffer, rx.byteOffset, len);
            for (let i = 0; i < len; i++) {
                if (got[i] !== data[off + i]) {
                    throw new Error(`Verify failed at ${hex8(start + off + i)}: ${got[i].toString(16)} != ${data[off + i].toString(16)}`);
                }
            }
        }
        this.progress('verify', 1);
        await this.lockFlash();
        this.log('Verified OK', 'ok');
    }

    // Leave debug and start the new firmware.
    async resetRun() {
        await this.st.set_debugreg32(DEMCR, 0);
        await this.st.set_debugreg32(DHCSR, DHCSR_KEY);       // debug disable
        try { await this.st.set_debugreg32(AIRCR, 0x05fa0004); } catch (e) { /* ignore */ }
        await sleep(50);
    }
}
