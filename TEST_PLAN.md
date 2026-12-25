# bms_custom — bench test plan

No soldering needed. Tools: 3.3 V UART adapter, electronic load (e.g. DL24P), a bench supply used as the
charger (with current limit), a multimeter. Hungarian version: [TESZTTERV.md](TESZTTERV.md).

**Preparation:** flash with the ST-Link → **disconnect the ST-Link** → connect the UART adapter. With a
live pack, only one USB device on the PC at a time.

## Status
| # | Test | Status |
|---|---|---|
| 1 | Start-up | ✅ done (2026-12-22) |
| 2 | Display, touch, module | ✅ done (2026-12-22) |
| 3 | Sleep + watchdog | ⏳ **the most important open test of 1.0.0-rc1** |
| 4 | Discharge | ✅ at 2 A (2026-12-24); above 3 A ⏳ |
| 5 | Charge | ✅ 0.6–5 A, ends at 4200 mV (2026-12-25, debug build) |
| 6 | Rest logic (overnight) | ⏳ |
| 7 | Full discharge (OCV curve, capacity) | ⏳ |
| 8 | Protections | E5 ✅ (2026-12-25, debug build), others ⏳ |
| 9 | New balancing modes, acknowledge, E18 | ⏳ |

---

## 1. Start-up (5 min)
- `p`: `cell_ov_mv=4250 cell_uv_mv=2900 chg_max_mv=4200 dsg_min_mv=3150 ocd_ma=35000 scd_ma=70000`,
  `rbal_min_mv=3800`, `cap_mah=15000`, `log_hi_ma=15000`.
- `s`: 13 plausible cell voltages, TS2/TS3 around room temperature, TS1 `--`, `E=0`.
- `p`: `chg_end_ma=250`, `sleep: not tested yet`; the help starts with `bms_custom 1.0.0-rc1`.
- `l`: the log ends with `BOOT`, **no** `WDG `.

## 2. Display, touch, module (10 min)
- A touch switches the display on with the SoC page; short touches cycle % → V → °C.
- Long touch → `E 0`, another long touch → back; it turns off after 10 s.
- Module unplugged → `MOD=0` within ~3 s; plugged back → `MOD=1`, the display works on the next touch.

## 3. Sleep + watchdog (~15 min) — the most important new feature
- No charger, no load, at rest. Note the `slept` value of `p`, then **unplug the UART adapter**: it never sleeps with one connected.
- Wait 5–10 minutes, touch (the display must switch on), plug the adapter back.
- **Pass:** `sleep:` in `p` says `ok`, `slept` has grown by minutes, no `WDG `, `SLP!` or new `BOOT` at the end of `l`, no `E13`. This proves the RTC wake-up and the watchdog refresh during sleep.
- If it keeps resetting here, fix that before any other test.

## 4. Discharge with an electronic load (~30 min)
- 2 A: `DISCHARGING` after 2 s, `I` ≈ −2000 matching the load; the LED shows the SoC colour.
- `SOC` does not sag with the load, `SOCv` does.
- **≥ 3 A:** after the discharge start there is a `SAG=` record in the log (weak-cell check).
- Coulomb check: discharge a known amount (e.g. 2 Ah by the load's counter); the change of `Q=` must be
  within 2–3 %.
- 5 s after removing the load: `DSG-` + snapshot.

## 5. Charging from a bench supply (~1–2 h)
- Supply 54.6 V, 2–5 A: `CHARGING`, `Q15=1` above 0.5 A.
- **Unplug the supply while charging:** `Q15=0` immediately; with a multimeter there is **no** pack
  voltage on the charge connector.
- **Board heating:** at the same current, by touch or IR thermometer (compare with the factory firmware).
- **End of charge:** as soon as any cell reaches ~4200 mV → stops, `TOPBAL` or `FULL`; the log shows
  `CHG-` + snapshot, later `TOP=` + snapshot. No cell above 4225 mV, no `E2`.
- In `FULL` a charger left connected does not keep charging.

**Observations (2026-12-22, 18:08 build, 5 A charging, SoC ~80 %):**
- `I=5029`, `Q15=1`, TS2/TS3 26–29 °C, `SYS_STAT=0x80` (CC_READY only) — OK.
- Actual bq thresholds: `OCD~32851 SCD~58475` (nearest bq step below 35 / 70 A).
- **Cells:** `3964 3959 3972 3973 3981 | 4090 4087 4089 4084 4090 4089 4093 4096` — **cells 1–5 are
  ~125 mV lower** (exactly the first 5-cell section of the bq). Check at rest (test 6): if it persists
  after 30+ minutes, the imbalance is real → `E10` expected, and balancing takes several cycles.

## 6. Rest logic (overnight)
- Rest overnight after a full charge. With the adapter connected it stays awake and the console shows the events.
- **Console:** after 30 minutes a line `# IMB=cell=…,mV=…  cells mV: …`; if the
  spread > 30 mV and the highest cell > 3800 mV: `# RBL+mV=…`, at the end `# RBL-mV=…`, each followed by
  the 13 cell voltages.
- **Log (`l`):** `IMB=`, `RBL+`, `RBL-`, each with a full snapshot (`SNAP`).
- In the morning `SOC` ≈ `SOCv`, no `WDG `.

## 7. Full discharge (longer day, optional)
- ~3 A, with 3–4 rests of 30–60 minutes.
- Result: the 50E's own OCV curve (from the `IMB=` snapshots at the end of the rests), `CAP=` capacity
  learning, the end of discharge: 3150 mV or 3 % → `E1`/`E8`, discharge stops, released only by charging.
- **Do not go below 3.0 V per cell**; if the firmware does not stop at 3150 mV, remove the load manually.

## 8. Protections
- **OCD (≈33 A), SCD (≈58 A), charge overcurrent (8 A):** not reachable with bench equipment → needs a
  test build with lowered thresholds (on request).
- **Temperature (careful, optional):** while charging, warm the NTC area above 45 °C → `E5`, charging
  stops; a short burst of freeze spray on the NTC below 0 °C → `E14`, charging stops.
- **Cell-measurement fault (`E15`):** do not test (it would require opening a cell tap).

## 9. New balancing modes, acknowledge, E18
- **Long balancing:** `W` → `LBAL=MANUAL`; after 30 minutes at rest also `RBAL`. The seconds in `B` grow. `w` stops it.
- **Balancing while charging:** below 1.5 A, at 3.8–4.15 V, spread > 30 mV: `CBAL`.
- **Acknowledge:** 3 quick short touches in the error menu, or `q` → `ACK: errors were …`, `ACK ` in the log.
- **E18:** while charging, gently warm an NTC (≥ 5 °C within 10 minutes) → charging stops and restarts only when acknowledged.

## When is a full cell map (snapshot, 39 B) written to the log?
| Occasion | Log |
|---|---|
| charge start / end | `CHG+` / `CHG-` + snapshot |
| discharge start | `DSG+` + 5 snapshots, one per second |
| discharge end | `DSG-` + snapshot |
| discharge above 15 A | one snapshot per second |
| before a cut-off (SoC 3 % / UV) | `CUT ` + snapshot |
| end of end-of-charge balancing ("full") | `TOP=` + snapshot |
| rest measurement (30 min, then every 12 h) | `IMB=` + snapshot |
| resting balancing start / end | `RBL+` / `RBL-` + snapshot |
| while asleep, if `sleep_log_s` > 0 | a snapshot every `sleep_log_s` seconds (off by default) |
