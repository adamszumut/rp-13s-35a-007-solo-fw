# Flashing the RP-13S-35A-007 V1.1 BMS (English)

Hungarian original: [FLASHELES.md](FLASHELES.md). Full firmware documentation: [DOCUMENTATION.md](DOCUMENTATION.md).

> ⚠️ **Read this completely before you start.**
> - The first flash **permanently and irreversibly erases the factory firmware** (the MCU is
>   read-protected, the factory firmware cannot be backed up). Afterwards the battery works only with
>   this firmware; factory features (e.g. the scooter's CAN handshake) are gone.
> - The board carries **> 48 V DC** and high currents. A short circuit can cause a fire. Use insulated
>   tools and proper (soldered or crimped) connections; no clips or loose contacts.
> - The steps below were verified on a removed test board and are used on the author's own pack.
>   At your own risk.

## 1. What you need
| Item | Notes |
|---|---|
| ST-Link V2 (genuine or clone) | SWD |
| STM32CubeProgrammer (CLI: `STM32_Programmer_CLI`) | standalone or as part of STM32CubeCLT |
| The firmware | `bms_custom.hex` from the GitHub Releases page, or build it yourself (`make`, STM32CubeCLT / arm-none-eabi-gcc) |
| **3.3 V** USB–UART adapter (optional) | for the console (§5) |

## 2. Board connectors

### 2.1 J2 — SWD (5 holes next to the MCU)
![J2 and J1 on the board](docs/img/j2_j1_swd_i2c.jpg)

Pin 1 is the square pad (bottom in the photo). Check: with the pack awake, J2/1–J2/2 ≈ 3.3 V.

| J2 | Signal | MCU pin (LQFP48) | ST-Link |
|---|---|---|---|
| 1 | VBAT (I/O reference) | 1 | VTref / 3.3 V — see below |
| 2 | GND | — | GND |
| 3 | NRST | 7 | NRST (RST) |
| 4 | SWCLK | 37 (PA14) | SWCLK |
| 5 | SWDIO | 34 (PA13) | SWDIO |

- **Board installed in the pack:** the MCU is powered with 3.3 V from the bq76940 REGOUT. Do **not**
  connect the ST-Link's 3.3 V output to J2/1 (two supplies would fight). With a genuine ST-Link, J2/1
  may go to the VTref input; with a clone ST-Link V2 (no VTref) leave J2/1 unconnected.
- **Removed board without cells (bench):** the ST-Link 3.3 V on J2/1 powers the MCU (the bq does not
  run then — good for flashing/testing only).
- **With a live pack, connect only one USB device to the PC at a time** (ST-Link OR UART adapter),
  otherwise a ground loop may form.

### 2.2 J1 — I²C (3 pins, diagnostics only)
J1/1 = SDA, J1/2 = SCL, J1/3 = GND (bus of the bq76940 and the accelerometer). Not needed for flashing.

### 2.3 Communication connector (next to P+, silkscreen order from top to bottom)
| Silkscreen | Function | Used by bms_custom? |
|---|---|---|
| GPS_VCC / GPS_GND | supply of the external module | no |
| CAN_L ×2 / CAN_H ×2 | CAN bus (factory scooter communication) | no |
| RX / TX | serial line of the external module | no (the console is NOT here, see §5) |
| GPS_EN | external module enable | no |
| **Load_DEC** | load detection ("sense"), active low | **yes: wake-up** (PC15) |
| Chg_Com | charger communication | no |

> The pinout comes from the PCB silkscreen; verify with a meter before connecting anything.

### 2.4 Power and cell connections
| Label | Function |
|---|---|
| B− | pack negative (heavy) |
| B0 … B13 | cell taps (13S; bq channels VC9 and VC14 are shorted) |
| B+ | pack positive |
| P− | discharge output (motor) |
| C− | separate charge port |

**Connection order** (when replacing the board): 1. B−, 2. cell taps **from the bottom up**
(B0 → B13), 3. B+. Connect the charger only after that.

## 2.5 Web flasher (in the browser)
**https://adamszumut.github.io/rp-13s-35a-007-custom-fw/** — desktop Chrome or Edge, ST-Link V2
(genuine or clone), WebUSB. The source is in the repository's `docs/` folder (`index.html`,
`flasher.js`; the ST-Link USB layer comes from the webstlink project, MIT license:
`docs/lib/LICENSE-webstlink.txt`).

What it does:
1. Connects **under reset** (NRST plus a software reset, because the RST pin of many clones does not
   reach NRST), halts the core at the reset vector and sets `DBG_STOP` so a sleeping firmware does not
   drop the link.
2. Identifies the MCU from the CPUID: Cortex-M0 → STM32F07x (0x448), Cortex-M4 → STM32L43x (0x435),
   and checks the DEV_ID. Stops on any other chip.
3. If read-protected (RDP 1): a separate step, only after typing `TORLES` / `ERASE` — on the F0 the
   option bytes are erased and rewritten with RDP=0xAA (USER/DATA/WRP kept), on the L4 the RDP byte
   of `OPTR` is changed; then an option byte reload, which mass-erases the flash.
4. Flashing: erases only the 2 KB pages covered by the firmware (the internal config pages above
   0x0801F000 are kept), writes with a small SRAM routine (F0: half-words, L4: double-words), verifies
   by reading back, then resets.

| Path | Status |
|---|---|
| Update, STM32L43x | **verified** on the pack's board (2026-12-23) |
| Update, STM32F07x | implemented, not yet tested on a board (the command-line way is proven, 2026-12-25) |
| Factory FW erase, both MCUs | implemented, not yet tested on a board — for the first flash §3 is the proven way for now |

Troubleshooting:
- **The ST-Link does not appear in the picker:** on Windows a WinUSB driver is needed (ST's own driver
  is one; for clones use Zadig). No other program (CubeProgrammer) may use it at the same time.
- **`The MCU does not answer memory reads`:** the firmware is asleep or NRST is not connected. Touch
  the display and connect again within a few seconds.
- **`Unexpected DEV_ID` / `Unsupported core`:** unknown chip; the page does not write to it.

## 3. First flash (erases the factory firmware)
1. Connect the ST-Link to J2 (§2.1). The battery must be awake (e.g. touch the display).
2. Check the connection:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR
   ```
   Expected: `Device ID : 0x448` (`STM32F07x`) **or** `Device ID : 0x435` (`STM32L43xxx/STM32L44xxx`).
   > The MCU package is marked **STM32L431CCT6** in both cases, but the chip inside may differ from board to board.
   > Details: [STATUS.md](STATUS.md) §3.
3. **Remove the read protection — THIS ERASES THE FACTORY FIRMWARE, IRREVERSIBLY:**
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -ob RDP=0xAA
   ```
4. Write and verify:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -w bms_custom.hex -v -rst
   ```

## 4. Updating (bms_custom already installed)
Only step 4 is needed:
```
STM32_Programmer_CLI -c port=SWD mode=UR -w bms_custom.hex -v -rst
```
If you get `Unable to get core ID`, check the wiring and try again.

On the first start the firmware writes the new bq parameters to sector 0 of the external SPI flash
(if their version changed) and logs a `BOOT` event.

Flashing a new build interrupts any balancing in progress and restarts the long-balancing count.

## 5. Connecting the UART console (optional)
The USART1 pins (PA9/PA10) are **not routed to any connector** — solder thin wires directly to the
MCU pins:

| MCU pin (LQFP48) | Signal | USB–UART adapter |
|---|---|---|
| 30 (PA9) | TX | RX |
| 31 (PA10) | RX | TX |
| GND (e.g. J2/2) | GND | GND |

- **3.3 V adapter only!** 115200 baud, 8N1.
- The console switches on automatically when the adapter is connected (its idle HIGH level is
  detected after 2 s). Commands and output: [DOCUMENTATION.md](DOCUMENTATION.md) §8.

## 6. Checks after flashing
1. Console `p`: `cell_ov_mv=4250 cell_uv_mv=2900 chg_max_mv=4200 dsg_min_mv=3150 ocd_ma=35000
   scd_ma=70000`.
2. Console `s`: 13 plausible cell voltages (3.0–4.2 V), `E=0`.
3. A touch switches the display on with the state of charge.
4. With a small load (1–2 A) the status line shows `DISCHARGING` and a negative `I`.
5. Unplug the UART adapter (it never sleeps with one connected), wait a few minutes, plug it back and touch the display.
   The `sleep:` line of `p` must say `ok`, `slept` must have grown, and there must be no new `WDG ` in the log (`l`).

## 7. Values to adapt to your pack
The firmware is configured for a **13S3P Samsung INR21700-50E** pack (15 Ah, OCD 35 A). For other
cells or configurations change the defaults in `src/config.c` (`cap_mah`, `rsense_uohm`, …) and
`src/bqparam.c` (cell limits, OCD/SCD), then rebuild. Check the shunt value (`rsense_uohm`,
1522 µΩ) with a load of known current.
