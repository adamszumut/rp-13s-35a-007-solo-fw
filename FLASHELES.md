# Felírás (flashelés) az RP-13S-35A-007 V1.1 BMS-re

> ⚠️ **Olvasd végig, mielőtt bármit csinálsz.**
> - Az első felírás **véglegesen és visszavonhatatlanul törli a gyári firmware-t** (az MCU
>   olvasásvédett, a gyári FW-ről mentés nem készíthető). Utána az akku csak ezzel a FW-vel
>   működik; a gyári funkciók (pl. a roller CAN-kézfogása) megszűnnek.
> - A panelen **> 48 V DC** és nagy áram van. Zárlat tüzet okozhat. Szigetelt szerszám, rendes
>   (forrasztott vagy krimpelt) bekötés; csipeszes, ráhelyezéses érintkezés tilos.
> - A leírt lépéseket a szerző egy kiszerelt teszt-panelon igazolta, és a saját akkuján
>   használja. Saját felelősségre.

## 1. Mi kell
| Eszköz | Megjegyzés |
|---|---|
| ST-Link V2 (eredeti vagy klón) | SWD |
| STM32CubeProgrammer (CLI: `STM32_Programmer_CLI`) | önállóan vagy az STM32CubeCLT része |
| A firmware | `bms_custom.hex` a GitHub Release-ből, vagy saját fordítás (`make`, STM32CubeCLT / arm-none-eabi-gcc) |
| USB–UART adapter, **3,3 V-os** (opcionális) | a konzolhoz (§5) |

## 2. A panel csatlakozói

### 2.1 J2 — SWD (5 lyuk, az MCU mellett)
![J2 és J1 a nyákon](docs/img/j2_j1_swd_i2c.jpg)

Az 1-es láb a négyzetes pad (a fotón alul). Ellenőrzés: ébren lévő akkunál J2/1–J2/2 ≈ 3,3 V.

| J2 | Jel | MCU-láb (LQFP48) | ST-Link |
|---|---|---|---|
| 1 | VBAT (I/O-referencia) | 1 | VTref / 3,3 V — lásd lent |
| 2 | GND | — | GND |
| 3 | NRST | 7 | NRST (RST) |
| 4 | SWCLK | 37 (PA14) | SWCLK |
| 5 | SWDIO | 34 (PA13) | SWDIO |

- **Akkura szerelt panelen** az MCU a bq76940 REGOUT-járól kap 3,3 V-ot. Ilyenkor az ST-Link
  **3,3 V-os kimenetét NE kösd rá** a J2/1-re (két táp ütközne). Eredeti ST-Linknél a J2/1 a
  VTref bemenetre mehet; klón ST-Link V2-nél (nincs VTref) hagyd a J2/1-et bekötetlenül.
- **Akku nélküli, kiszerelt panelen** (próbapad): az ST-Link 3,3 V-ja a J2/1-en át megtáplálja
  az MCU-t (a bq ilyenkor nem működik — ez csak felíráshoz/teszthez jó).
- **Élő akku mellett egyszerre csak egy USB-eszköz** legyen a PC-n (ST-Link VAGY UART-adapter),
  különben földhurok alakulhat ki.

### 2.2 J1 — I²C (3 láb, csak diagnosztika)
J1/1 = SDA, J1/2 = SCL, J1/3 = GND (bq76940 + gyorsulásmérő busza). A felíráshoz nem kell.

### 2.3 Kommunikációs csatlakozó (a P+ mellett, szitázás szerint fentről lefelé)
| Szitázás | Szerep | A bms_custom használja? |
|---|---|---|
| GPS_VCC / GPS_GND | külső modul tápja | nem |
| CAN_L ×2 / CAN_H ×2 | CAN-busz (gyári roller-kommunikáció) | nem |
| RX / TX | külső modul soros vonala | nem (a konzol NEM itt van, lásd §5) |
| GPS_EN | külső modul engedélyezése | nem |
| **Load_DEC** | terhelés-érzékelés („sense”), aktív alacsony | **igen: ébresztő** (PC15) |
| Chg_Com | töltő-kommunikáció | nem |

> A lábkiosztás a nyák szitázásából származik; bekötés előtt mérővel ellenőrizd.

### 2.4 Teljesítmény- és cellacsatlakozók
| Jelölés | Szerep |
|---|---|
| B− | a pakk mínusza (vastag) |
| B0 … B13 | cellacsapok (13S; a bq VC9 és VC14 csatornája rövidre zárva) |
| B+ | a pakk pluszja |
| P− | kisütő kimenet (motor) |
| C− | külön töltő-port |

**Bekötési sorrend** (panel cseréjénél): 1. B−, 2. cellacsapok **alulról felfelé** (B0 → B13),
3. B+. A töltőt csak ezután csatlakoztasd.

## 2.5 Webes felírás (böngészőből)
**https://adamszumut.github.io/rp-13s-35a-007-custom-fw/** — asztali Chrome vagy Edge, ST-Link V2
(eredeti vagy klón), WebUSB. A forrás a repó `docs/` mappájában van (`index.html`, `flasher.js`; az
ST-Link USB-réteg a webstlink projektből, MIT-licenc: `docs/lib/LICENSE-webstlink.txt`).

Mit csinál:
1. Csatlakozás **reset alatt** (NRST + szoftveres reset, mert sok klón RST lába nem éri el az NRST-t),
   a mag megállítása a reset-vektoron, és `DBG_STOP` beállítása, hogy az alvó FW se bontsa a kapcsolatot.
2. Az MCU felismerése a CPUID-ból: Cortex-M0 → STM32F07x (0x448), Cortex-M4 → STM32L43x (0x435);
   az azonosító (DEV_ID) ellenőrzése. Más chippel megáll.
3. Ha olvasásvédett (RDP 1): külön lépés, csak a `TORLES` / `ERASE` szó beírása után —
   F0-n az option byte-ok törlése és visszaírása RDP=0xAA-val (a USER/DATA/WRP értékek megmaradnak),
   L4-en az `OPTR` RDP-bájtjának átírása; utána option byte újratöltés, ami a flasht teljesen törli.
4. Felírás: csak a firmware által lefedett 2 KB-os lapok törlése (a 0x0801F000 fölötti belső
   config-lapok megmaradnak), írás egy kis SRAM-programmal (F0: félszavas, L4: dupla szavas),
   ellenőrzés visszaolvasással, végül reset.

| Ág | Állapot |
|---|---|
| Frissítés, STM32L43x | **igazolva** a pakk paneljén (2026-12-23) |
| Frissítés, STM32F07x | megírva, panelon még nem próbálva (parancssorból igazolt, 2026-12-25) |
| Gyári FW törlése, mindkét MCU | megírva, panelon még nem próbálva — első felíráshoz egyelőre a §3 a biztos út |

Hibakeresés:
- **Az ST-Link nem jelenik meg a választóban:** Windowson WinUSB-meghajtó kell (az ST saját
  meghajtója ilyen; klónnál Zadig). Más program (CubeProgrammer) ne használja közben.
- **`The MCU does not answer memory reads`:** a FW alszik, vagy az NRST nincs bekötve. Érintsd meg
  a kijelzőt, és pár másodpercen belül csatlakozz újra.
- **`Unexpected DEV_ID` / `Unsupported core`:** nem ismert chip, az oldal nem ír rá.

## 3. Első felírás (a gyári FW törlése)
1. Kösd be az ST-Linket a J2-re (§2.1). Az akku legyen ébren (pl. érintsd meg a kijelzőt).
2. Ellenőrizd a kapcsolatot:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR
   ```
   Várt kimenet: `Device ID : 0x448` (`STM32F07x`) **vagy** `Device ID : 0x435` (`STM32L43xxx/STM32L44xxx`).
   > Az MCU tokján mindkét esetben **STM32L431CCT6** felirat van, a benne lévő chip viszont panelenként eltérhet.
   > Részletek: [STATUS.md](STATUS.md) §3.
3. **Olvasásvédelem feloldása — EZ TÖRLI A GYÁRI FW-T, VISSZAFORDÍTHATATLANUL:**
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -ob RDP=0xAA
   ```
4. Felírás és ellenőrzés:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -w bms_custom.hex -v -rst
   ```

## 4. Frissítés (már a bms_custom fut rajta)
Csak a 4. lépés kell:
```
STM32_Programmer_CLI -c port=SWD mode=UR -w bms_custom.hex -v -rst
```
Ha `Unable to get core ID` hibát kapsz, ellenőrizd a vezetékeket, és próbáld újra.

Első indításkor a FW a külső SPI-flash 0. szektorába kiírja az új bq-paramétereket (ha a
verziójuk változott), és `BOOT` eseményt ír a naplóba.

Az új build felírása megszakítja a folyamatban lévő balanszolást, és újraindítja a hosszú balanszolás számlálóját.

## 5. UART-konzol bekötése (opcionális)
Az USART1 lábai (PA9/PA10) a panelen **nincsenek kivezetve** — vékony vezetéket kell forrasztani
közvetlenül az MCU lábaira:

| MCU-láb (LQFP48) | Jel | USB–UART adapter |
|---|---|---|
| 30 (PA9) | TX | RX |
| 31 (PA10) | RX | TX |
| GND (pl. J2/2) | GND | GND |

- **Csak 3,3 V-os** adapter! 115200 baud, 8N1.
- A konzol magától bekapcsol, ha az adapter rá van kötve (a nyugalmi HIGH szintet 2 s után
  érzékeli). Parancsok és a kimenet leírása: [DOKUMENTACIO.md](DOKUMENTACIO.md) §8.

## 6. Ellenőrzés felírás után
1. A konzolon a `p` paranccsal: `cell_ov_mv=4250 cell_uv_mv=2900 chg_max_mv=4200 dsg_min_mv=3150
   ocd_ma=35000 scd_ma=70000`.
2. Az `s` paranccsal: 13 hihető cellafeszültség (3,0–4,2 V), `E=0`.
3. Érintésre bekapcsol a kijelző a töltöttséggel.
4. Kis terheléssel (pl. 1–2 A) a státuszsorban `DISCHARGING` és negatív `I`.
5. Húzd le az UART-adaptert (rákötött adapterrel nem alszik el), várj pár percet, majd dugd vissza és érintsd meg a
   kijelzőt. A `p` `sleep:` sora `ok` legyen, a `slept` értéke nőjön, és ne legyen új `WDG ` a naplóban (`l`).

## 7. A pakkhoz igazítandó értékek
A FW egy **13S3P Samsung INR21700-50E** pakkra van beállítva (15 Ah, OCD 35 A). Más cellához
vagy elrendezéshez a `src/config.c` (`cap_mah`, `rsense_uohm` stb.) és a `src/bqparam.c`
(cellahatárok, OCD/SCD) alapértékeit kell átírni, majd újrafordítani. A shunt értékét
(`rsense_uohm`, 1522 µΩ) egy ismert áramú terheléssel érdemes ellenőrizni.
