# bms_custom — összevetés a letöltött referencia-firmware-ekkel

Átnézve 2026-12-22. Cél: hogyan kezelik a többiek az akkut, és hol viselkedik a bms_custom
**másképp úgy, hogy az nem a mi panelunk sajátossága** (tehát érdemes lehet átvenni).

## Átnézett források (a fejlesztő gépén, a repónak nem része)

| Forrás | Mi ez | Mennyire „kész BMS” |
|---|---|---|
| `ref_fw/bms-firmware`, `ref_fw/BMS_Software` (azonos) | Libre Solar BMS FW (Zephyr), alkalmazás + állapotgép + SOC | teljes BMS-policy |
| `ref_libresolar_bq769x0/bq769x0.c` | Libre Solar bq769x0 driver (Zephyr) | driver + hibakezelés + balansz |
| `ref_fw/bq769x0-arduino-library` | Libre Solar régi Arduino-könyvtár (M. Jäger) | driver + egyszerű policy |
| `ref_fw/BMS/firmware/SparkFun_bq769x0` | SparkFun példa (N. Seidle) | csak mérés-példa |
| `ref_fw/BMS-bq76940`, `ref_fw/BMS/HansMaulwurf` | német AVR-könyvtár (bq76940) | driver + balansz-ötletek |
| `ref_fw/bms-stm32-bq76940` | csak README/kapcsolás (LibreSolar 48V lap) | — |

A pakk: **13S3P Samsung INR21700-50E** (5000 mAh/cella → **15 Ah** a pakk). A cella-adatok
alább a Samsung 50E adatlap szerint, emlékezetből — **a pontos számokat az adatlapon ellenőrizd**:
4,20 V töltés, 2,50 V kisütés-vég, töltés 0,3C (1,47 A) szabványos / 1C (4,9 A) max,
**max. folyamatos kisütés 9,8 A/cella**, töltés **0…45 °C**, kisütés **−20…60 °C**.
Pakkra (3P): 15 Ah, max. ~29 A folyamatos kisütés, max. ~14,7 A töltés.

---

## 1. Ahol a bms_custom eltér — ÉS érdemes lehet változtatni

### 1.1 ⚠️ Nincs hidegtöltés-tiltás (és nincs hideg/meleg ablak irányonként)
- **Referenciák:** Libre Solar: töltés **0…45 °C**, kisütés **−20…45 °C**, 5 °C hiszterézissel,
  irányonként külön hibabittel (`CHG_UNDERTEMP`, `CHG_OVERTEMP`, `DIS_UNDERTEMP`, `DIS_OVERTEMP`).
  Az Arduino-könyvtár is külön min/max töltési és kisütési hőfokot vár.
- **bms_custom:** egyetlen túlhő-küszöb (60 °C), az mindkét irányt tiltja; **alsó határ nincs**.
- **Kockázat:** 0 °C alatti töltés lítiumot választ ki az anódon (maradandó kapacitásvesztés,
  rosszabb esetben belső zárlat). Télen tárolt rolleren ez valós eset.
- **Javaslat (50E-re):** töltés 0…45 °C, kisütés −20…60 °C, 5 °C hiszterézis; a „melegebb”
  feltételhez a legmelegebb, a „hidegebb” feltételhez a **leghidegebb** érvényes NTC.

### 1.2 ⚠️ A túláram-küszöb a cellák tűrése fölött van
- **Referencia:** Libre Solar alapból OCD = **1C** (320 ms), SCD = 2×OCD (200 µs), töltési OC = 1C.
- **bms_custom:** OCD **40 A**, SCD **100 A**, töltési OC 8 A.
- **50E 3P:** max. ~29 A folyamatos (9,8 A × 3). A 40 A tartósan a cellák határa fölött van
  (a pakk „35 A”-es címkéje rövid csúcsra utalhat).
- **Javaslat:** OCD 30–35 A (a bq OCD-késleltetéssel), SCD 60–70 A. A töltési 8 A rendben van
  (≈0,5C).

### 1.3 Coulomb-számlálás: a bms_custom csak minden 4. mintát használja
- **Referenciák:** a bq 250 ms-onként ad új CC-értéket; a Libre Solar a `CC_READY` jelzésre
  olvas, az Arduino-könyvtár szerint „legalább 250 ms-onként hívd, különben rossz a coulomb-számlálás”.
- **bms_custom:** 1 s-onként egy mintát vesz és ×1 s-mal integrál (alvásban 10 s-onként egyet).
  Egyenletes terhelésnél ez átlagosan jó, de **ütemesen pulzáló terhelésnél** (motorvezérlő,
  gyorsítás–fékezés) a hiba nagy lehet. Az OCV-horgony nyugalomban ezt visszahúzza, de menet
  közben eltérhet.
- **Javaslat:** a már meglévő 250 ms-os ütemben (Q15-tick) olvasni és integrálni, vagy a
  `SYS_STAT.CC_READY` bitet figyelni.

### 1.4 Hiba-újrapróbálás: zárlat után túl gyorsan próbál újra
- **Referenciák:** SCD és OCD törlése **60 s**-onként, XREADY 3 s, OVRD 10 s; UV csak ha a
  legkisebb cella > `uv_reset`, OV csak ha a legnagyobb < `ov_reset`.
- **bms_custom:** OCD/SCD **10 s** után; UV/OV 10 s után, ha a soft retesz elengedett.
- **Kockázat:** tartós zárlatnál 10 s-onként újabb zárlati áramlökés a FET-eken.
- **Javaslat:** SCD 60 s, OCD 30–60 s; esetleg ismételt trip esetén növekvő várakozás.

### 1.5 Nyugalmi balanszolás küszöbei
- **Libre Solar:** 30 perc nyugalom (|I| < 0,1 A), különbség > **10 mV**, legnagyobb cella
  > **3,8 V** (NMC), másodpercenként újraválaszt, nincs BE/KI-szakasz.
- **HansMaulwurf:** csak a töltés vége felé; ha egy cella eléri a töltés-vég feszültséget, a CHG-t
  bontja és a többit balanszolja (a bms_custom `chg_max_mv` + `TOPBAL` ugyanezt csinálja).
- **bms_custom:** 30 perc, különbség > **30 mV**, legnagyobb cella > **3,5 V**, 50 s BE / 10 s KI.
- **Megfontolandó:** közepes töltöttségnél (3,5–3,8 V) az OCV-görbe lapos, ott a
  feszültség-különbség inkább kapacitás-különbséget mutat, mint töltöttség-különbséget. Ilyenkor
  a balanszolás „rossz irányba” is egyenlíthet. A referenciák ezért 3,8 V felett balanszolnak.
  → Javaslat: `rbal_min_mv` 3800 mV-ra emelése (a töltés-végi `TOPBAL` marad a fő eszköz).

### 1.6 OCV→SOC görbe
- **Libre Solar NMC:** 50% ≈ **3,84 V**, 20% ≈ 3,73 V, 10% ≈ 3,68 V.
- **bms_custom:** 50% ≈ **3,72 V**, 20% ≈ 3,55 V, 10% ≈ 3,45 V (általános 21700-as görbe).
- A 50E nagy energiasűrűségű cella, a középső feszültsége alacsonyabb a klasszikus NMC-nél →
  a bms_custom görbéje valószínűleg közelebb van, de **nincs a 50E-re mérve**.
- **Javaslat:** egy lassú (0,2C ≈ 3 A, DL24P) teljes merítés közbeni pihentetett pontokból
  saját görbe; a naplóban az `IMB=`/pillanatkép rekordok ehhez adatot adnak.

### 1.7 Cellamérés-hihetőség (szakadt balansz-vezeték)
- **Referenciák:** az Arduino-könyvtár az 500 mV alatti cellát „nem bekötöttnek” veszi; a Libre
  Solarban van `OPEN_WIRE` és `CELL_FAILURE` hibabit (mindkét irányt tiltja).
- **bms_custom:** a 0 alatti olvasást hagyja ki; egy szakadt érzékelővezeték valószínűtlen
  értéket (pl. 0,3 V vagy 4,8 V) adhat, ami UV/OV-t vált ki, de **külön hibaként nem jelenik meg**.
- **Javaslat:** < 1,0 V vagy > 4,5 V cella → „mérési hiba” kód, mindkét irány tiltva.

### 1.8 bq belső (chip) hőmérséklet
- **Libre Solar:** `INT_OVERTEMP` hibabit (mindkét irányt tiltja).
- **bms_custom:** a TS-csatornák a külső NTC-ket mérik (TEMP_SEL=1), a chip-hőfokot nem.
  Mivel a töltéskori melegedés nyitott kérdés, a panel-hőfok figyelése hasznos lehet
  (pl. időnként TEMP_SEL=0-val kiolvasni). Alacsony prioritás.

---

## 2. Ahol eltér, de a mi panelunk miatt NEM kell változtatni

| Téma | Referencia | bms_custom | Miért rendben |
|---|---|---|---|
| ALERT-megszakítás | ALERT-IRQ-ra olvas (CC_READY + hibák) | pollozás 1 s / 250 ms | a mi panelunkon az ALERT a GND-re van kötve |
| I²C cím + CRC | automatikus felismerés (0x08/0x18, CRC be/ki) | fix 0x08, CRC-s írás | a mi bq-nk ismert, igazolt |
| SHIP mód (mély kikapcsolás) | `shutdown()` → bq SHIP | nincs | az MCU a bq REGOUT-ról él; SHIP után csak a TS1 BOOT-impulzus éleszti, ami nincs kivezetve |
| „Ideális dióda” vezérlés | ha a CHG FET tiltva, de kisütő áram folyik (>0,5 A), a CHG FET-et bekapcsolja, hogy ne a body-diódán menjen; fordítva ugyanígy | nincs | a mi pakkunkon **külön töltő-port** van (C−), a kisütő áram nem megy át a CHG FET-en. **Ellenőrizendő** visszatápláló (regeneratív) fékezésnél a P− porton |
| 16 bites olvasás | blokkolvasás | HI–LO–HI | a mi bq-nk blokkolvasása hibás (bench-lelet) |

## 3. Ahol a bms_custom többet tud a referenciáknál

- Kétrétegű cellahatár (FW 4200/3150 mV, bq 4250/2900 mV; 2026-12-23-ig FW 4150, bq 4200); a referenciák a
  töltés-határt 4,20 V-ra teszik — ez 2026-12-23 óta egyezik.
- Coulomb-számlálás **OCV-horgonnyal nyugalomban** és kapacitás-tanulással (a Libre Solar csak
  bootkor állít OCV-ből).
- Cella-egészség figyelés: önkisülő cella (E11), nagy belső ellenállású cella (E12), nyugalmi
  eltérés (E10) — a referenciákban nincs ilyen.
- Watchdog alvás közben is; esemény- és értéknapló a külső flashen.

## 4. Beépítés állapota (2026-12-22 18:02-es build, user jóváhagyásával)
| Pont | Állapot |
|---|---|
| 1.1 Hőfokablak irányonként + hidegtöltés-tiltás | ✅ töltés 0…45 °C, kisütés −20…60 °C, 5 °C hiszterézis; E5 / E14 |
| 1.2 OCD/SCD a 50E-hez | ✅ OCD 35 A / 320 ms (korábban 40 A / 80 ms), SCD 70 A / 100 µs; bq-blokk v5. OCD-tiltás alatt piros LED (3 gyors villanás + szünet) |
| 1.3 250 ms-os coulomb-integrálás | ✅ a 250 ms-os ütemben, a ténylegesen eltelt idővel |
| 1.4 Lassabb SCD/OCD-újrapróbálás | ✅ 60 s |
| 1.7 Cellamérés-hihetőség | ✅ < 1,0 V vagy > 4,5 V 3 s-ig → E15, mindkét irány tiltva |
| 1.5 `rbal_min_mv` 3800 | ✅ 3800 mV (user döntés, 18:08-as build) |
| 1.6 Saját OCV-görbe a 50E-re | ⏳ mérés kell (lassú merítés pihentetett pontokkal) |
| 1.8 bq chip-hőfok | ⏳ alacsony prioritás |
