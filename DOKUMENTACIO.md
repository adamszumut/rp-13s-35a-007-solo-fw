# bms_custom — firmware-dokumentáció

Önálló (CAN nélküli), alvó BMS-firmware az **RP-13S-35A-007 V1.1** 48 V-os BMS-panelhez
(STM32F072CB-re fordítva + TI bq76940 analóg front-end). Bare-metal C, HAL nélkül. A tok felirata
`STM32L431CCT6`; SWD-n STM32F07x (0x448) és STM32L43x (0x435) is előfordult, a FW mindkettőn
fut — lásd [STATUS.md](STATUS.md) §3.

- Pakk: **13S3P Samsung INR21700-50E** (5000 mAh/cella → **15 Ah**, névleges 46,8 V,
  teljesen töltve 54,6 V, a cellák 4,20 V-os határán — a FW itt áll meg, lásd §4).
- Állapot, ellenőrző lista, változásnapló: [STATUS.md](STATUS.md).
- Összevetés más nyílt bq769x0-firmware-ekkel: [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md).
- Felírás a BMS-re, csatlakozók lábkiosztása: [FLASHELES.md](FLASHELES.md).

> ⚠️ A firmware egy működő akkuról veszi át a védelmet. A bq76940 hardveres védelme
> (cella OV/UV, OCD, SCD) a végső háló; a FW ennél korábban és finomabban kapcsol.
> A flash- és debug-lépéseket a fejlesztő a teszt-panelon igazolta, a pakkon 2026-12-21 óta fut.

---

## 1. Hardver-összefoglaló

| Láb | Szerep | Megjegyzés |
|---|---|---|
| PB6 / PB7 | I²C1 SCL / SDA → bq76940 @0x08 | 100 kHz; írás CRC-8-cal |
| PA15, PB3/4/5 | SPI1 CS, SCK/MISO/MOSI → W25Q16 (2 MiB) | napló + bq-paraméterek |
| PA9 / PA10 | USART1 TX / RX | konzol 115200 8N1 (§8) |
| PC14 | 5 V-rail engedély | kijelző + háttérvilágítás + RGB-LED a modulon |
| PB11 / PB12 / PB13 | TM1621 CS / WR / DATA | kijelző (HT1621-kompatibilis) |
| PB14 | touch kimenet (aktív alacsony) | ébresztő + modul-felismerés |
| PB15 | touch-IC tápja | mindig BE |
| PF1 / PB0 / PB8 | RGB-LED zöld / kék / piros (aktív alacsony) | az 5 V-railről |
| PC15 | Load_DEC (aktív alacsony) | ébresztő |
| PB1 | töltő a porton (OK2 optocsatoló, aktív magas) | ébresztő: csak a felfutó éle; rádugás és lehúzás kimérve |
| PB2 | P+ / töltőport-osztók és 3 panel-NTC engedélye | végig 0, így nem fogyasztanak |
| PB9 | CAN-jel (OK1 optocsatoló) | nem használt, analóg módban |
| PF0 | másodlagos cellavédelem tiltó vonala | csak bemenet, kimenetre állítani tilos |
| PA8 | Q15 (töltő-port visszatáplálás-védő FET) | áramfüggően kapcsol (§4.4) |

- A **3,3 V-ot a bq76940 REGOUT adja** a cellafüzérről: az MCU nem tudja kikapcsolni a saját
  tápját, ezért alvásban STOP módba megy (§6).
- A bq **ALERT lába a földre van kötve**: nincs megszakítás, a FW pollozik.
- A kijelző, a háttérvilágítás, az RGB-LED és a touch-szenzor egy **dugaszolható modulon** van.
- **Külön töltő-port** (C−) és kisütő-port (P−).
- **Hőmérők:** a bq TS2 (R173) és TS3 (R193) a panel hátoldalán ül. Alatta vannak a cellák, köztük ragasztóval, ezért a
  cellák melegedését **késve** mutatják. A késés nincs megmérve.

---

## 2. Működés dióhéjban

```
BOOT ─ config + bq-paraméterek betöltése ─ bq init (ADC, coulomb-counter, NTC, védelmi küszöbök)
     ─ napló "BOOT" (ha watchdog-reset volt: "WDG " + E13) ─ watchdog indul
ÉBREN (1 s-os ütem):
     mérés (cellák, pakk-V, áram, NTC) → hiba-kiértékelés → töltés/merítés állapotgép
     → SOC (coulomb + OCV) → FET-ek irányonként → napló-események → konzol-sor
     250 ms: Q15 (töltő-port FET) áramfüggően · 100 ms: kijelző/LED · folyamatosan: touch
     → 30 s tétlenség (|I| < 150 mA, nincs töltés/merítés/kijelző/érintés/UART-adapter) → ALVÁS
ALVÁS (STOP):
     a FET-ek nyitva maradnak (a bq hardveresen véd), kijelző/LED/5 V KI
     10 s-onként RTC-ébresztés: watchdog-frissítés, áram integrálása, nyugalmi logika
       (OCV-horgony, cella-egészség, nyugalmi balanszolás), hiba-kiértékelés
     teljes ébredés: érintés, Load_DEC, töltő rádugása, vagy |I| ≥ 150 mA
```

---

## 3. Mérés

| Mennyiség | Forrás | Megjegyzés |
|---|---|---|
| Cellafeszültség (13) | bq VCx | VC9 és VC14 rövidre zárva (13S a 15 csatornán) |
| Pakkfeszültség | bq BAT | |
| Áram | bq coulomb-counter (250 ms-os ablak) | shunt 1522 µΩ (kalibrálva); ±10 mA → 0; + = töltés |
| Hőmérséklet | bq TS1–TS3, külső 10 k NTC (Beta 3435) | TS1 nincs bekötve → „nincs NTC”; a legmelegebb érvényes számít |

16 bites regiszterek: HI–LO–HI olvasás (ennél a bq-változatnál a blokkolvasás hibás).
`bq_keepalive()` másodpercenként visszaírja az ADC_EN / TEMP_SEL / CC_EN biteket, ha elvesznének.

---

## 4. Védelem és FET-vezérlés

### 4.1 Rétegek

| Réteg | Töltés (felső) | Merítés (alsó) |
|---|---|---|
| FW normál határ | `chg_max_mv` **4200 mV** → töltés vége, „tele” | `dsg_min_mv` **3150 mV** terhelten, 3 s → kisütés KI |
| FW hiba | **4225 mV** (a 4200 és a bq OV fele) → E2 | ugyanaz → E1 |
| bq hardver (végső háló) | `cell_ov_mv` **4250 mV**, 1 s | `cell_uv_mv` **2900 mV**, 4 s |
| Áram (bq hardver) | — | OCD `ocd_ma` **35 A / 320 ms**, SCD `scd_ma` **70 A / 100 µs** |
| Áram (FW) | `chg_oc_ma` 8 A, 2 s → töltés 30 s-ig tiltva | — |
| Hőmérséklet (FW) | **0…45 °C** (leghidegebb / legmelegebb NTC) | **−20…60 °C** |
| Gyors melegedés (FW) | bármelyik NTC 10 percen belül ≥ 5 °C-ot emelkedik → töltés tiltva **nyugtázásig** (E18) | — |
| Cellamérés (FW) | < 1,0 V vagy > 4,5 V, 3 s → mindkét irány tiltva (E15) | ugyanaz |

A hőmérséklet-tiltások 5 °C-kal beljebb oldanak fel. Érvényes NTC nélkül nincs hőmérséklet-tiltás.

> Az OCD/SCD és a hőmérséklet-ablak a Samsung 50E adatlapjához és a Libre Solar FW-hez igazodik,
> lásd [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md).

### 4.2 Irányonkénti tiltás
- **Kisütés tiltva:** UV (bq vagy FW), OCD, SCD, > 60 °C, < −20 °C, bq-kommunikáció / XREADY,
  cellamérés-hiba, 3%-os SOC-lekapcsolás.
- **Töltés tiltva:** OV (bq vagy FW), töltési túláram, > 45 °C, **< 0 °C**, bq-kommunikáció / XREADY,
  cellamérés-hiba, gyors melegedés (E18), „tele”.
- UV-nál a töltés megengedett marad (különben a lemerült pakk nem lenne tölthető), OV-nál a kisütés.
- `fet_enable=0` → csak monitor mód: a FW nem nyúl a FET-ekhez.

### 4.3 Feloldás
- A FW kisütés-tiltás (UV, 3% SOC) **csak töltés kezdetekor** old fel (vagy ha a legkisebb nyugalmi
  cella ≥ 3500 mV, tehát nyilvánvalóan nem üres) → terhelés-levétel után nincs ki-be kapcsolgatás.
- FW OV: 100 mV-tal a küszöb alatt.
- A bq hardveres hibabitjeit (`SYS_STAT`) a FW szelektíven törli: XREADY/OVRD 3 s, **OCD/SCD 60 s**
  után (tartós zárlatnál ne érje 10 s-onként új áramlökés a FET-eket); UV/OV 10 s után, és csak ha a
  FW-retesz már elengedett.

**Nyugtázás:** a hibamenüben **3 gyors rövid érintés** (két érintés közt legfeljebb 0,8 s), vagy `q` a konzolon. 1 s-ig `E 0`
látszik, utána az, ami még fennáll. A napló `ACK ` eseményt kap.

| Hiba | Nyugtázásra |
|---|---|
| E18 gyors melegedés | törlődik, a töltés újraindulhat |
| E6 töltési túláram | azonnal törlődik |
| E3 túláram, E4 zárlat | a hibától számított 10 s után újrapróbálja (magától 60 s) |
| E10–E13 figyelmeztetések | törlődnek; új mérés újra jelezheti |
| „Tele” állapot | feloldja, ha egy cella sem érte el a `chg_max_mv`-t; nem számít új feltöltésnek |
| E1, E2, E5, E7, E8, E14, E15 | **nem törölhető**, amíg az ok fennáll |

### 4.4 Q15 — a töltő-port visszatáplálás-védelme
A Q15 kikapcsolva a body-diódáján csak töltés irányban vezet, ezért a pakk feszültsége nem jelenik
meg a töltő-csatlakozón. Töltés közben a diódán eső ~0,7 V melegít, ezért a FW bekapcsolja:
- **BE:** töltés engedélyezett ÉS töltőáram ≥ 500 mA két egymás utáni 250 ms-os mintán;
- **KI azonnal:** < 200 mA, töltés tiltva, bq-hiba, alvás előtt.
- ⚠️ A PA8-at folyamatosan bekapcsolni tilos (a pakkfeszültség kijön a töltő-portra — szikra-esemény
  2026-12-21).

---

## 5. Töltés, merítés, SOC, balanszolás

### 5.1 Töltés-állapotgép (`chg.c`)
| Állapot (konzol) | Jelentés | Kilépés |
|---|---|---|
| `IDLE` | nincs töltés | töltőáram > 150 mA 3 s-ig → `CHARGING` |
| `CHARGING` | töltés folyik | áram < `chg_end_ma` (250 mA) 30 s-ig, VAGY bármely cella ≥ 4200 mV |
| `TOPBAL` | töltés vége, de a teteje kiegyenlítetlen → balanszolás | eltérés ≤ 15 mV, 2 h, vagy merítés indul |
| `FULL` | tele, töltés tiltva | legnagyobb cella < 4200 − 250 = 3950 mV |

Merítés: kisütő áram > 150 mA 2 s-ig → `DISCHARGING`; 5 s alatta → vége.

### 5.2 SOC (töltöttség)
- **Coulomb-számlálás** a bq árammérésével: ébren **250 ms-onként** (a bq ennyi időnként ad új értéket),
  a ténylegesen eltelt idővel; alvásban 10 s-os lépés. 0…kapacitás között.
- **A feszültség a horgony:** bootkor, minden 30 perces nyugalom után és „tele” állapotban az
  átlagos cellafeszültségből (OCV-görbe) újraállítva. Terhelés alatt tehát nem esik be a SOC.
- **Kapacitás-tanulás:** két nyugalmi horgony között, ≥ 40% OCV-SOC változásnál
  kapacitás = |ΔQ| / ΔSOC (csak a jelenlegi 50–150%-án belül, ¼-es súllyal). Kiinduló érték
  `cap_mah` = **15000** (3 × 5000 mAh). A tanult értéket a FW a külső SPI-flash 0. szektorába menti
  (0x000800, §10.1), és újraindulás után onnan folytatja, ha a `cap_mah` 50–150%-án belül van.
- A SOC-t használja: kijelző, RGB-LED, 3%-os lekapcsolás, napló. A cellavédelem ettől független.

### 5.3 Balanszolás (a bq belső FET-jeivel, a FW választja ki a cellákat)
- **Töltés végén (`TOPBAL`):** cella > 3900 mV és cella − legkisebb > 15 mV; szakaszosan 10 s BE /
  5 s KI (melegedés ellen), legfeljebb 2 óráig.
- **Töltés közben (`CBAL`), csak kis áramnál:** a töltőáram 10 s-ig 1,5 A alatt van (1,8 A felett azonnal leáll); a cella
  > 3800 mV és > 30 mV-tal a legkisebb fölött; a legmagasabb cella még ≥ 50 mV-tal a töltési határ alatt; van érvényes
  NTC, és 40 °C alatt mér.
- **Nyugalomban:** 30 perc nyugalom után, ha az eltérés > 30 mV és a legnagyobb cella > **3800 mV**
  (a lapos OCV-szakasz alatt a feszültségkülönbség nem a töltöttség-különbséget mutatja);
  50 s BE / 10 s KI, 15 mV alatt vége, nyugalmi szakaszonként max. 8 h. **Alvás közben is megy.**
- **Hosszú balanszolás (`LBAL`):** ugyanez, de a kiegyenlítésig megy, akár napokig (legfeljebb 14 nap BE-idő). Magától a FW
  felírása utáni **1., 2., 5. és 10. befejezett feltöltés** után indul, azután csak kézzel: `W` indít, `w` leállít. Merítés
  vagy 40 °C felett szünetel. Új töltés az automatikusat törli, a kézit nem. Az újraindítást túléli, új build felírása nullázza.
- Fizikailag szomszédos cellák soha nem balanszolnak egyszerre (bq-szabály).

### 5.4 Cella-egészség (figyelmeztetés — a FET-eket nem bontja)
| Kód | Mit figyel | Mikor gyullad | Mikor alszik ki |
|---|---|---|---|
| E10 | nyugalmi cella-eltérés | ≥ 100 mV nyugalomban vagy a töltés végén | nyugalmi mérés < 70 mV |
| E11 | önkisülő cella | két nyugalmi mérés közt (≥ 6 h, ±5% SOC) egy nem balanszolt cella ≥ 15 mV-tal esett a többihez képest, 2× | a jó mérések visszaszámolják |
| E12 | nagy belső ellenállású cella | merítés elején (≥ 3 A, 3 s) a cella beesése ≥ 60 mV-tal nagyobb a mediánnál ÉS ≥ 2×, 3× egymás után | jó mérések visszaszámolják |
| E13 | watchdog-újraindulás volt | boot után, ha a watchdog indította újra | a következő töltés kezdetén |

---

## 6. Alvás, ébresztés, watchdog
- **Elalszik:** 30 s után, ha |I| < 150 mA, és nincs töltés, merítés, balanszolás a töltés végén,
  érintés, bekapcsolt kijelző vagy rákötött UART-adapter. **Rákötött adapterrel nem alszik el**, így a konzol és a
  naplózó végig használható.
- **Önpróba:** a boot utáni első elalvás előtt ébren kipróbálja az RTC-megszakítást. Ha nem jön meg, `SLP!` kerül a naplóba, és a
  FW ébren marad. Watchdog-újraindítás után a következő bootig szintén nem alszik. A `p` parancs `sleep:` sora mutatja.
- **Alvásban:** STOP mód; a FET-ek nyitva (a bq véd), a Q15 KI, a kijelző/LED/5 V KI, a touch-IC
  tápja BE. Az RTC 10 s-onként felébreszti (lásd §2).
- **Ébred:** érintés (PB14), Load_DEC (PC15), töltő rádugása (PB1), vagy ha az RTC-ébresztéskor |I| ≥ 150 mA.
- **Watchdog (IWDG):** ~26 s (21–35 s). Ébren a főciklus, alvásban az RTC-ébresztés frissíti.
  Ha az RTC nem indulna, a FW STOP helyett könnyű alvást használ (nincs reset-hurok).
  Processzorhibánál (HardFault) azonnal újraindul.

---

## 7. Kezelőfelület

### 7.1 Kijelző (TM1621, 3 számjegy: „1” + két számjegy, 0…199, és °C / E / % / V jelek)
- **Sötét alapból.** Érintésre bekapcsol a töltöttség-lappal; 10 s érintés nélkül kikapcsol.
- **Rövid érintés** (bekapcsolt kijelzőn): töltöttség (`%`) → pakkfeszültség (`V`, egész volt)
  → hőmérséklet (`°C`, a legmelegebb NTC) → …
  Nincs érvényes NTC: `0 °C E`.
- **Hosszú érintés (≥ 1,5 s): hibakód-menü** — `E` + szám. Rövid érintés a következő aktív kódra
  lapoz; hosszú érintés vagy 10 s után vissza az alap lapokra. Nincs hiba: `E 0`.
- Bekapcsoláskor a gyári sorrendet követi: 5 V BE → 5 ms → `LCD_OFF`+`SYS_DIS` → 90 ms → teljes init.

### 7.2 RGB-LED
| Állapot | LED |
|---|---|
| merítés, SOC > 75% | zöld |
| merítés, SOC > 40% | kék |
| merítés, SOC > 10% | piros |
| merítés, SOC ≤ 10% | piros villog |
| töltés végi balanszolás | kék villanás 0,3 s BE / 5 s KI |
| **túláram (OCD) miatti tiltás** | **piros: 3 gyors villanás (0,2 s BE / 0,2 s KI), majd 1 s szünet** — minden más jelzést felülír; a FW ébren marad, amíg tart (~60 s) |
| egyébként | KI |

### 7.3 Modul-felismerés
A FW másodpercenként a PB14-et röviden pull-down-ra, majd pull-up-ra állítja. Ha a láb lebeg
(pull-down mellett 0, pull-up mellett 1), nincs modul (3 egymás utáni mérés); ha a touch-IC hajtja,
van (2 mérés). Modul nélkül nincs kijelző, LED, touch, és az 5 V-rail KI marad. Napló: `MOD+` / `MOD-`.

---

## 8. UART-konzol

### 8.1 Bekötés
| BMS | USB-UART adapter (3,3 V TTL!) |
|---|---|
| PA9 (TX) | RX |
| PA10 (RX) | TX |
| GND | GND |

- 115200 baud, 8N1, sorvég CR LF.
- **Automatikus felismerés:** a PA10-en belső lehúzó van; az adapter nyugalmi TX-szintje (HIGH)
  2 s után bekapcsolja a konzolt (üdvözlő sor + súgó), 3 s LOW után kikapcsolja. Adapter nélkül
  a PA9 analóg módban van, a konzol nem fogyaszt.
- A konzolon **nem lehet** paramétert írni, naplót törölni vagy FET-et kapcsolni.
- ⚠️ Élő pakk mellett egyszerre csak egy USB-eszköz legyen a PC-n (ST-Link VAGY UART-adapter),
  különben földhurok alakulhat ki.

### 8.2 Parancsok (egy karakter, Enter nem kell)
| Billentyű | Funkció |
|---|---|
| `h` vagy `?` | súgó |
| `s` | teljes státusz: státuszsor + 13 cellafeszültség + TS1–3 + hibabitek + `SYS_STAT` + tényleges OCD/SCD |
| `p` | paraméterek: bq-blokk (SPI-flash) + belső config |
| `l` | a teljes napló kiolvasása (bármely billentyű megállítja) |
| `c` | 1 s-os státuszsor ki/be |
| `B` | cellánként hány másodpercig ment a balanszolás a boot óta, és hány feltöltés volt a felírás óta |
| `W` / `w` | hosszú balanszolás kézi indítása / leállítása (§5.3) |
| `q` | hibák nyugtázása (§4.3) |

### 8.3 Státuszsor (1 s-onként)
```
V=51142 I=0 SOC=78 SOCv=78 Q=11700/15000 Tmax=2664 E=0 DSG=1 CHG=1 chg=IDLE Q15=0 bal=0x00000000 MOD=1 rest=420
```
| Mező | Jelentés |
|---|---|
| `V` | pakkfeszültség, mV |
| `I` | áram, mA (+ töltés, − merítés) |
| `SOC` | töltöttség % (coulomb + OCV) |
| `SOCv` | csak feszültségből számolt % (összehasonlításhoz) |
| `Q` | becsült benne lévő töltés / kapacitás, mAh |
| `Tmax` | legmelegebb NTC, 0,01 °C (`--` = nincs érvényes) |
| `E` | a legsúlyosabb aktív hibakód (§9), 0 = nincs |
| `DSG` / `CHG` | a bq kisütő / töltő FET-engedélye |
| `chg` | töltés-állapot: `IDLE`, `CHARGING`, `TOPBAL`, `FULL` |
| `DISCHARGING` | merítés folyik (csak ha igen) |
| `Q15` | töltő-port FET |
| `bal` | balanszolt cellák (bq VC-bitmaszk) |
| `MOD` | kijelző-modul bent |
| `rest` | folyamatos nyugalom, s |
| `RBAL` | nyugalmi balanszolás folyik (csak ha igen) |
| `LBAL=AUTO` / `LBAL=MANUAL` | hosszú balanszolás van érvényben |
| `CBAL` | töltés közbeni balanszolás folyik |

### 8.4 Azonnali esemény-sorok
Az érték-események (`IMB=`, `RBL+`, `RBL-`, `LBL+`, `LBL-`, `TOP=`, `SAG=`, `DRF=`, `DTC=`, `CAP=`) megjelenésükkor **azonnal**
kiíródnak a konzolra, a 13 cellafeszültséggel együtt:
```
# RBL+mV=34  cells mV: 3964 3959 3972 3973 3981 4090 4087 4089 4084 4090 4089 4093 4096
```

### 8.5 Naplókiírás (`l`)
`seq,ts,típus,adat` soronként; `seq` = szektor-sorszám, `ts` = üzemidő a boot óta, s (alvással együtt).
```
12,3605,EV,CHG+
12,3605,SNAP,V=50120,I=4980,c=3850/3851/.../3849,SOC=62,T=2550,lvl=0,stat=00
12,5400,VAL,IMB=cell=7,mV=12
12,5400,VAL,CAP=mAh=14820
```

### 8.6 PC-oldali eszközök (a fő projektben, nem része a repónak)
- **`tools/bms_log.cmd`** — dupla kattintással indul: COM3, 1 s-os státuszsorok + 5 s-onként `s`
  (teljes cellatérkép). Két fájl a `_work/logs/` mappában: `bms_<idő>_status.log` (minden sor
  időbélyeggel) és `bms_<idő>_cells.csv` (13 cella, min/max/eltérés, TS1–3, V/I/SOC/E, terhelés).
- A `bms_log.cmd` ablakában a leütött billentyű azonnal a BMS-nek megy (`h` = súgó).
- **`tools/bms_log_merit.cmd`** — ugyanez + Atorch DL24P műterhelés BLE-n: alapból 30 percenként
  5 percig 2 A. Határok: **max 3 A és max 160 W** (az áram = min(kért, 3 A, 160 W / pakk-V));
  azonnal KI, ha bármely cella < 3300 mV, E-kód ≠ 0, DSG=0, 10 s-ig nincs BMS-adat, vagy a program
  leáll. A DL24 cutoff = 13 × 3,3 V − 0,5 V. A DL24 USB-kábelét ki kell húzni (BLE csak így fogad
  parancsot). Paraméterek: `--load-a`, `--load-on`, `--load-every`, `--cell-min`, `--port`.
- **`_work/flashlog_decode.py`** — SPI-flash dump dekódolása; a custom-formátumot automatikusan
  felismeri (szektorfejléc `A5 5A`): bq-blokk, tanult kapacitás, 39 B pillanatképek →
  `flashlog_custom_snap.csv`, 4/8 B események → `flashlog_custom_events.csv`. `--gyari` = gyári FW napló.

---

## 9. Hibakódok

Több aktív hiba esetén a kijelző és az `E=` mező a legsúlyosabbat mutatja (a táblázat sorrendje);
a hibakód-menüben mind lapozható.

| Kód | Név | Forrás | Hatás | Megszűnik |
|---|---|---|---|---|
| E4 | zárlat (SCD) | bq hardver, 70 A / 100 µs | a bq bontja a kisütést | bq-hibabit törlése 60 s után |
| E3 | kisütési túláram (OCD) | bq hardver, 35 A / 320 ms | a bq bontja a kisütést; **piros LED: 3 gyors villanás + szünet** | 60 s után |
| E5 | túlmelegedés | legmelegebb NTC > 45 °C (töltés) / > 60 °C (kisütés) | > 45 °C: töltés tiltva; > 60 °C: mindkét irány | 5 °C-kal a határ alatt |
| E18 | gyors melegedés töltés közben | bármelyik NTC 10 percen belül ≥ 5 °C-ot emelkedik | töltés tiltva | **csak nyugtázásra** (§4.3) |
| E7 | bq hiba | nem válaszol, vagy XREADY (belső hiba) | mindkét irány tiltva | XREADY 3 s után törölve; kommunikáció helyreáll |
| E15 | cellamérés-hiba | egy cella < 1,0 V vagy > 4,5 V 3 s-ig (szakadt érzékelő-vezeték?) | mindkét irány tiltva | hihető értékek |
| E14 | túl hideg | leghidegebb NTC < 0 °C (töltés) / < −20 °C (kisütés) | < 0 °C: töltés tiltva; < −20 °C: kisütés is | 5 °C-kal a határ felett |
| E2 | cella-túlfeszültség | bq OV (4250 mV) vagy FW (4225 mV) | töltés tiltva | 100 mV-tal alatta |
| E1 | cella-alulfeszültség | bq UV (2900 mV) vagy FW (3150 mV terhelten, 3 s) | kisütés tiltva | töltés kezdetén (vagy nyugalmi cella ≥ 3500 mV) |
| E6 | töltési túláram | töltőáram > 8 A 2 s-ig | töltés 30 s-ig tiltva | 30 s után újrapróbál |
| E8 | lemerült (SOC-lekapcsolás) | SOC ≤ 3% merítés közben 5 s-ig | kisütés tiltva | töltés kezdetén |
| E12 | gyenge cella | §5.4 | csak figyelmeztetés | §5.4 |
| E11 | önkisülő cella | §5.4 | csak figyelmeztetés | §5.4 |
| E10 | cella-eltérés | §5.4 | csak figyelmeztetés | §5.4 |
| E9 | pakkfeszültség figyelmeztetés | < 39,0 V vagy > 54,8 V | csak figyelmeztetés | a tartományba visszatérve |
| E13 | watchdog-újraindulás volt | boot | csak figyelmeztetés | következő töltés kezdete |

A hibakód-lista **javaslat**, a végleges kiosztás átnézése folyamatban.
A 4200 mV-os töltés-határ elérése **nem hiba**, hanem a normál „tele” állapot.

---

## 10. Napló (külső SPI-flash, W25Q16)

### 10.1 Elrendezés
| Terület | Tartalom |
|---|---|
| 0. szektor (0x000000, 4 KB) | bq-paraméter blokk (§11.1), 0x000100–0x0007FF: a hosszú balanszolás számlálója, 0x000800-tól a tanult kapacitás (256 × 8 B rés: `cap` u32 + `~cap` u32; az utolsó érvényes rés számít; teli réssor után a szektor törlődik, a bq-blokk és a kapacitás újraíródik) |
| 1. szektortól | körpuffer-napló; teli szektor után a legrégebbi törlődik |

Szektorfejléc: `magic(2) + seq(4, LE)`. Rekord: `AA 55 | ts(4, LE) | len(1) | payload(len) | csum(1)`,
ahol `csum` = az `AA`-tól a payload végéig a bájtok összege mod 256. **A rekord típusát a hossza
azonosítja**, nem típusbájt.

### 10.2 Rekordtípusok
| Hossz | Típus | Tartalom |
|---|---|---|
| 4 B | esemény | ASCII: `BOOT`, `WDG `, `CHG+`, `CHG-`, `DSG+`, `DSG-`, `CUT `, `MOD+`, `MOD-`, `ACK ` (nyugtázás), `SLP!` (sikertelen alvás-önpróba) |
| 8 B | érték | 4 ASCII tag + int32 LE (lásd lent) |
| 39 B | pillanatkép | lásd lent |

**Érték-rekordok (8 B):**
| Tag | Érték |
|---|---|
| `IMB=` | nyugalmi eltérés: `(legkisebb cella indexe << 16) | mV` |
| `DRF=` | cella-eltolódás: `(cella << 16) | esés mV` |
| `SAG=` | merítés eleji beesés: `(legjobban eső cella << 16) | többlet a mediánhoz mV` |
| `TOP=` | töltés végi eltérés, mV |
| `RBL+` / `RBL-` | nyugalmi balanszolás eleje / vége, eltérés mV |
| `LBL+` / `LBL-` | hosszú balanszolás eleje / vége, eltérés mV |
| `DTC=` | E18: `(NTC indexe << 16) | emelkedés 0,01 °C` |
| `CAP=` | megtanult kapacitás, mAh |

A cellaindex 0-tól számol (a konzol 1-től írja ki).

> A FW konzolkimenete angol nyelvű (pl. `CHARGING` = töltés, `FULL` = tele,
> `DISCHARGING` = merítés, `IDLE` = nyugalom, `cell` = cella).

**Pillanatkép (39 B, little-endian):**
| Offset | Méret | Mező |
|---|---|---|
| 0 | 4 | pakkfeszültség, mV (int32) |
| 4 | 4 | áram, mA (int32, + = töltés) |
| 8 | 26 | 13 × cellafeszültség, mV (int16) |
| 34 | 1 | SOC % (int8, −1 = ismeretlen) |
| 35 | 2 | legmelegebb NTC, 0,01 °C (int16; 0x7FFF = nincs) |
| 37 | 1 | hibaszint (0 OK, 1 figyelmeztetés, 2 hiba, 3 kritikus) |
| 38 | 1 | bq `SYS_STAT` (0xFF = bq nem elérhető) |

**Mikor ír a FW pillanatképet (teljes cellatérkép):** töltés eleje/vége, merítés eleje (5 × 1 s) és
vége, **15 A** felett 1 s-onként, lekapcsolás előtt, a töltés végi balanszolás végén (`TOP=` mellett),
nyugalmi méréskor (`IMB=` mellett), a nyugalmi balanszolás elején és végén (`RBL+`/`RBL-` mellett),
alvásban opcionálisan `sleep_log_s`-enként. Részletes táblázat: [TESZTTERV.md](TESZTTERV.md).

---

## 11. Paraméterek

### 11.1 bq-blokk — SPI-flash 0. szektor (magic `BQP1`, v6, 76 B, CRC32)
Érvénytelen vagy régi blokk esetén a FW az alapértékeket írja ki; tartományon kívüli mező → alapérték.

| Mező | Alap | Tartomány | Jelentés |
|---|---|---|---|
| `cell_ov_mv` / `ov_delay_s` | 4250 / 1 | 3600–4300 / 1–8 | bq hardveres cella-OV |
| `cell_uv_mv` / `uv_delay_s` | 2900 / 4 | 2000–3100 / 1–16 | bq hardveres cella-UV |
| `chg_max_mv` | 4200 | 3600–4250, ≤ OV − 30 | FW töltés-határ („tele”); a töltés vége kis áramú, a töltő lekapcsolása után a balanszoló egyenlít ki |
| `dsg_min_mv` | 3150 | 2800–3600, ≥ UV + 100 | FW kisütés-határ (terhelten, 3 s) |
| `ocd_ma` / `scd_ma` | 35000 / 70000 | | bq OCD (320 ms) / SCD (100 µs), a shunthoz kerekítve |
| `chg_oc_ma` | 8000 | 0–100000 | FW töltési túláram (0 = ki) |
| `chg_end_ma` | 250 | 50–5000 | töltés-vége áram (a flashben talált régi 500-as alapértéket a FW 250-nek veszi) |
| `bal_enable` / `bal_min_mv` / `bal_delta_mv` | 1 / 3900 / 15 | | töltés végi balanszolás |
| `bal_on_s` / `bal_off_s` | 10 / 5 | | szakaszos töltés végi balansz |
| `dsg_cut_soc` | 3 | 0–20 | SOC-lekapcsolás, % |

### 11.2 Belső config — MCU flash (magic `SOL1`, v6)
| Név | Alap | Jelentés |
|---|---|---|
| `pack_uv_mv` / `pack_ov_mv` | 39000 / 54800 | pakkfeszültség-figyelmeztetés (E9) |
| `rsense_uohm` | 1522 | shunt, µΩ (kalibrálva DL24P-vel) |
| `ot_degx10` | 600 | túlhő, 0,1 °C |
| `log_hi_ma` | 15000 | e fölött 1 s-os pillanatkép merítéskor |
| `sleep_i_ma` | 150 | e alatt tétlen / nyugalom |
| `awake_to_s` | 30 | tétlenség az elalvásig, s |
| `sleep_log_s` | 0 | alvás közbeni pillanatkép, s (0 = nincs) |
| `ntc_beta` / `ntc_r25` / `ntc_pullup` / `ntc_vbias` | 3435 / 10000 / 10000 / 3300 | NTC-modell |
| `fet_enable` | 1 | 0 = csak monitor |
| `disp_to_s` | 10 | kijelző-időtúllépés, s |
| `mod_detect` | 1 | kijelző-modul felismerés |
| `cap_mah` | 15000 | kiinduló kapacitás (13S3P × 5000 mAh) |
| `rest_s` | 1800 | nyugalom az OCV-horgonyig / balanszig / egészség-mérésig, s |
| `rbal_en` / `rbal_dmv` / `rbal_min_mv` | 1 / 30 / 3800 | nyugalmi balanszolás |
| `imb_warn_mv` / `drift_mv` / `sag_warn_mv` | 100 / 15 / 60 | E10 / E11 / E12 küszöb |

A paraméterek újrafordítással módosíthatók, a konzolon nem írhatók.

---

## 12. Fordítás és flashelés
```
cd bms_custom
make                      # CubeCLT arm-none-eabi-gcc → build/bms_custom.hex
STM32_Programmer_CLI -c port=SWD mode=UR -w build/bms_custom.hex -v -rst
```
- Az első flash előtt az eredeti MCU RDP-feloldása (`-ob RDP=0xAA`) **véglegesen törli a gyári FW-t**.
- A bq-blokk verzióváltásakor (most v6) az első boot felülírja a 0. szektort az új alapértékekkel
  (a tanult kapacitás megmarad: a FW a törlés után visszaírja).

## 13. Ismert korlátok
- Érvényes NTC nélkül nincs hőmérséklet-tiltás (hidegtöltés-védelem sem).
- Az NTC-k a cellák melegedését késve látják (§1). Az E18 küszöbe 5 A-es töltésnél nincs kimérve.
- Az OCD 35 A / 320 ms; a 50E 3P folyamatos tűrése ~29 A, a 29–35 A közti tartós terhelést a FW
  nem korlátozza.
- Alvásban a coulomb-számlálás 10 s-onként egy mintát vesz (ott |I| < 150 mA).
- Az OCV-görbe általános 21700-as görbe, nincs a 50E-re mérve.
- A STOP-áram nincs megmérve (az akkura hegesztett BMS-en nem mérünk).
Részletek és javasolt sorrend: [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md).
