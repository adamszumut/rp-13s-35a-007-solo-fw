# bms_custom — firmware documentation (English)

Standalone (no CAN), sleeping BMS firmware for the **RP-13S-35A-007 V1.1** 48 V battery management
board (built for the STM32F072CB + TI bq76940 analog front-end). Bare-metal C, no HAL. The package is marked
`STM32L431CCT6`; over SWD both an STM32F07x (0x448) and an STM32L43x (0x435) have been seen, and
the firmware runs on both — see [STATUS.md](STATUS.md) §3.

- Pack: **13S3P Samsung INR21700-50E** (5000 mAh per cell → **15 Ah**, 46.8 V nominal, 54.6 V at
  the cells' 4.20 V limit, where the firmware stops, see §4).
- Flashing the board and connector pinouts: [FLASHING.md](FLASHING.md).
- Hungarian originals: [DOKUMENTACIO.md](DOKUMENTACIO.md), [FLASHELES.md](FLASHELES.md); development
  status and changelog: [STATUS.md](STATUS.md); comparison with other open bq769x0 firmwares:
  [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md) (summary in §14).

> ⚠️ This firmware takes over protection of a live lithium battery. The bq76940 hardware protection
> (cell OV/UV, OCD, SCD) is the last line of defence; the firmware acts earlier and more finely.
> The flash and debug procedures were verified on a bench test board; the firmware has been running
> on the author's own pack since 2026-12-21. Use at your own risk.

---

## 1. Hardware summary

| Pin | Function | Notes |
|---|---|---|
| PB6 / PB7 | I²C1 SCL / SDA → bq76940 @0x08 | 100 kHz; writes with CRC-8 |
| PA15, PB3/4/5 | SPI1 CS, SCK/MISO/MOSI → W25Q16 (2 MiB) | log + bq parameter block |
| PA9 / PA10 | USART1 TX / RX | console, 115200 8N1 (§8) |
| PC14 | 5 V rail enable | display, backlight and RGB LED on the module |
| PB11 / PB12 / PB13 | TM1621 CS / WR / DATA | display (HT1621-compatible) |
| PB14 | touch output (active low) | wake-up source + module detection |
| PB15 | touch IC supply | always on |
| PF1 / PB0 / PB8 | RGB LED green / blue / red (active low) | powered from the 5 V rail |
| PC15 | Load_DEC (active low) | wake-up source |
| PB1 | charger on the port (OK2 optocoupler, active high) | wake-up source, rising edge only; plug and unplug measured |
| PB2 | enable for the P+ / charge-port dividers and 3 board NTCs | kept at 0, so they draw nothing |
| PB9 | CAN activity (OK1 optocoupler) | unused, analog mode |
| PF0 | secondary cell-protection lock line | input only, never drive it |
| PA8 | Q15 (charge-port back-feed protection FET) | switched depending on current (§4.4) |

- The **3.3 V rail comes from the bq76940 REGOUT** (powered by the cell stack): the MCU cannot switch
  off its own supply, so it uses STOP mode when sleeping (§6).
- The bq **ALERT pin is tied to GND**: no interrupt, the firmware polls.
- Display, backlight, RGB LED and touch sensor sit on a **plug-in module**.
- **Separate charge port** (C−) and discharge port (P−).
- **Temperature sensors:** bq TS2 (R173) and TS3 (R193) sit on the back of the board. The cells are below it, behind a layer of
  adhesive, so the sensors follow the cell temperature **with a delay** (not measured).

---

## 2. Operation in a nutshell

```
BOOT ─ load config + bq parameters ─ bq init (ADC, coulomb counter, NTCs, protection thresholds)
     ─ log "BOOT" (after a watchdog reset: "WDG " + E13) ─ start watchdog
AWAKE (1 s cycle):
     measure (cells, pack V, current, NTCs) → evaluate faults → charge/discharge state machine
     → SoC (coulomb + OCV) → FETs per direction → log events → console line
     250 ms: current integration + Q15 · 100 ms: display/LED · continuously: touch
     → 30 s idle (|I| < 150 mA, no charge/discharge/display/touch/UART adapter) → SLEEP
SLEEP (STOP mode):
     FETs stay ON (the bq protects in hardware), display/LED/5 V off
     RTC wake every 10 s: watchdog refresh, current integration, rest logic
       (OCV anchor, cell health, resting balancing), fault evaluation
     full wake-up: touch, Load_DEC, charger plugged in, or |I| ≥ 150 mA
```

---

## 3. Measurement

| Quantity | Source | Notes |
|---|---|---|
| Cell voltages (13) | bq VCx | VC9 and VC14 shorted (13S on the 15-channel IC) |
| Pack voltage | bq BAT | |
| Current | bq coulomb counter (250 ms window) | shunt 1522 µΩ (calibrated); ±10 mA → 0; + = charging |
| Temperature | bq TS1–TS3, external 10 k NTC (Beta 3435) | TS1 not populated → "no NTC"; hottest / coldest valid sensor is used |

16-bit registers are read HI–LO–HI (block reads are unreliable on this bq variant).
`bq_keepalive()` rewrites ADC_EN / TEMP_SEL / CC_EN every second if they were lost.

---

## 4. Protection and FET control

### 4.1 Layers

| Layer | Charge (upper) | Discharge (lower) |
|---|---|---|
| FW normal limit | `chg_max_mv` **4200 mV** → end of charge, "full" | `dsg_min_mv` **3150 mV** under load, 3 s → discharge off |
| FW fault | **4225 mV** (midway to the bq OV) → E2 | same → E1 |
| bq hardware (last line) | `cell_ov_mv` **4250 mV**, 1 s | `cell_uv_mv` **2900 mV**, 4 s |
| Current (bq hardware) | — | OCD `ocd_ma` **35 A / 320 ms**, SCD `scd_ma` **70 A / 100 µs** |
| Current (FW) | `chg_oc_ma` 8 A, 2 s → charging blocked for 30 s | — |
| Temperature (FW) | **0…45 °C** (coldest / hottest NTC) | **−20…60 °C** |
| Fast heating (FW) | any NTC rises ≥ 5 °C within 10 minutes → charging blocked **until acknowledged** (E18) | — |
| Cell measurement (FW) | < 1.0 V or > 4.5 V for 3 s → both directions blocked (E15) | same |

Temperature blocks release 5 °C inside the limit. Without any valid NTC there is no temperature block.

### 4.2 Per-direction blocking
- **Discharge blocked:** UV (bq or FW), OCD, SCD, > 60 °C, < −20 °C, bq communication / XREADY,
  cell-measurement fault, 3 % SoC cut-off.
- **Charge blocked:** OV (bq or FW), charge overcurrent, > 45 °C, **< 0 °C**, bq communication /
  XREADY, cell-measurement fault, fast heating (E18), "full".
- On UV charging stays allowed (otherwise an empty pack could not be charged); on OV discharging does.
- `fet_enable=0` → monitor-only mode: the firmware never touches the FETs.

### 4.3 Release
- A firmware discharge block (UV, 3 % SoC) releases **only when charging starts** (or when the lowest
  resting cell is ≥ 3500 mV, i.e. clearly not empty) → no on/off cycling after the load is removed.
- FW OV releases 100 mV below the threshold.
- The bq hardware fault bits (`SYS_STAT`) are cleared selectively: XREADY/OVRD after 3 s,
  **OCD/SCD after 60 s** (a persistent short must not hit the FETs every 10 s), UV/OV after 10 s and
  only once the firmware latch has released.

**Acknowledging:** **3 quick short touches** in the error menu (at most 0.8 s apart), or `q` on the console. `E 0` is shown for
1 s, then whatever is still active. Logged as `ACK `.

| Fault | When acknowledged |
|---|---|
| E18 fast heating | cleared, charging may restart |
| E6 charge overcurrent | cleared immediately |
| E3 overcurrent, E4 short circuit | retried 10 s after the fault (60 s on its own) |
| E10–E13 warnings | cleared; a new measurement may raise them again |
| "full" state | released if no cell has reached `chg_max_mv`; does not count as a new charge |
| E1, E2, E5, E7, E8, E14, E15 | **cannot be cleared** while the cause persists |

### 4.4 Q15 — charge-port back-feed protection
When off, Q15 conducts only in the charging direction through its body diode, so the pack voltage
does not appear on the charge connector. During charging the ~0.7 V diode drop produces heat, so the
firmware switches Q15 on:
- **ON:** charging allowed AND charge current ≥ 500 mA on two consecutive 250 ms samples;
- **OFF immediately:** < 200 mA, charging blocked, bq fault, before sleep.
- ⚠️ Never drive PA8 permanently high: the pack voltage then appears on the charge port (a spark
  incident happened during development).

---

## 5. Charging, discharging, SoC, balancing

### 5.1 Charge state machine (`chg.c`)
| Console state | Meaning | Exit |
|---|---|---|
| `IDLE` | not charging | charge current > 150 mA for 3 s → `CHARGING` |
| `CHARGING` | charging | current < `chg_end_ma` (250 mA) for 30 s, OR any cell ≥ 4200 mV |
| `TOPBAL` | end of charge, top not balanced → balancing | spread ≤ 15 mV, 2 h, or discharge starts |
| `FULL` | full, charging blocked | highest cell < 4200 − 250 = 3950 mV |

Discharge: discharge current > 150 mA for 2 s → `DISCHARGING`; below that for 5 s → end.

### 5.2 State of charge
- **Coulomb counting** with the bq current measurement: **every 250 ms** while awake (the bq delivers
  a new value every 250 ms), using the real elapsed time; 10 s steps while asleep. Clamped to
  0…capacity.
- **Voltage is the anchor:** at boot, after every 30 minutes at rest and on "full" the SoC is reset
  from the average cell voltage (OCV curve). Under load the SoC therefore does not sag with voltage.
- **Capacity learning:** between two rest anchors with ≥ 40 % OCV-SoC change,
  capacity = |ΔQ| / ΔSoC (accepted only within 50–150 % of the current value, ¼ weight). Initial
  value `cap_mah` = **15000** (3 × 5000 mAh). The learnt value is saved to sector 0 of the external SPI
  flash (0x000800, §10.1) and restored after a reset if it is within 50–150% of `cap_mah`.
- SoC is used by the display, the RGB LED, the 3 % cut-off and the log. Cell protection is independent
  of it.

*OCV (open-circuit voltage)* = the cell voltage after it has rested without current; only this
voltage maps reliably to state of charge.

### 5.3 Balancing (bq internal FETs, cells selected by the firmware)
- **End of charge (`TOPBAL`):** cell > 3900 mV and cell − lowest > 15 mV; duty-cycled 10 s on / 5 s
  off (against heating), 2 h at most.
- **While charging (`CBAL`), at low current only:** charge current below 1.5 A for 10 s (stops at once above 1.8 A); cell
  > 3800 mV and > 30 mV above the lowest; highest cell still ≥ 50 mV below the charge limit; a valid NTC reading below 40 °C.
- **At rest:** after 30 minutes at rest, if the spread > 30 mV and the highest cell > **3800 mV**
  (below that the OCV curve is flat and voltage differences reflect capacity, not state-of-charge
  differences); 50 s on / 10 s off, stops below 15 mV, max. 8 h per rest period.
  **Continues while the MCU sleeps.**
- **Long balancing (`LBAL`):** the same, but it runs until the cells are even, for days if needed (at most 14 days of on-time).
  Starts by itself after the **1st, 2nd, 5th and 10th completed charge** since flashing, afterwards only manually: `W` starts,
  `w` stops. Paused by discharging or above 40 °C. A new charge cancels the automatic one, not the manual one. Survives a
  reset; flashing a new build restarts the count.
- Physically adjacent cells are never balanced at the same time (bq rule).

### 5.4 Cell health (warnings only — FETs are not switched off)
| Code | What | Raised when | Cleared when |
|---|---|---|---|
| E10 | cell imbalance at rest | ≥ 100 mV at rest or at end of charge | rest measurement < 70 mV |
| E11 | self-discharging cell | between two rest points (≥ 6 h apart, ±5 % SoC) a non-balanced cell dropped ≥ 15 mV relative to the others, twice | good measurements count it down |
| E12 | high internal resistance cell | at discharge start (≥ 3 A, after 3 s) its voltage sag is ≥ 60 mV above the median AND ≥ 2× the median, 3 times in a row | good measurements count it down |
| E13 | a watchdog reset happened | at boot after a watchdog reset | at the next charge start |

---

## 6. Sleep, wake-up, watchdog
- **Goes to sleep** after 30 s with |I| < 150 mA and no charging, discharging, end-of-charge
  balancing, touch, active display or connected UART adapter. **It never sleeps with an adapter connected**, so the
  console and loggers stay usable.
- **Self-test:** before the first sleep after boot the RTC interrupt is checked while awake. If it does not arrive, `SLP!` is
  logged and the firmware stays awake. After a watchdog reset it does not sleep until the next boot either. See the `sleep:`
  line of the `p` command.
- **While asleep:** STOP mode; FETs on (the bq protects), Q15 off, display/LED/5 V off, touch IC
  powered. The RTC wakes the MCU every 10 s (see §2).
- **Wakes up on:** touch (PB14), Load_DEC (PC15), charger plugged in (PB1), or |I| ≥ 150 mA at an RTC wake.
- **Watchdog (IWDG):** ~26 s (21–35 s due to LSI tolerance). Refreshed by the main loop when awake and
  by every RTC wake while asleep. If the RTC fails to start, the firmware uses light sleep (WFI)
  instead of STOP, so there is no reset loop. A processor fault (HardFault) restarts the MCU at once.

---

## 7. User interface

### 7.1 Display (TM1621; "1" + two digits, 0…199, plus °C / E / % / V symbols)
- **Off by default.** A touch switches it on with the state-of-charge page; it turns off after 10 s
  without touch.
- **Short touch** (display on): state of charge (`%`) → pack voltage (`V`, whole volts) →
  temperature (`°C`, hottest NTC) → … No valid NTC: `0 °C E`.
- **Long touch (≥ 1.5 s): error-code menu** — `E` + number. A short touch steps to the next active
  code; a long touch or 10 s returns to the normal pages. No fault: `E 0`.
- Power-up follows the factory sequence: 5 V on → 5 ms → `LCD_OFF` + `SYS_DIS` → 90 ms → full init.

### 7.2 RGB LED
| Condition | LED |
|---|---|
| discharging, SoC > 75 % | green |
| discharging, SoC > 40 % | blue |
| discharging, SoC > 10 % | red |
| discharging, SoC ≤ 10 % | red blinking |
| end-of-charge balancing | blue flash 0.3 s on / 5 s off |
| **overcurrent (OCD) trip** | **red: 3 quick flashes (0.2 s on / 0.2 s off), then a 1 s pause** — overrides everything; the firmware stays awake while it lasts (~60 s) |
| otherwise | off |

### 7.3 Display-module detection
Once per second the firmware switches PB14 briefly to pull-down, then back to pull-up. If the pin
floats (0 with pull-down, 1 with pull-up) the module is absent (3 consecutive results); if the touch
IC drives it, the module is present (2 results). Without a module there is no display, LED or touch,
and the 5 V rail stays off. Logged as `MOD+` / `MOD-`.

---

## 8. UART console

### 8.1 Wiring
| BMS | USB–UART adapter (**3.3 V TTL only!**) |
|---|---|
| PA9 (TX), MCU pin 30 | RX |
| PA10 (RX), MCU pin 31 | TX |
| GND | GND |

PA9/PA10 are not routed to any connector — see [FLASHING.md](FLASHING.md) §5.

- 115200 baud, 8N1, CR LF line endings.
- **Automatic detection:** PA10 has an internal pull-down; the adapter's idle TX level (HIGH) enables
  the console after 2 s (banner + help), 3 s of LOW disables it. Without an adapter PA9 is in analog
  mode and the console draws no power.
- The console **cannot** change parameters, erase the log or switch the FETs.
- ⚠️ With a live pack, connect only one USB device to the PC at a time (ST-Link OR UART adapter),
  otherwise a ground loop may form.

### 8.2 Commands (single key, no Enter)
| Key | Function |
|---|---|
| `h` or `?` | help |
| `s` | full status: status line + 13 cell voltages + TS1–3 + fault flags + `SYS_STAT` + actual OCD/SCD |
| `p` | parameters: bq block (SPI flash) + internal config |
| `l` | dump the whole log (any key stops it) |
| `c` | toggle the 1 s status line |
| `B` | seconds of balancing per cell since boot, and completed charges since flashing |
| `W` / `w` | start / stop long balancing manually (§5.3) |
| `q` | acknowledge faults (§4.3) |

### 8.3 Status line (every second)
```
V=51142 I=0 SOC=78 SOCv=78 Q=11700/15000 Tmax=2664 E=0 DSG=1 CHG=1 chg=IDLE Q15=0 bal=0x00000000 MOD=1 rest=420
```
| Field | Meaning |
|---|---|
| `V` | pack voltage, mV |
| `I` | current, mA (+ charging, − discharging) |
| `SOC` | state of charge % (coulomb + OCV) |
| `SOCv` | voltage-only estimate % (for comparison) |
| `Q` | estimated charge in the pack / capacity, mAh |
| `Tmax` | hottest NTC, 0.01 °C (`--` = none valid) |
| `E` | most severe active error code (§9), 0 = none |
| `DSG` / `CHG` | bq discharge / charge FET enable |
| `chg` | charge state: `IDLE`, `CHARGING`, `TOPBAL`, `FULL` |
| `DISCHARGING` | shown while discharging |
| `Q15` | charge-port FET |
| `bal` | cells being balanced (bq VC bit mask) |
| `MOD` | display module present |
| `rest` | continuous rest time, s |
| `RBAL` | shown while resting balancing is active |
| `LBAL=AUTO` / `LBAL=MANUAL` | long balancing is in force |
| `CBAL` | balancing while charging is active |

### 8.4 Immediate event lines
Value events (`IMB=`, `RBL+`, `RBL-`, `LBL+`, `LBL-`, `TOP=`, `SAG=`, `DRF=`, `DTC=`, `CAP=`) are printed **immediately** when
they occur, together with the 13 cell voltages:
```
# RBL+mV=34  cells mV: 3964 3959 3972 3973 3981 4090 4087 4089 4084 4090 4089 4093 4096
```

### 8.5 Log dump (`l`)
One line per record: `seq,ts,type,data`; `seq` = sector sequence number, `ts` = uptime in seconds
since boot (including sleep).
```
12,3605,EV,CHG+
12,3605,SNAP,V=50120,I=4980,c=3850/3851/.../3849,SOC=62,T=2550,lvl=0,stat=00
12,5400,VAL,IMB=cell=7,mV=12
12,5400,VAL,CAP=mAh=14820
```
(Cells are printed 1-based.)

### 8.6 PC-side tools (in the main project, not part of this repository)
- **`tools/bms_log.cmd`** — double-click to start: COM3, 1 s status lines + `s` every 5 s (full cell
  map). Two files in `_work/logs/`: `bms_<time>_status.log` (every line with a timestamp) and
  `bms_<time>_cells.csv` (13 cells, min/max/spread, TS1–3, V/I/SoC/E, load state).
- In the `bms_log.cmd` window every key press goes straight to the BMS (`h` = help).
- **`tools/bms_log_merit.cmd`** — the same plus an Atorch DL24P electronic load over BLE: by default
  2 A for 5 minutes every 30 minutes. Limits: **max 3 A and max 160 W** (current = min(requested,
  3 A, 160 W / pack V)); switched off at once if any cell < 3300 mV, error code ≠ 0, DSG=0, no BMS data
  for 10 s, or the program exits. DL24 cut-off = 13 × 3.3 V − 0.5 V. Unplug the DL24 USB cable (BLE
  only accepts commands then). Options: `--load-a`, `--load-on`, `--load-every`, `--cell-min`, `--port`.
- **`_work/flashlog_decode.py`** — SPI flash dump decoder; detects the custom format automatically
  (sector header `A5 5A`): bq block, learnt capacity, 39 B snapshots → `flashlog_custom_snap.csv`,
  4/8 B events → `flashlog_custom_events.csv`. `--gyari` = factory firmware log.

---

## 9. Error codes

With several active faults the display and the `E=` field show the most severe one (table order);
all of them can be stepped through in the error-code menu.

| Code | Name | Source | Effect | Cleared |
|---|---|---|---|---|
| E4 | short circuit (SCD) | bq hardware, 70 A / 100 µs | bq opens discharge | bq bit cleared after 60 s |
| E3 | discharge overcurrent (OCD) | bq hardware, 35 A / 320 ms | bq opens discharge; **red LED: 3 quick flashes + pause** | after 60 s |
| E5 | over-temperature | hottest NTC > 45 °C (charge) / > 60 °C (discharge) | > 45 °C: charging blocked; > 60 °C: both | 5 °C below the limit |
| E18 | fast heating while charging | any NTC rises ≥ 5 °C within 10 minutes | charging blocked | **only when acknowledged** (§4.3) |
| E7 | bq fault | no response, or XREADY (internal fault) | both blocked | XREADY cleared after 3 s; communication restored |
| E15 | cell-measurement fault | a cell < 1.0 V or > 4.5 V for 3 s (broken sense wire?) | both blocked | plausible readings |
| E14 | too cold | coldest NTC < 0 °C (charge) / < −20 °C (discharge) | < 0 °C: charging blocked; < −20 °C: discharge too | 5 °C above the limit |
| E2 | cell over-voltage | bq OV (4250 mV) or FW (4225 mV) | charging blocked | 100 mV below |
| E1 | cell under-voltage | bq UV (2900 mV) or FW (3150 mV under load, 3 s) | discharge blocked | when charging starts (or resting cell ≥ 3500 mV) |
| E6 | charge overcurrent | charge current > 8 A for 2 s | charging blocked for 30 s | retries after 30 s |
| E8 | empty (SoC cut-off) | SoC ≤ 3 % while discharging for 5 s | discharge blocked | when charging starts |
| E12 | weak cell | §5.4 | warning only | §5.4 |
| E11 | self-discharging cell | §5.4 | warning only | §5.4 |
| E10 | cell imbalance | §5.4 | warning only | §5.4 |
| E9 | pack voltage warning | < 39.0 V or > 54.8 V | warning only | back in range |
| E13 | watchdog reset happened | boot | warning only | next charge start |

The code list is still a **proposal** and may change.
Reaching the 4200 mV charge limit is **not a fault** but the normal "full" state.

---

## 10. Log (external SPI flash, W25Q16)

### 10.1 Layout
| Area | Content |
|---|---|
| sector 0 (0x000000, 4 KB) | bq parameter block (§11.1); 0x000100–0x0007FF the long-balancing counter; from 0x000800 the learnt capacity (256 × 8 B slots: `cap` u32 + `~cap` u32; the last valid slot counts; when all are used the sector is erased and the bq block and capacity are rewritten) |
| from sector 1 | ring-buffer log; when full, the oldest sector is erased |

Sector header: `magic(2) + seq(4, LE)`. Record: `AA 55 | ts(4, LE) | len(1) | payload(len) | csum(1)`,
where `csum` = sum of the bytes from `AA` to the end of the payload, mod 256. **The record type is
identified by its length**, not by a type byte.

### 10.2 Record types
| Length | Type | Content |
|---|---|---|
| 4 B | event | ASCII: `BOOT`, `WDG `, `CHG+`, `CHG-`, `DSG+`, `DSG-`, `CUT `, `MOD+`, `MOD-`, `ACK `, `SLP!` |
| 8 B | value | 4 ASCII tag + int32 LE (below) |
| 39 B | snapshot | below |

Events: `CHG+`/`CHG-` charge start/end, `DSG+`/`DSG-` discharge start/end, `CUT ` discharge cut,
`MOD+`/`MOD-` display module plugged/unplugged, `WDG ` watchdog reset, `ACK ` faults acknowledged,
`SLP!` sleep self-test failed.

**Value records (8 B):**
| Tag | Value |
|---|---|
| `IMB=` | imbalance at rest: `(index of lowest cell << 16) | mV` |
| `DRF=` | cell drift: `(cell << 16) | drop mV` |
| `SAG=` | sag at discharge start: `(worst cell << 16) | excess over median mV` |
| `TOP=` | spread at end of charge, mV |
| `RBL+` / `RBL-` | resting balancing start / end, spread mV |
| `LBL+` / `LBL-` | long balancing start / end, spread mV |
| `DTC=` | E18: `(NTC index << 16) | rise in 0.01 °C` |
| `CAP=` | learnt capacity, mAh |

Cell indices are 0-based in the log (the console prints them 1-based).

**Snapshot (39 B, little-endian):**
| Offset | Size | Field |
|---|---|---|
| 0 | 4 | pack voltage, mV (int32) |
| 4 | 4 | current, mA (int32, + = charging) |
| 8 | 26 | 13 × cell voltage, mV (int16) |
| 34 | 1 | SoC % (int8, −1 = unknown) |
| 35 | 2 | hottest NTC, 0.01 °C (int16; 0x7FFF = none) |
| 37 | 1 | fault level (0 OK, 1 warning, 2 fault, 3 critical) |
| 38 | 1 | bq `SYS_STAT` (0xFF = bq not reachable) |

**When the firmware writes a snapshot (full cell map):** charge start/end, discharge start (5 × 1 s)
and end, every second above **15 A** discharge, before a cut-off, at the end of end-of-charge balancing
(with `TOP=`), at rest measurements (with `IMB=`), at the start and end of resting balancing (with
`RBL+`/`RBL-`), optionally every `sleep_log_s` while asleep. Full table: [TEST_PLAN.md](TEST_PLAN.md).

---

## 11. Parameters

### 11.1 bq block — SPI flash sector 0 (magic `BQP1`, v6, 76 B, CRC32)
An invalid or older block is replaced by the defaults; an out-of-range field falls back to its default.

| Field | Default | Range | Meaning |
|---|---|---|---|
| `cell_ov_mv` / `ov_delay_s` | 4250 / 1 | 3600–4300 / 1–8 | bq hardware cell OV |
| `cell_uv_mv` / `uv_delay_s` | 2900 / 4 | 2000–3100 / 1–16 | bq hardware cell UV |
| `chg_max_mv` | 4200 | 3600–4250, ≤ OV − 30 | FW charge limit ("full"); the end of charge is at low current, the balancer evens the cells out after the charger stops |
| `dsg_min_mv` | 3150 | 2800–3600, ≥ UV + 100 | FW discharge limit (under load, 3 s) |
| `ocd_ma` / `scd_ma` | 35000 / 70000 | | bq OCD (320 ms) / SCD (100 µs), rounded to the shunt |
| `chg_oc_ma` | 8000 | 0–100000 | FW charge overcurrent (0 = off) |
| `chg_end_ma` | 250 | 50–5000 | end-of-charge current (an old default of 500 found in flash is treated as 250) |
| `bal_enable` / `bal_min_mv` / `bal_delta_mv` | 1 / 3900 / 15 | | end-of-charge balancing |
| `bal_on_s` / `bal_off_s` | 10 / 5 | | duty cycle of end-of-charge balancing |
| `dsg_cut_soc` | 3 | 0–20 | SoC cut-off, % |

### 11.2 Internal config — MCU flash (magic `SOL1`, v6)
| Name | Default | Meaning |
|---|---|---|
| `pack_uv_mv` / `pack_ov_mv` | 39000 / 54800 | pack voltage warning (E9) |
| `rsense_uohm` | 1522 | shunt, µΩ (calibrated against an electronic load) |
| `ot_degx10` | 600 | discharge over-temperature, 0.1 °C |
| `log_hi_ma` | 15000 | above this, one snapshot per second while discharging |
| `sleep_i_ma` | 150 | below this the pack is idle / at rest |
| `awake_to_s` | 30 | idle time before sleep, s |
| `sleep_log_s` | 0 | snapshot interval while asleep, s (0 = off) |
| `ntc_beta` / `ntc_r25` / `ntc_pullup` / `ntc_vbias` | 3435 / 10000 / 10000 / 3300 | NTC model |
| `fet_enable` | 1 | 0 = monitor only |
| `disp_to_s` | 10 | display timeout, s |
| `mod_detect` | 1 | display-module detection |
| `cap_mah` | 15000 | initial capacity (13S3P × 5000 mAh) |
| `rest_s` | 1800 | rest time before OCV anchor / balancing / health check, s |
| `rbal_en` / `rbal_dmv` / `rbal_min_mv` | 1 / 30 / 3800 | resting balancing |
| `imb_warn_mv` / `drift_mv` / `sag_warn_mv` | 100 / 15 / 60 | E10 / E11 / E12 thresholds |

Parameters are changed by editing the defaults in
`src/config.c` / `src/bqparam.c` and rebuilding.

---

## 12. Building and flashing
```
make                      # STM32CubeCLT arm-none-eabi-gcc → build/bms_custom.hex
STM32_Programmer_CLI -c port=SWD mode=UR -w build/bms_custom.hex -v -rst
```
- Before the very first flash, removing the factory read protection (`-ob RDP=0xAA`)
  **permanently erases the factory firmware** — see [FLASHING.md](FLASHING.md).
- When the bq block version changes (currently v6), the first boot overwrites sector 0 with the
  new defaults (the learnt capacity is kept: the FW writes it back after the erase).

---

## 13. Known limitations
- Without a valid NTC there is no temperature block (no cold-charge protection either).
- The NTCs follow the cell temperature with a delay (§1). The E18 threshold has not been measured at 5 A charging.
- OCD is 35 A / 320 ms; the continuous rating of a 3P 50E pack is ~29 A, sustained load between
  29 and 35 A is not limited by the firmware.
- While asleep, coulomb counting takes one sample per 10 s (|I| < 150 mA there).
- The OCV curve is a generic 21700 curve, not measured for the 50E.
- The sleep (STOP) current has not been measured.

---

## 14. Comparison with other open bq769x0 firmwares (summary)
Reviewed: Libre Solar BMS firmware and bq769x0 driver (Apache-2.0), the bq769x0 Arduino library,
the SparkFun bq769x0 example and the HansMaulwurf bq76940 library. Adopted from them (as patterns,
no code copied): per-direction temperature windows with hysteresis, OCD = ~1C class limits with
SCD = 2 × OCD, 60 s OCD/SCD retry, 250 ms coulomb-counter reading, cell-measurement plausibility,
resting balancing above 3.8 V. Not needed on this board: ALERT interrupt (pin tied to GND),
I²C address/CRC auto-detection, SHIP mode (the MCU is powered from the bq REGOUT), "ideal diode"
FET control (separate charge port). Beyond the references: two-layer cell limits with headroom,
OCV-anchored coulomb counting with capacity learning, cell-health warnings, watchdog during sleep.
Full Hungarian comparison: [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md).
