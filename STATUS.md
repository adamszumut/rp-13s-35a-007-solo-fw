# bms_custom — állapot (frissítve: 2026-12-23)

Önálló (CAN nélküli), alvó 48V BMS firmware az **STM32F072CB**-re (13S, bq76940 AFE), bare-metal,
HAL nélkül. A `bms_fw` bizonyított moduljaiból portolva; CAN / proto / gyorsulásmérő / DS18B20 kihagyva.

**Build:** `cd bms_custom && make` → `build/bms_custom.hex` (~20,1 KB, 0 warning).
**Flash (élő pakk mellett: előbb CH340 KI, ST-Link BE — egyszerre csak egy USB-olvasó):**
```
STM32_Programmer_CLI -c port=SWD mode=UR -w build/bms_custom.hex -v -rst
```

---

## 1. Állapot egy pillantásra

| Terület | Állapot |
|---|---|
| A legutóbb flashelt FW a pakkon | **PA8 mindig 0** (a szikra utáni javítás, 23:20) — *ha a user már flashelte* |
| A legutóbb fordított FW (flashre vár) | 2026-12-22 18:02, ~25,3 KB: watchdog, headroom, coulomb-SOC (250 ms), nyugalmi balansz, cella-egészség, hőfokablak + hidegtöltés-tiltás, OCD 35 A + piros LED-jelzés — lásd §7 |
| Árammérés | ✅ pakkon igazolva (CC_EN javítás után) |
| Áram-előjel | ✅ igazolva: merítés negatív, töltés pozitív (`BQ_CHG_SIGN=+1`) |
| Shunt | ✅ kalibrálva 1522 µΩ (DL24P-hez) — *a fordított buildben, pakkon még nem ellenőrizve* |
| NTC | ✅ TS2/TS3 valós NTC (26–30 °C); TS1 üres → „nincs NTC” felismerés a buildben |
| Merítés | ✅ pakkon igazolva (2 A, `DISCHARGING`, nem alszik el terhelés alatt) |
| Töltés (külön töltő-port) | ✅ pakkon igazolva (1–5 A, `CHARGING`) |
| Panel-melegedés töltéskor | ⚠️ nyitott — lásd §3.4 és §5 |

---

## 2. Funkciók

### 2.1 FET-vezérlés (kisütés / töltés)
- **Kisütés:** bq `SYS_CTRL2.DSG_ON` (a bq hajtja a 8 kisütő-FET-et, két back-to-back bank).
- **Töltés:** bq `SYS_CTRL2.CHG_ON` (Q13) + **áramfüggő Q15 (PA8)** (§3.4). A töltő-ág:
  `B- → shunt → Q15 → Q13 → Q14 → F1 → töltő-port C-`.
- **Irányonkénti tiltás:** UV / OCD / SCD / túlhő / XREADY / bq-kommunikáció → kisütés tiltva;
  OV / töltési áram-határ / túlhő / XREADY / bq-kommunikáció / „tele” (FULL) → töltés tiltva.
- `fet_enable=0` → csak monitor (a FW nem nyúl a FET-ekhez).

### 2.2 Mérés (bq76940 driver, `bq.c`)
- Cellák (13S: VC9/VC14 rövidre zárva), pakk-feszültség, **áram (coulomb-counter, CC_EN)**,
  TS1–3 **külső NTC (TEMP_SEL)**. 16 bites regiszterek szakadásmentes olvasása (HI–LO–HI).
- `bq_keepalive()` másodpercenként visszaírja a CC_EN / ADC_EN / TEMP_SEL bitet, ha a bq elvesztette.
- Áram ±10 mA zajszűrés. NTC: Beta-modell (3435, 10k, 10k felhúzó, 3,3 V); Vts ≥ Vbias−150 mV → `--`.

### 2.3 Védelem
- **Cellafeszültség-rétegek (2026-12-22, user: headroom töltésnél és merítésnél is):**

  | réteg | töltés (felső) | merítés (alsó) |
  |---|---|---|
  | FW normál határ (headroom) | `chg_max_mv` **4150 mV** → töltés vége, „tele”, CHG KI | `dsg_min_mv` **3150 mV** terhelten, 3 s → DSG KI (töltésig) |
  | FW hiba (E2 / E1) | (chg_max + bq OV)/2 = **4175 mV** → E2 | ugyanaz a 3150 mV → E1 |
  | bq hardver (végső háló) | `cell_ov_mv` **4200 mV** (korábban 4250!) | `cell_uv_mv` **2900 mV** (korábban 2800) |

  „Tele” után újratöltés: legnagyobb cella < chg_max − 250 mV. A merítés-tiltás csak töltés kezdetére
  (vagy ≥ dsg_min + 350 mV nyugalmi cellára) old fel → terhelés-levétel után nincs ki-be oszcilláció.
- **bq hardver** (végső háló): cella OV/UV (+delay), OCD, SCD — a SPI-flash 0. szektorából (§4).
- **FW soft:** a fenti cellahatárok; töltési túláram `chg_oc_ma` (2×1 s → CHG 30 s-ig
  tiltva); hőfokablak: töltés 0…45 °C, kisütés −20…60 °C (5 °C hiszt.); cellamérés-hihetőség
  (< 1,0 V / > 4,5 V → E15); 3% SOC alatt merítéskor kisütés tiltva.
- **SYS_STAT kezelés (szelektív törlés):** XREADY/OVRD 3 s után; OCD/SCD **60 s** után; UV/OV 10 s után
  és csak ha a soft cella-retesz már elengedett. XREADY → hiba (kód 7).

### 2.4 Töltés / merítés állapotgép (`chg.c`)
- Töltés kezdete: töltőáram > 150 mA 3 s-ig → `CHARGING`. Vége: < `chg_end_ma` (500 mA) 30 s-ig.
- Vége akkor is, ha bármely cella eléri a `chg_max_mv`-t (4150 mV).
- Ha a teteje kiegyenlítetlen → `TOPBAL` (max 2 h); utána „tele” (legnagyobb cella ≥ chg_max−150 mV) →
  `FULL`: CHG tiltva, amíg a legnagyobb cella chg_max−250 mV alá nem esik.
- Merítés: kisütő áram > `sleep_i_ma` 2 s → `DISCHARGING`; 5 s alatta → vége.

### 2.5 Balanszolás
- A bq nem balanszol magától, a FW állítja a CELLBAL1..3 biteket.
- **Csak a töltés végén (`TOPBAL`)**, nem töltés közben (melegedés miatt, 2026-12-21).
- Cella > `bal_min_mv` (3900) ÉS cella − legkisebb > `bal_delta_mv` (15); szakaszos: `bal_on_s` (10 s)
  BE / `bal_off_s` (5 s) KI, a KI-szakasz végén újraválaszt; szomszédos cellák soha nem egyszerre.
- **Nyugalmi balanszolás (2026-12-22):** `rest_s` (30 perc) nyugalom után, ha a cella-eltérés
  > `rbal_dmv` (30 mV) és a legnagyobb cella > `rbal_min_mv` (**3800 mV**): szakaszosan 50 s BE / 10 s KI,
  `rbal_dmv`/2 alatt vége, nyugalmi szakaszonként max. 8 h. **Alvás közben is megy** (a bq tartja a
  biteket, az RTC 10 s-onként ellenőriz). Napló: `RBL+` / `RBL-` (eltérés mV).

### 2.5b SOC: coulomb-számlálás + feszültség (2026-12-22)
- A SOC (kijelző, LED, 3%-os lekapcsolás, napló) = coulomb-számlálás (bq árammérés, ébren 1 s, alvásban
  10 s), **a feszültség a horgony**: bootkor és minden `rest_s` (30 perc) nyugalom után OCV-ből
  újraállítva, „tele”-nél is. A cella UV/OV védelem ettől független (feszültség).
- **Kapacitás-tanulás:** két nyugalmi horgony közt ≥ 40% OCV-SOC változásnál kap = |ΔQ| / ΔSOC,
  csak a jelenlegi 50–150%-án belül, ¼-es súllyal; csak RAM-ban (újraindulásig); napló: `CAP=`.
  Kiinduló `cap_mah` = **15000 mAh** (13S3P Samsung 50E, 5000 mAh/cella), a tanulás pontosítja.
- Konzol: `SOC=` (fúzió), `SOCv=` (csak feszültség), `Q=mAh/kapacitás`.

### 2.5c Cella-egészség (2026-12-22; figyelmeztetés, FET-et nem bont)
- **E10** nyugalmi cella-eltérés ≥ `imb_warn_mv` (100 mV), vagy ennyi a töltés végén is.
- **E11** önkisülő cella: két nyugalmi mérés közt (≥ 6 h, ±5% SOC) egy nem balanszolt cella
  ≥ `drift_mv` (15 mV)-tal esett a többihez képest, 2× egymás után.
- **E12** nagy belső ellenállású cella: merítés elején (≥ 3 A, 3 s) a cella beesése a mediánnál
  ≥ `sag_warn_mv` (60 mV)-tal nagyobb ÉS legalább 2×, 3× egymás után.
- **E13** watchdog-újraindulás volt (a következő töltés kezdetéig látszik).
- Napló (8 B): `IMB=` nyugalmi eltérés, `DRF=` eltolódás, `SAG=` beesés (cella + mV), `TOP=` töltés végi
  eltérés. Pillanatkép a töltés és a merítés elején ÉS végén (`DSG-` új).

### 2.6 Alvás / ébresztés
- STOP, ha `|I| < sleep_i_ma` és nincs touch / merítés / töltés / kijelző `awake_to_s` (30 s)-ig.
  A FET-ek alvásban nyitva maradnak (a bq véd), a **Q15 alvás előtt KI**, a TOPBAL-balansz KI
  (a nyugalmi balansz megy tovább).
- Ébresztés: touch (PB14), Load_DEC (PC15), töltő (PB9) EXTI; **RTC 10 s-onként** (watchdog-frissítés,
  coulomb, nyugalmi logika, hiba-kiértékelés; ha |I| ≥ `sleep_i_ma` → teljes ébredés).
  `sleep_log_s` > 0: ennyi alvás-mp-enként pillanatkép.
- PB9 (user, 2026-12-22): a CAN-busz húzza GND-re, sok ellenálláson át a VBAT+-ra van kötve; most nem
  foglalkozunk vele.

### 2.6b Watchdog (2026-12-22)
- IWDG ~26 s (LSI-szórással 21–35 s). Ébren minden főciklus-körben, alvásban az RTC-ébresztéskor (10 s)
  frissül. Beragadás → újraindulás, `WDG ` esemény + E13.
- Ha az RTC nem indul el, STOP helyett könnyű alvás (WFI) fut → nincs reset-hurok.
- Közben javítva: a `pwr.c` az `RCC_CSR`-t rossz címen (0x54) kezelte; F0-n 0x24. Az RTC-ébresztés eddig
  nem futott (`sleep_log_s=0`), így korábban nem okozott hibát.

### 2.7 Kezelőfelület
- **Kijelző (TM1621):** érintésre BE, 10 s után KI. Rövid érintés: hőmérséklet → SOC% → pakk-V.
  Hosszú érintés: hibakód-menü (BE/KI), benne rövid érintés lapoz az aktív kódok közt.
- **RGB-LED:** merítéskor SOC szerint (>75 zöld, >40 kék, >10 piros, ≤10 piros villog);
  balanszoláskor kék villanás 0,3 s / 1,7 s.
- **Kijelző-modul jelenlét (2026-12-22, padon IGAZOLVA `g`-vel: modul nélkül 0/1, bent 1/1, érintve 0/0; `mod_detect=1` alapból):** a TM1621, az RGB-LED és a touch egy
  modulon van. 1 s-onként a PB14 rövid ideig pull-down-ra, majd vissza pull-up-ra kerül:
  pull-down=0 és pull-up=1 → a láb lebeg → nincs modul (3 egymás utáni próba); egyébként a touch-IC
  hajtja → van modul (2 próba). Modul nélkül: nincs touch, kijelző, LED, és a 5V-rail KI marad.
  Változáskor `MOD+` / `MOD-` esemény a naplóban (bootonként max. 16). Konzol: `g` = nyers próba,
  státuszsor `MOD=`. **Feltételezés:** a modul touch-IC-je erősebben húz, mint a belső ~40 kΩ-os
  pull-down, és a BMS-panelon nincs saját felhúzó a PB14-en — modullal és modul nélkül `g`-vel ellenőrizendő.
- **Hibakódok (JAVASLAT, átnézendő):** 1 UV, 2 OV, 3 OCD, 4 SCD, 5 túlhő, 6 töltési túláram, 7 bq hiba /
  nem válaszol / XREADY, 8 SOC-lekapcsolás, 9 pakk-feszültség figyelmeztetés, 10 cella-eltérés,
  11 önkisülő cella, 12 gyenge (nagy belső ellenállású) cella, 13 watchdog-újraindulás volt.

### 2.8 Napló (SPI-flash W25Q16, 1. szektortól)
- Események (4 B): `BOOT`, `DSG+`, `DSG-`, `CUT `, `CHG+`, `CHG-`, `MOD+`, `MOD-`, `WDG `;
  értékek (8 B: tag + int32): `CAP=`, `IMB=`, `DRF=`, `SAG=`, `RBL+`, `RBL-`, `TOP=`;
  pillanatkép (39 B) a merítés elején 5×1 s és végén, 30 A felett 1 s-onként, lekapcsoláskor, töltés
  eleje/vége. Időbélyeg: üzemidő a boot óta, **alvással együtt**. **A rekord típusát a hossz azonosítja.**

### 2.9 UART konzol (115200 8N1, csak olvasás)
- Csak ha USB-UART adapter van rajta (PA10 magas 2 s). Parancsok: `h` súgó, `s` státusz,
  `p` paraméterek, `l` napló, `c` 1 s-os státuszsor ki/be. Törlés nincs.
- Státuszsor: `V= I= SOC= SOCv= Q= Tmax= E= DSG= CHG= chg= [DISCHARGING] Q15= bal= MOD= rest= [RBAL]`.

---

## 3. Pakkon igazolt eredmények és leletek (2026-12-21)

### 3.1 Árammérés
- Hiba volt: a `bq_init` sosem állította a `CC_EN`-t → mindig `I=0`, terhelés alatt is elaludt.
- Javítás után: 2 A merítés → `I≈−2032 mA`; DL24P szerint 1,999–2,007 A → shunt 1500 → **1522 µΩ**.

### 3.2 Hőmérséklet
- Hiba volt: `TEMP_SEL=0` → a TS-regiszter a bq **belső** chip-hőmérsékletét adta (mindhárom ~40 °C).
- Javítás után: TS2 = 26 °C, TS3 = 29–30 °C (valós NTC); **TS1 üres** (~3,25 V → −55,8 °C volt).

### 3.3 Töltés
- Külön töltő-porton megy, 1–5 A, `chg=CHARGING`, előjel jó. A régi balansz-logika töltés közben az idő
  66%-ában 4 cellát sütött → most csak `TOPBAL`-ban.

### 3.4 Q15 / PA8 — a töltő-port visszatáplálás-védelme ⚠️
- Kapcsolás (nyak1): `PA8 → R104 → Q11 → Q9 → R77 → Q15 kapu`. A Q15 KI állapotban a body-diódáján
  csak a töltés irányába vezet → **ez akadályozza, hogy a pakk kijöjjön a töltő-csatlakozóra.**
- **Bench-esemény (23:15):** folyamatos PA8=1 → a pakkfeszültség (~51 V) megjelent a töltő-csatlakozón,
  a labortáp rákötésekor **nagy szikra** (a pakk a táp kimeneti kondijába sült; kár nem lett).
  → visszavonva (PA8 mindig 0).
- **Jelenlegi megoldás (`q15.c`, flashre vár):** a Q15 **csak már folyó töltésnél** kap BE-t:
  - BE: töltés engedélyezett ÉS töltőáram ≥ **1000 mA** 2 egymás utáni mintán (250 ms-onként);
  - KI azonnal: töltőáram < **300 mA** (töltő lehúzva / leállt / visszaáram), töltés tiltva, nincs bq,
    alvás előtt.
  - Mivel a body-dióda ekkor már vezet, nincs áramlökés; BE után a ~0,7 V diódaesés helyett csak az
    R_DS(on) esése marad → kevesebb hő.
  - **Ismert kockázat:** a töltő lehúzása után legfeljebb ~250–500 ms-ig a csatlakozó feszültség alatt
    lehet (amíg a FW érzékeli az áram megszűnését). A PB9 töltő-érzékelő polaritása nem igazolt, ezért
    nincs feltételként használva.
  - **A PA8 polaritása (1 = Q15 BE) a kapcsolásból következtetett, nem mért.**

### 3.5 MCU-azonosság: a pakk paneljén valódi STM32L43x (2026-12-23)
- A tok felirata mindkét panelen `STM32L431CCT6`. A korábbi (teszt-)panel SWD-n `0x448` =
  STM32F07x / Cortex-M0 volt (erre épült a „tok L431, szilícium F072” állítás).
- A **pakk paneljén** a CubeProgrammer 2.24 (`mode=UR`) és közvetlen kiolvasás szerint:
  `CPUID = 0x410FC241` (Cortex-M4), `0xE0042000 = 0x10016435` (DEV_ID 0x435, STM32L43x),
  `0x40015800 = 0` (nincs F0-s DBGMCU), `FLASH_CR = 0xC0000000`, `OPTR = 0xFFEFF8AA` (L4-es
  flashvezérlő, RDP 0), 256 KB, bootloader 0x91.
- A bms_custom (F072-re fordítva: `-mcpu=cortex-m0`, `stm32f072cb.ld`, F0-s RCC-címek) ezen a panelen
  fut, és a padi mérések szerint működik (töltés, árammérés, balanszolás, Q15).
- **Nyitott:** egy valódi L4-en az F0-s órajel-engedélyezés (`RCC_AHBENR`, `0x40021014`) nem létező
  regiszterre írna, a GPIO-k órajel nélkül maradnának. Hogy a FW mégis miért fut, nincs tisztázva
  (pl. klón chip L4-es debug-azonossággal, vagy valami, amit eddig nem vettünk észre). Amíg ez nem
  tisztázott, a FW működését ezen a panelen tapasztalati ténynek kell tekinteni, nem igazoltnak.

### 3.6 Töltés vége és cellaeltérés (2026-12-22/23)
- 5 A-es CC-töltésnél (labortáp, a feszültség a pakk fölé állítva) a töltést a `chg_max_mv` 4150-es
  határ vágta 87%-on: nagy áramnál a cellák IR-esése miatt a legmagasabb cella korán eléri a
  határt, és a 100 mV-os hiszterézis miatt nem indul újra. 1 A-nél ugyanez 96%-on történt.
- A 2 órás `TOPBAL` időkorláttal zárult, utána `E10` (cellaeltérés).
- Nyugalmi cellafeszültségek (2026-12-22 23:23): 1–5. cella 3939–3972 mV, 6–13. cella 4064–4069 mV.
  Az eltérés pontosan a bq76940 1. cellacsoportjának határán van. **Nyitott:** valós-e (multiméter:
  B0–B5 ≈ 19,77 V?), és a bq `REGSRC` lába (U2.9, a netlistában befejezetlen net) honnan táplálkozik —
  ha egy alsó cellacsapról, akkor a REGOUT teljes terhelése csak az 1–5. cellát meríti.

### 3.7 Webes felírás (2026-12-23)
- `docs/` → GitHub Pages: böngészős flashelő ST-Link V2-vel (WebUSB), F07x és L43x támogatással.
  Részletek: [FLASHELES.md](FLASHELES.md) §2.5.
- Igazolva: frissítés a pakk L43x-es paneljén. Nem próbálva: F07x-es ág, RDP-feloldás (mindkét MCU).

---

## 4. Paraméterek

### 4.1 bq-blokk — külső SPI-flash 0. szektor (`bqparam.c`, magic `"BQP1"`, **v5, 76 B**, CRC32)
A régebbi (v3/v4) blokkot a FW első indításkor felülírja az új alapértékekkel.

| mező | alap | tartomány | megjegyzés |
|---|---|---|---|
| `cell_ov_mv` / `ov_delay_s` | **4200** / 1 | 3600–4300 / 1–8 | bq HW OV (végső háló) |
| `cell_uv_mv` / `uv_delay_s` | **2900** / 4 | 2000–3100 / 1–16 | bq HW UV (végső háló; UV_TRIP felfelé kerekítve) |
| `chg_max_mv` | **4150** | 3600–4250, ≤ OV−30 | FW töltés-határ (headroom) → „tele” |
| `dsg_min_mv` | **3150** | 2800–3600, ≥ UV+100 | FW kisütés-határ, terhelten 3 s (headroom) |
| `ocd_ma` / `scd_ma` | **35000 / 70000** | | bq OCD (320 ms) / SCD (100 µs), shunt-függő kódra kerekítve |
| `chg_oc_ma` | 8000 | 0–100000 | FW töltési túláram (0 = ki) |
| `chg_end_ma` | 500 | 50–5000 | töltés vége (gyári ~1 A) |
| `bal_enable` / `bal_min_mv` / `bal_delta_mv` | 1 / 3900 / 15 | | balanszolás |
| `dsg_cut_soc` | 3 | 0–20 | SOC-lekapcsolás (%) |
| `bal_on_s` / `bal_off_s` | 10 / 5 | 2–120 / 1–120 | szakaszos balansz |

### 4.2 Belső config (belső flash, magic `"SOL1"`, **v6**) — a beépített alapértékekből fut
`pack_uv_mv` 39000, `pack_ov_mv` 54800, **`rsense_uohm` 1522**, `ot_degx10` 600, `log_hi_ma` **15000**,
`sleep_i_ma` 150, `awake_to_s` 30, `sleep_log_s` 0, `ntc_beta` 3435, `ntc_r25` 10000,
`ntc_pullup` 10000, `ntc_vbias` 3300, `fet_enable` 1, `disp_to_s` 10, `mod_detect` 1,
`cap_mah` 15000 (13S3P Samsung 50E, tanult), `rest_s` 1800, `rbal_en` 1, `rbal_dmv` 30, `rbal_min_mv` 3800,
`imb_warn_mv` 100, `drift_mv` 15, `sag_warn_mv` 60.

---

## 5. Hátralévő feladatok

**Kész / igazolt (user, 2026-12-22):** töltés az új FW-vel; kijelző (gyári reset-sorrend); modul
kihúzás/visszadugás (`MOD=`).

**A 2026-12-22 17:38-as build után (padon nem próbált):**
- [ ] Indulás: a `p` paranccsal `cell_ov_mv=4200 cell_uv_mv=2900 chg_max_mv=4150 dsg_min_mv=3150` látszik.
- [ ] **Alvás + watchdog:** 30 s tétlenség után elalszik; ~1 perc múlva sem indul újra (nincs `WDG `
      a naplóban, nincs E13) — ez igazolja az RTC-ébresztést és a watchdog-frissítést alvásban.
- [ ] Töltés vége 4150 mV-os legnagyobb cellánál (`chg=FULL` vagy `TOPBAL`), nem 4,2 V-nál.
- [ ] Státuszsor: `SOC` (fúzió) és `SOCv` közel azonos nyugalomban; merítéskor a `SOC` nem esik be
      a feszültséggel együtt.
- [ ] 30 perc nyugalom után a naplóban `IMB=` (és ha az eltérés > 30 mV: `RBL+`, majd `RBL-`).
- [ ] ≥ 3 A merítés elején `SAG=` a naplóban.
- [ ] Panel-melegedés töltéskor (a Q15 BE mellett) — még nem nézted.

**Rövid táv:**
- [ ] Hibakódok átnézése (user kérése: a következő kör).
- [ ] Maradék referencia-javaslat: saját OCV-görbe a 50E-re (mérés).
- [ ] Ha a melegedés marad: töltőáram-korlát a labortápon, vagy a hőforrás azonosítása (IR / tapintás).
- [ ] Hosszabb merítés/töltés napló: alvás-viselkedés, `CHG+`/`CHG-`/`DSG+` események a flash-naplóban (`l`).
- [ ] TOPBAL viselkedés teljes töltés végén (a cellák közti ~130 mV különbség csökken-e).

**Nyitott (2026-12-23):**
- [ ] Miért fut az F072-es FW a pakk L43x-es paneljén (§3.5)? Esetleg L431-es build.
- [ ] Cellaeltérés: B0–B5 és B5–B10 multiméterrel; a bq `REGSRC` forrásának mérése (§3.6).
- [ ] Töltés vége nagy CC-áramnál: a labortáp CV-je ~53,8 V-ra, vagy FW-ben kisebb hiszterézisű újratöltés.
- [ ] Webes flashelő: F07x-es ág és a gyári FW törlése panelon (§3.7).

**Nyitott / hosszabb táv:**
- [ ] STOP-áram / saját fogyasztás: a pakkon NEM mérjük (user, 2026-12-22: az akkura hegesztett BMS-re
      nem forrasztunk). Ha kell: becslés adatlapokból, vagy mérés a teszt-panelon.
- [ ] `flashlog_decode.py` bővítése a 39 B-os és a 8 B-os custom-rekordra.
- [ ] A tanult kapacitás megőrzése újraindulás után (most csak RAM).
- [ ] A FET-ek source/drain lábkiosztásának fizikai ellenőrzése (nyak1).

---

## 6. Biztonság
- **A töltő-csatlakozóra soha ne kerüljön folyamatos PA8=1** (lásd §3.4).
- A flash- és debug-lépések a projekt CLAUDE.md szerint csak a teszt-panelon igazoltak; a pakkon
  2026-12-21 óta használjuk.
- Élő pakk mellett egyszerre csak egy USB-olvasó (ST-Link VAGY CH340).
- A bq hardveres védelme a végső háló; a FW policy + jelzés.

---

## 7. Változásnapló
- **2026-12-20** — első verzió: FET-engedély, STOP-alvás, kijelző, napló.
- **2026-12-21 nappal** — bq-paraméterek a SPI-flash 0. szektorában; kijelző-térkép, touch, LED,
  hibakód-menü, esemény-napló, UART-konzol, szakaszos balansz (bq-blokk v3).
- **2026-12-21 22:47** — bq-driver javítások (Libre Solar bq769x0 alapján): CC_EN, TEMP_SEL,
  keepalive, HI–LO–HI olvasás, XREADY, szelektív SYS_STAT-törlés, UV felkerekítés, ±10 mA szűrés.
- **2026-12-21 23:03** — shunt 1522 µΩ; „nincs NTC” felismerés.
- **2026-12-21 23:11** — balansz csak TOPBAL-ban; PA8 folyamatos BE (→ szikra) — **visszavonva 23:20**.
- **2026-12-21 23:24** — `q15.c`: áramfüggő Q15 (BE ≥ 1000 mA, KI < 300 mA, 250 ms); `Q15=` a státuszsorban.
- **2026-12-22 délután** — gyári LA-felvétel (`la/display1.csv`, `la/touch.csv`, elemzés:
  `la/analyze_timeline.py`, `la/out/display1_timeline.txt`): mindkét felvétel elején a modul KI volt húzva, és a felvétel
  közben lett bedugva (user). A display1-ben az 5V és a touch_V 1,59–1,68 s közti zaja a **csatlakozó
  érintkezési pergése**, nem a FW kapcsolása. A gyári FW az első érintkezés után ~5 ms-mal `LCD_OFF`+`SYS_DIS`-t
  küld, és ~0,3 ms-mal a pergés vége után teljes initet → **a gyári FW felismeri a modul bedugását**
  (hogy melyik lábon, az nem látszik). Utána ~1 s-onként a teljes RAM (addr 0, 14 nibble) újraírva,
  init-ismétlés nincs. A reset → várakozás → init sorrend átvéve (`disp_pre_init`, `rail_on`). Alvásban a gyári FW a touch-tápot
  szaggatja (~250 ms BE / ~1,43 s), a key-t a végén ~14 ms-ig mintázza. A touch.csv-ben a modul
  a felvétel indulása után lett bedugva, és bent maradt; a 2–3. ciklusban (biztosan bedugott modullal) a key a touch-táp
  BE után ~216–234 ms-ig LOW, ~14 ms-ig HIGH, majd ~2–4 ms-mal a táp KI előtt ismét LOW. Nem dönthető el,
  hogy a touch-IC hajt-e HIGH-ot (lassú indulás) vagy a gyári MCU pull-upja — a modul-felismerés
  `mod_detect` (belső config v4) alapból **0 = csak mér**, amíg a `g` próba padon el nem dönti. ~20,9 KB.
- **2026-12-22** — kijelző-modul jelenlét-érzékelés (PB14 pull-csere próba, `pwr_touch_probe`,
  `ui_probe_tick`); `MOD+`/`MOD-` napló-esemény, `g` konzolparancs, `MOD=` a státuszsorban. ~20,8 KB.

- **2026-12-22 16:57** — a modul-próba padon igazolva (g: nincs modul PD=0 PU=1, bent 1/1, érintve 0/0) → mod_detect alap 1.
- **2026-12-22 17:38** — watchdog (IWDG ~26 s, alvásban RTC 10 s); `pwr.c` RCC_CSR-cím javítva (0x54 → 0x24),
  RTC-várakozások időkorláttal; cellahatárok headroommal (bq OV 4200 / UV 2900, FW 4150 / 3150, bq-blokk v4);
  coulomb-számlálás + OCV-horgony + kapacitás-tanulás; nyugalmi balanszolás (alvásban is); cella-egészség
  E10–E13; `DSG-` pillanatkép; 8 B-os érték-rekordok; időbélyeg alvással együtt; belső config v5. ~24,8 KB, 0 warning.

- **2026-12-22 17:55** — cap_mah 15000 (user: 13S3P Samsung 50E, 5000 mAh). Új dokumentáció: [DOKUMENTACIO.md](DOKUMENTACIO.md) (működés, hibakódok, UART, napló, paraméterek), [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md) (letöltött FW-k átnézése); README átírva.

- **2026-12-22 18:02** — a referencia-összevetés 5 pontja beépítve (user jóváhagyásával): hőfokablak irányonként (töltés 0…45 °C, kisütés −20…60 °C, 5 °C hiszt., E5/E14); OCD 35 A / 320 ms + SCD 70 A (bq-blokk v5); OCD/SCD-újrapróbálás 60 s; coulomb-integrálás 250 ms-onként; cellamérés-hihetőség (E15). User kérésére: `log_hi_ma` 15 A; OCD-tiltás alatt piros LED 3 gyors villanás + 1 s szünet (a FW ébren marad). Hibajelzők 32 bitesek; belső config v6. ~25,3 KB, 0 warning, nincs flashelve.

- **2026-12-22 18:08** — `rbal_min_mv` 3500 → 3800 mV (user döntés). Nincs flashelve.

- **2026-12-22 18:27** — a FW minden kiírt szövege angol (konzol: súgó, állapotnevek
  `IDLE`/`CHARGING`/`TOPBAL`/`FULL`, `DISCHARGING`, `cell=`, napló-fejléc stb.). A dokumentáció
  ehhez igazítva; a korábbi bejegyzésekben a régi nevek (`TOLT`, `TELE`, `MERIT`) is átírva.

- **2026-12-22 18:50** — teljes pillanatkép (13 cella) az `IMB=`, `RBL+`, `RBL-` és `TOP=` események mellé;
  ezek az érték-események azonnal a konzolra is kiíródnak a cellákkal, alvás közben is (`uart_flush` STOP
  előtt). Tesztterv mentve: [TESZTTERV.md](TESZTTERV.md) / [TEST_PLAN.md](TEST_PLAN.md) (1–2. kész, 5. folyamatban).

- **2026-12-23** — J2-lábkiosztás fotóval és lépésenkénti felírás a README-ben. Webes flashelő
  (docs/, GitHub Pages, WebUSB + ST-Link V2) F07x és L43x támogatással; a frissítés a pakk L43x-es
  paneljén igazolva. Lelet: a pakk paneljén valódi STM32L43x van (§3.5); töltés-vége és cellaeltérés
  leletek (§3.6). A dokumentáció ehhez igazítva (README, FLASHELES/FLASHING, DOKUMENTACIO/DOCUMENTATION).
Referenciák (a fejlesztő gépén, a repónak nem része): Libre Solar bq769x0 driver, további nyílt
bq769x0-FW-k, a panel netlistája, bench-naplók. Összevetés: [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md).
