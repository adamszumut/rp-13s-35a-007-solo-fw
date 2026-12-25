# bms_custom — FW funkciók (modul- és függvénykatalógus)

Ez a dokumentum a **bms_custom** firmware tényleges tartalmát sorolja fel modulonként, a
`src/` forrásból összeállítva (2026-12-25). A működés felhasználói leírása:
[DOKUMENTACIO.md](DOKUMENTACIO.md); állapot és változásnapló: [STATUS.md](STATUS.md).

Platform: STM32F072CB-re fordítva (`-mcpu=cortex-m0`, `stm32f072cb.ld`), HSI 8 MHz, PLL nélkül,
bare-metal C, HAL és libc nélkül. Build: `make` → `build/bms_custom.hex` (29,4 KB flash, 0 warning).
MCU-változatok: STATUS.md §3.

---

## 0. Lábkiosztás (amit a FW használ)

| Láb | Irány | Funkció |
|---|---|---|
| PB6 / PB7 | AF1 | I²C1 SCL / SDA → bq76940 @0x08 (100 kHz) |
| PA15 / PB3 / PB4 / PB5 | GPIO / AF0 | SPI1 CS / SCK / MISO / MOSI → W25Q16 |
| PA9 / PA10 | AF1 | USART1 TX / RX — csak rákötött adapterrel (PA10 pull-down érzékelés) |
| PC14 | ki | 5 V-rail engedély (kijelző, háttér, RGB-LED) |
| PB10 | ki | kijelző háttérvilágítás (aktív alacsony) |
| PB11 / PB12 / PB13 | ki | TM1621 CS / WR / DATA |
| PF1 / PB0 / PB8 | ki | RGB-LED zöld / kék / piros (aktív alacsony, az 5 V-railről) |
| PB14 | be (EXTI, lefutó) | touch (aktív alacsony) + kijelző-modul próba |
| PB15 | ki | touch-IC tápja — **mindig BE** (alvásban is) |
| PC15 | be (EXTI, lefutó) | Load_DEC (aktív alacsony) ébresztő |
| PB1 | be (EXTI, felfutó) | töltő a porton (OK2) — ébresztő, csak az éle számít |
| PB2 | ki | mérőosztók és panel-NTC-k engedélye — végig 0 |
| PF0 | be | másodlagos cellavédelem tiltó vonala; soha ne legyen kimenet |
| PA0, PA1, PA3–PA7, PB9, PC13 | analóg | nem használt |
| PA8 | ki | Q15 (töltő-port visszatáplálás-védő FET), áramfüggően |

A gyorsulásmérő (LIS3DH, 0x18/0x19) bootkor power-down parancsot kap, máskülönben nem használt.
A bq ALERT lába földre kötött: nincs IRQ, a FW pollozik.

---

## 1. Főciklus — `main.c`

| Ütem | Feladat |
|---|---|
| folyamatosan | watchdog-frissítés, touch-mintavétel (`ui_poll`), konzol-parancs (`con_poll`) |
| 250 ms | Q15 áramfüggő vezérlése (`q15_tick`), coulomb-integrálás (`soc_cc_integrate`) |
| 100 ms | kijelző / LED / 5 V-rail (`ui_update`) |
| 1 s | adapter-érzékelés, `bq_keepalive`, modul-próba, hiba-kiértékelés, töltés/merítés állapotgép, SOC-frissítés, napló-események, FET-policy, bq-hibabit törlés, státuszsor, tétlenség-figyelés |

- **Boot:** `sys_init` → `cfg_load` → `pwr_init` → `q15_init` → touch_pw BE → I²C → gyorsulásmérő
  power-down → SPI-flash napló + bq-paraméter blokk → `BOOT` esemény → bq init + rsense + OV/UV +
  OCD/SCD + balansz KI + hibabit-törlés → UI → konzol → (`WDG ` + E13, ha watchdog-reset volt) →
  watchdog indul.
- **FET-policy (`fets_manage`):** DSG = `fault_dsg_ok() && !chg_lowcut()`, CHG =
  `fault_chg_ok() && chg_allow_chg()`; `fet_enable=0` vagy bq-hiba esetén nem nyúl a FET-ekhez
  (a Q15 ilyenkor KI). Kisütés-bontás előtt `CUT ` + pillanatkép.
- **bq-hibabit törlés (`bq_trip_retry`), szelektíven:** XREADY/OVRD 3 s, OCD/SCD 60 s (nyugtázva 10 s), UV/OV 10 s
  után — utóbbi csak akkor, ha a FW cella-retesze már elengedett.
- **Nyugtázás:** `ui_ack_take()` (3 gyors érintés) vagy `con_ack_take()` (`q`) → `fault_ack`, `chg_restart`, `ACK ` esemény.
- **Alvás-engedély (`sleep_allowed`):** első elalvás előtt `pwr_rtc_test(2)`; sikertelen próba → `SLP!` és ébren marad.
  Watchdog-reset után a következő bootig nem alszik.
- **Tétlenség → alvás:** `awake_to_s` (30 s) után, ha |I| < `sleep_i_ma` és nincs érintés, Load_DEC,
  rákötött UART-adapter, bekapcsolt kijelző, töltés/TOPBAL, merítés vagy OCD-tiltás.
- **Alvás-ciklus:** Q15 KI, TOPBAL-balansz KI (a nyugalmi balansz marad), UI KI → `pwr_stop(10 s)`;
  minden RTC-ébredéskor: watchdog, `chg_rest_tick`, coulomb, `soc_cc_update`, `fault_eval`,
  `fets_manage`, egészség-események; opcionálisan `sleep_log_s`-enként pillanatkép. Teljes ébredés:
  EXTI (touch / Load_DEC / PB1) vagy |I| ≥ `sleep_i_ma`.

---

## 2. Rendszer — `startup.c`, `sys.c`, `regs.h`

- Vektortábla: Reset, SysTick (1 ms), IRQ2 = RTC, IRQ5 = EXTI0_1, IRQ7 = EXTI4_15; `HardFault_Handler` azonnal
  újraindít; minden más `Default_Handler`.
- `millis()`, `delay_ms()`; `uptime_s()` + `sys_add_sleep_s()` — üzemidő **alvással együtt** (a
  SysTick STOP-ban áll, az RTC-ébredések adják hozzá). `sys_slept_s()`: ebből alvásban töltött idő.
- UART: `uart_putc/puts/u32/hex32/hex8`, `uart_flush` (STOP előtt), nem-blokkoló RX
  (`uart_rx_ready`, `uart_getc_nb`). `uart_enable`/`uart_on`/`uart_rx_line_high`: adapter nélkül
  minden `uart_*` no-op, a lábak nem hajtanak.
- LED: `led_set(g,b,r)` aktív alacsony, csak BE kapcsolt 5 V-railnél; `led_release()` (analóg mód).
- `time_set_unix/time_now_unix/time_valid`: megvan, de időforrás nincs → a napló időbélyege az üzemidő.

## 3. Watchdog — `wdg.c`

- IWDG /256, RLR 4095 → ~26 s (LSI-szórással 21–35 s). `wdg_start`, `wdg_kick`, `wdg_caused_reset`.
- STOP-ban is fut → alvásban az RTC 10 s-onként (`WDG_SLEEP_WAKE_S`) ébreszt frissítésre.

## 4. Táp, ébresztés, alvás — `pwr.c`

- `pwr_rail(on)` / `pwr_rail_on()` — PC14 5 V-rail + állapottükör (a kijelző/LED ebből kapuz).
- `pwr_load_demand()` (PC15), `pwr_touch()` (PB14).
- `pwr_rtc_test(s)` — ébren megvárja az RTC-megszakítást (alvás előtti önpróba).
- `pwr_touch_pw(on)` / `pwr_touch_pw_on()` — PB15.
- `pwr_touch_probe()` — PB14 pull-down → pull-up csere; visszaad: `PWR_TP_LVL_PD | PWR_TP_LVL_PU`
  (lebeg = nincs modul; padon igazolva 2026-12-22).
- `pwr_stop(rtc_s)` — STOP mód, EXTI + RTC(LSI) wake-up timer; visszaad: `PWR_WAKE_CHARGE/TOUCH/LOAD/RTC`.
  Időkorlátos RTC-várakozások; ha az RTC nem indul (`pwr_rtc_failed()`), STOP helyett WFI.

## 5. I²C — `i2c.c`

- I2C1 100 kHz, pollozott; `i2c_tx`, `i2c_rx_reg` (ismételt START, 1 bájt).

## 6. bq76940 driver — `bq.c`

| Függvény | Mit csinál |
|---|---|
| `bq_init()` | ADCGAIN/OFFSET beolvasás, `CC_CFG=0x19`, `ADC_EN` + `TEMP_SEL` (külső NTC), `CC_EN` (folyamatos coulomb-counter) |
| `bq_keepalive()` | a fenti bitek visszaírása, ha elvesztek (1 s-onként) |
| `bq_cell_mv(0..12)` | cellafeszültség; cellatérkép VC1..8, VC10..13, VC15 (VC9/VC14 rövidre zárva) |
| `bq_pack_mv()`, `bq_current_ma()` | pakk-V; áram (előjeles, + = töltés, ±10 mA → 0), `bq_set_rsense()` skálázza |
| `bq_ts_mv(0..2)` | TS1–3 feszültség |
| `bq_sys_stat()`, `bq_clear_faults()`, `bq_clear_stat(bits)` | SYS_STAT olvasás / teljes / szelektív törlés |
| `bq_set_ov_uv(ov, uv, ov_d, uv_d)` | cella OV/UV trip + késleltetés (UV felfelé kerekítve) |
| `bq_set_oc(ocd, scd, rsense)` | OCD/SCD a datasheet kódtáblájából, shunt-függő, a biztonságos oldalra kerekítve; `bq_ocd_ma_actual()`, `bq_scd_ma_actual()` |
| `bq_dsg(on)`, `bq_chg(on)`, `bq_fet_state()`, `bq_fets_on()` | FET-engedély (SYS_CTRL2 DSG_ON / CHG_ON) |
| `bq_set_balance(vcmask)`, `bq_cell_vc()` | CELLBAL1..3 bitek |

- 16 bites regiszterek HI–LO–HI olvasással (ennél a bq-változatnál a blokkolvasás hibás).
- Írás CRC-8-cal (poly 0x07). `BQ_CHG_SIGN = +1` (pakkon igazolva).

## 7. Paraméterek

### 7.1 bq-blokk a külső SPI-flash 0. szektorában — `bqparam.c`
Magic `BQP1`, v6, 76 B, CRC32. `bqp_load(sf_ok)`, `bqp_get()`, `bqp_save()` (a FW-ben nincs hívója).
Tanult kapacitás ugyanitt, 0x000800-tól (256 × 8 B rés, csak hozzáírás): `bqp_cap_get()` (0 = nincs),
`bqp_cap_save(mAh)` — teli réssornál szektortörlés + bq-blokk és kapacitás újraírása.
Hosszú balanszolás számlálója: 0x000100–0x0007FF, 224 × 8 B, build-azonosítóval: `bqp_lb_get`, `bqp_lb_set`.
Érvénytelen/régi blokk → alapértékek kiírása; tartományon kívüli mező → alapérték (nem írja vissza).
Mezők és alapértékek: [DOKUMENTACIO.md](DOKUMENTACIO.md) §11.1.

### 7.2 Belső config — `config.c`
Magic `SOL1`, v6, két lapos ping-pong (0x0801F000 / 0x0801F800) + CRC. `cfg_load`, `cfg_get`,
`cfg_name/min/max`, `cfg_from_defaults`. `cfg_set` / `cfg_commit` megvan, de a FW-ben nincs hívója
(a konzol csak olvas) → a paraméterek újrafordítással változtathatók. Lista: DOKUMENTACIO.md §11.2.

### 7.3 Belső flash — `flash.c`
`flash_erase_page`, `flash_program` (halfword) — a config használja.

## 8. Hiba-kiértékelés — `fault.c`

- `fault_eval(bq_ok)` 1 s-onként (alvásban 10 s-onként): bq SYS_STAT (OCD, SCD, OV, UV, XREADY),
  FW cellahatárok (UV: `dsg_min_mv` 3 mintán, retesz; OV: (`chg_max_mv`+`cell_ov_mv`)/2,
  100 mV hiszterézis), pakk-V figyelmeztetés, töltési túláram (`chg_oc_ma`, 2 minta → 30 s tiltás),
  hőfokablak (töltés 0…45 °C, kisütés −20…`ot_degx10`, 5 °C hiszterézis), cellamérés-hihetőség
  (< 1,0 V / > 4,5 V, 3 minta), gyors melegedés töltés közben (E18: ≥ 5 °C / 10 perc, reteszelt), cella-egészség (health.c).
- `fault_ack()` — a reteszelt jelzések törlése (E18, E6, E10–E13).
- `fault_dsg_ok()`, `fault_chg_ok()` — irányonkénti engedély.
- `fault_code(lowcut)` — a legsúlyosabb aktív kód; `fault_code_mask(lowcut)` — mind (bit n = En).
- `fault_level()` (OK / WARNING / FAULT / CRITICAL), `fault_flags()`, `fault_ocd_active()`,
  `fault_cell_uv_latched()`, `fault_cell_ov_latched()`.
- Kódok: E1–E15, E18, prioritással — DOKUMENTACIO.md §9.

## 9. Töltés / merítés / balanszolás — `chg.c`

- Állapotgép `chg_tick(bq_ok, i_ma, soc)`: `IDLE` → `CHARGING` (> 150 mA, 3 s) → töltés vége
  (< `chg_end_ma` 30 s, vagy cella ≥ `chg_max_mv`) → `TOPBAL` (ha kiegyenlítetlen; max 2 h) →
  `FULL` / `IDLE`. `FULL` feloldás: legnagyobb cella < `chg_max_mv` − 250 mV.
- Merítés: > `sleep_i_ma` 2 s → `DSG_START`, 5 s alatta → `DSG_END`. SOC ≤ `dsg_cut_soc` 5 s →
  `LOWCUT` (kisütés tiltva, töltés kezdete oldja).
- Események: `CHG_EV_CHG_START/END`, `DSG_START/END`, `LOWCUT`.
- Töltés végi balansz (csak `TOPBAL`): cella > `bal_min_mv` és − legkisebb > `bal_delta_mv`,
  `bal_on_s` / `bal_off_s` szakaszosan, szomszédos cellák soha egyszerre.
- Töltés közbeni balansz (`cb_update`, `CB_*`): 1,5 A alatt, 40 °C alatt, `chg_max_mv` − 50 mV-ig.
- Hosszú balansz (`chg_lb_init/manual/mode/count`): az 1., 2., 5., 10. feltöltés után magától, egyébként kézzel.
- `chg_abort()` (E18), `chg_restart()` („tele” feloldása nyugtázáskor), `chg_bal_sec(i)`, `chg_cb_active()`.
- Nyugalmi logika (`chg_rest_tick` alvásból is): `rest_s` után OCV-pont + `health_rest_point`,
  12 óránként ismétlés; nyugalmi balansz, ha eltérés > `rbal_dmv` és cella > `rbal_min_mv`,
  50 s BE / 10 s KI, `rbal_dmv`/2 alatt vége, max 8 h. Merítés elején 3 s-mal `health_sag`.
- Lekérdezők: `chg_state`, `chg_allow_chg`, `chg_lowcut`, `chg_discharging`, `chg_busy`,
  `chg_bal_mask`, `chg_balancing`, `chg_bal_off`, `chg_rest_s`, `chg_rest_balancing`.

## 10. Q15 töltő-port FET — `q15.c`

- `q15_tick(chg_allowed, i_ma)` 250 ms-onként: BE, ha töltés engedélyezett és ≥ 500 mA 2 mintán;
  KI azonnal < 200 mA-nél. `q15_off()` hibánál / tiltott töltésnél / alvás előtt; `q15_is_on()`.
- ⚠️ A PA8 folyamatos BE állapota tilos (STATUS.md §4).

## 11. SOC és hőmérséklet — `soc.c`

- `soc_percent(pack_mv)` — OCV-táblából (általános 21700-as görbe, átlagos cellafeszültségből).
- Coulomb-számlálás: `soc_cc_integrate(ichg, dt_ms)`; `soc_cc_update(rest_s, pack_mv)` — boot-init
  OCV-ből, nyugalmi OCV-horgony, kapacitás-tanulás (≥ 40% ΔSOC, 50–150%, ¼ súly; boot-kor a mentett `bqp_cap_get()`-ből; visszaad
  új kapacitást → `CAP=` + `bqp_cap_save()`); `soc_cc_full()` „tele”-nél; `soc_fused()`, `soc_q_mah()`,
  `soc_cap_mah()`, `soc_cap_from_flash()`.
- NTC: Beta-modell (`ntc_beta`, `ntc_r25`, `ntc_pullup`, `ntc_vbias`); Vts ≥ Vbias − 150 mV → nincs
  NTC. `therm_ts_centiC(i)`, `therm_max_centiC`, `therm_min_centiC`, `therm_centiC` (TS1).

## 12. Cella-egészség — `health.c`

- `health_rest_point` (E10 eltérés, E11 önkisülés), `health_sag` (E12 gyenge cella), `health_top`
  (töltés végi eltérés, `TOP=`), `health_charge_start` (E13 törlése), `health_set_wdg`, `health_ack`.
- Esemény-sor (8 elem): `health_push`, `he_pop` → a main naplózza és a konzolra írja.
- Küszöbök: `imb_warn_mv`, `drift_mv`, `sag_warn_mv` (belső config).

## 13. Kezelőfelület — `ui.c`, `disp.c`

- Touch: 30 ms pergésmentesítés, hosszú érintés ≥ 1,5 s.
- Kijelző: sötét alapból; érintésre SOC-lap, rövid érintés: % → V → °C; hosszú érintés: hibakód-menü
  (`E` + kód, lapozható az aktív kódok közt; 3 gyors érintés = nyugtázás), 10 s után vissza / KI (`disp_to_s`).
- RGB-LED: OCD-tiltás piros 3 villanás + szünet (elsőbbség); merítés SOC-színek; töltés végi (TOPBAL)
  balansz kék villanás 0,3 s BE / 5 s KI (a nyugalmi balansz nem jelez).
- Modul-felismerés (`ui_probe_tick` 1 s-onként, `mod_detect`): 3 „lebeg” → nincs, 2 „hajtott” → van;
  `MOD+`/`MOD-` napló (bootonként max. 16). `ui_module_present()`, `ui_module_raw()`.
- `ui_all_off()` alvás előtt; a kijelző- és LED-lábak rail-KI előtt analóg módba (`disp_release`,
  `led_release`).
- `disp.c`: gyári init (`disp_pre_init` → `disp_init`), `disp_backlight`, `disp_clear`,
  `disp_show_number(0..199, syms)` a felmért szegmens-térképpel (RAM-cím 8–12, `DISP_SYM_DEGC/E/PCT/V`),
  `disp_show_voltage/soc/temp`. A `disp_cmd`, `disp_fill`, `disp_cal_addr` megvan, de nincs hívója.

## 14. SPI-flash és napló — `spiflash.c`, `log.c`

- W25Q16: `sf_init` (JEDEC 0xEF4015), `sf_read`, `sf_write` (laphatáron át), `sf_erase_sector`.
- Körpuffer-napló az 1. szektortól (0. = bq-blokk): szektorfejléc magic + seq; rekord
  `AA 55 | ts | len | payload | csum`. `log_init`, `log_append`, `log_iter` (csak olvasó bejárás).
  **Törlő függvény nincs.**
- Rekordtípus a **hossz** szerint: 4 B esemény (`BOOT`, `WDG `, `CHG+`, `CHG-`, `DSG+`, `DSG-`,
  `CUT `, `MOD+`, `MOD-`, `ACK `, `SLP!`), 8 B érték (`IMB=`, `DRF=`, `SAG=`, `TOP=`, `RBL±`, `LBL±`, `DTC=`, `CAP=`),
  39 B pillanatkép. Formátum: DOKUMENTACIO.md §10.

## 15. UART-konzol — `console.c`

| Parancs | Funkció |
|---|---|
| `h` / `?` | súgó |
| `s` | státuszsor + 13 cella + TS1–3 + hibabitek + SYS_STAT + tényleges OCD/SCD |
| `p` | bq-blokk + belső config |
| `l` | napló kiírása (bármely billentyű megállítja) |
| `c` | 1 s-os státuszsor ki/be |
| `B` | balanszolt másodpercek cellánként, feltöltés-számláló |
| `W` / `w` | hosszú balanszolás indítása / leállítása |
| `q` | hibanyugtázás |

Érték-események azonnali kiírása a cellákkal (`con_value_event`).

---

## 16. Mi NINCS a bms_custom-ban
- CAN, paraméterírás futás közben, külső DS18B20 hőmérők.
- Kézi FET-tiltás, ADC-mérések (P+, töltőport, panel-NTC-k), regiszter-kiírás, alváspróba: ezek a külön debug-változatban vannak.
- Gyorsulásmérő (csak lekapcsolja). Saját OCV-görbe a Samsung 50E-re.
