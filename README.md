# RP-13S-35A-007 custom BMS firmware — standalone, 13S 48 V e-scooter battery

**English** · [Magyar leírás](#magyar) · [Web flasher](https://adamszumut.github.io/rp-13s-35a-007-custom-fw/)

**Standalone (no CAN) replacement firmware for the RP-13S-35A-007 V1.1 13S (48 V) e-scooter battery
BMS** (built for STM32F072 + TI bq76940; see the MCU variants below). The factory firmware only enables discharging after a handshake with
an external module / the scooter over CAN; this firmware replaces it and runs the pack as a complete,
standalone BMS. Bare-metal C, no HAL, ~29 KB.

**Board:** RP-13S-35A-007 V1.1 (also written RP13S35A007 or RP-13S-35A), made by Jinyun Reypu.
**Typical symptom:** the pack is healthy, but there is no output outside the scooter.
**Related pack:** Jinyun Reypu RPH0002 (OKAI ES400B / ES600), same manufacturer — this firmware is
**not tested** on it.

> **Version 1.0.0-rc1 (2026-12-25).** The BMS logic ran on the author's pack in the debug build (measurements, charging, end of
> charge, over-temperature cut-off). This exact build and automatic sleep have not run on a board yet: [STATUS.md](STATUS.md).

> ⚠️ Flashing **permanently erases the factory firmware**. You are working with a high-voltage
> lithium battery — at your own risk. See [FLASHING.md](FLASHING.md).

**Features:** per-direction charge/discharge enable; two-layer cell protection with headroom
(firmware 4200 / 3150 mV, bq hardware 4250 / 2900 mV); overcurrent (OCD 35 A / 320 ms, SCD 70 A) and
charge overcurrent; temperature windows (charge 0…45 °C — **no charging below freezing**, discharge
−20…60 °C) and a fast-heating cut-off while charging; state of charge by 250 ms coulomb counting anchored to the resting voltage, with capacity
learning; balancing **while charging at low current, at the end of charge and at rest (also while asleep)**; cell-health warnings
(imbalance, self-discharging cell, high-resistance cell); TM1621 display + touch + RGB LED with
plug-in module detection and an error-code menu with acknowledge; red LED pattern on overcurrent trip; event/value log
in the SPI flash; UART console; STOP sleep with a 10 s RTC wake-up; watchdog.

Default configuration: **13S3P Samsung INR21700-50E** (15 Ah). For other packs adapt the defaults
([FLASHING.md](FLASHING.md) §7).

| Document | Content |
|---|---|
| [FLASHING.md](FLASHING.md) | flashing the BMS, **connector pinouts** (SWD, I²C, communication connector, UART), checks |
| [DOCUMENTATION.md](DOCUMENTATION.md) | operation, protection, **error codes**, **UART console**, log format, parameters |
| [TEST_PLAN.md](TEST_PLAN.md) | bench test plan with status |

## Flashing

**Web flasher (in the browser, nothing to install):
https://adamszumut.github.io/rp-13s-35a-007-custom-fw/** — desktop Chrome or Edge, ST-Link V2, WebUSB.
It identifies the MCU, erases only the pages covered by the firmware (the internal config pages are
kept), verifies and restarts. A separate, confirmation-protected step erases the factory firmware
(read protection removal) the first time.

| Path | Status |
|---|---|
| Update, STM32L43x (0x435) | **verified** on the pack's board (2026-12-23) |
| Update, STM32F07x (0x448) | implemented, **not yet** tested on a board |
| Factory FW erase (RDP 1 → 0), both MCUs | implemented, **not yet** tested on a board — for the first flash the command-line way below is the proven one for now |

Windows: the browser sees the ST-Link only with a WinUSB driver. ST's own driver (part of
STM32CubeProgrammer) is one; for a clone ST-Link switch it with Zadig if needed.

**MCU variants.** The package is always marked **STM32L431CCT6**, but two chips showed up over SWD: **STM32F07x**
(`Device ID : 0x448`, Cortex-M0) and **STM32L43x** (`0x435`, Cortex-M4). The firmware is built for the F072. Details:
[STATUS.md](STATUS.md) §3.

**Command line:**

**J2 — SWD header (5 holes next to the MCU)**

![J2 and J1 on the RP-13S-35A-007 board](docs/img/j2_j1_swd_i2c.jpg)

| J2 | Signal | MCU pin (LQFP48) | ST-Link |
|---|---|---|---|
| 1 (square pad) | VBAT (≈3.3 V, I/O reference) | 1 | VTref on a genuine one; **leave open on a clone** |
| 2 | GND | — | GND |
| 3 | NRST | 7 | RST |
| 4 | SWCLK | 37 (PA14) | SWCLK |
| 5 | SWDIO | 34 (PA13) | SWDIO |

Check before connecting: with the pack awake, J2/1 to J2/2 measures **~3.3 V**. On a board installed
in the pack, never connect the ST-Link's 3.3 V or 5 V output to J2.

1. Download `bms_custom.hex` from [Releases](../../releases) (or build with `make`) and install
   STM32CubeProgrammer (`STM32_Programmer_CLI`).
2. With a live pack, only one USB device on the PC at a time: unplug the USB–UART adapter.
3. Wake the pack (touch the display) and connect GND, NRST, SWCLK, SWDIO.
4. Plug in the ST-Link and check the connection (expected: `Device ID : 0x448` or `0x435`, see above):
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR
   ```
5. **First time only** — erases the factory firmware, irreversibly:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -ob RDP=0xAA
   ```
6. Write and verify:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -w bms_custom.hex -v -rst
   ```
7. Unplug the ST-Link and remove the wires.

Details (other connectors, UART console, checks): [FLASHING.md](FLASHING.md).

**License: PolyForm Noncommercial 1.0.0** — free for personal, hobby, educational and research use
(use, modify, share); **commercial use is not permitted.** See [LICENSE.md](LICENSE.md) and
[NOTICE.md](NOTICE.md). Independent hobby project, not affiliated with the manufacturers of the BMS,
the battery or the cells. No warranty.

---

## Magyar

Nyílt forrású, **CAN nélküli, önálló** firmware az **RP-13S-35A-007 V1.1** jelű 13S (48 V)
roller-akku BMS-panelhez (STM32F072-re fordítva + TI bq76940; az MCU-változatokról lásd lent). A gyári firmware egy külső modul / a roller
CAN-kézfogása nélkül nem engedi a kisütést; ez a FW lecseréli, és önálló, teljes értékű BMS-ként
kezeli az akkut. Bare-metal C, HAL nélkül, ~29 KB.

> **1.0.0-rc1 verzió (2026-12-25).** A BMS-logika a debug változatban a szerző pakkján futott (mérések, töltés, töltésvég,
> túlmelegedés-tiltás). Pontosan ez a build és az automatikus alvás panelen még nem futott: [STATUS.md](STATUS.md).

> ⚠️ **Figyelem:** a felírás véglegesen törli a gyári firmware-t. Nagyfeszültségű lítium-akkuval
> dolgozol — saját felelősségre. Lásd [FLASHELES.md](FLASHELES.md).

### Mit tud
- **Kisütés és töltés engedélyezése irányonként** (a bq76940 FET-vezérlésével).
- **Kétrétegű cellavédelem:** FW 4200 / 3150 mV, bq hardver 4250 / 2900 mV;
  túláram (OCD 35 A / 320 ms, SCD 70 A), töltési túláram.
- **Hőmérséklet-ablak:** töltés 0…45 °C (**hidegtöltés-tiltás**), kisütés −20…60 °C;
  gyors melegedésnél leállítja a töltést.
- **Töltöttség (SOC):** coulomb-számlálás 250 ms-onként + nyugalmi feszültség-horgony +
  kapacitás-tanulás.
- **Balanszolás** kis áramú töltés közben, a töltés végén és **nyugalomban (alvás közben is)**.
- **Cella-egészség figyelés:** cella-eltérés, önkisülő cella, nagy belső ellenállású cella.
- **Kijelző (TM1621) + touch + RGB-LED**, a kihúzható kijelző-modul felismerésével;
  hibakód-menü nyugtázással; piros villogás túláram-tiltásnál.
- **Napló** a külső SPI-flashen (események, értékek, pillanatképek).
- **UART-konzol**, **STOP-alvás** 10 s-os RTC-ébresztéssel, **watchdog**.

Alapbeállítás: **13S3P Samsung INR21700-50E** (15 Ah). Más pakkhoz az alapértékeket át kell írni
(lásd [FLASHELES.md](FLASHELES.md) §7).

### Dokumentáció
| Dokumentum | Tartalom |
|---|---|
| [FLASHELES.md](FLASHELES.md) | felírás a BMS-re, **csatlakozók lábkiosztása** (SWD, I²C, komm. csatlakozó, UART), ellenőrzés |
| [DOKUMENTACIO.md](DOKUMENTACIO.md) | működés, védelem, **hibakódok**, **UART-konzol**, napló-formátum, paraméterek |
| [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md) | összevetés más nyílt bq769x0-firmware-ekkel |
| [STATUS.md](STATUS.md) | fejlesztési állapot, igazolt eredmények, változásnapló |
| [TESZTTERV.md](TESZTTERV.md) | padi tesztterv, állapottal |
| [FUNKCIOK.md](FUNKCIOK.md) | modul- és függvénykatalógus fejlesztőknek |
| [FLASHING.md](FLASHING.md), [DOCUMENTATION.md](DOCUMENTATION.md), [TEST_PLAN.md](TEST_PLAN.md) | **angol** változat (English) |

### Felírás (flashelés)

#### Webes felírás (böngészőből, telepítés nélkül)
**https://adamszumut.github.io/rp-13s-35a-007-custom-fw/** — Chrome vagy Edge (asztali), ST-Link V2,
WebUSB. Az oldal felismeri az MCU-t, csak a firmware által lefedett lapokat törli (a belső
config-lapok megmaradnak), felírás után ellenőriz és újraindít. Első alkalomra külön, megerősítéssel
védett lépés törli a gyári FW-t (olvasásvédelem feloldása).

| Ág | Állapot |
|---|---|
| Frissítés, STM32L43x (0x435) | **igazolva** a pakk paneljén (2026-12-23) |
| Frissítés, STM32F07x (0x448) | megírva, panelon **még nem** próbálva |
| Gyári FW törlése (RDP 1 → 0), mindkét MCU | megírva, panelon **még nem** próbálva — az első felíráshoz egyelőre a lenti parancssoros út a biztos |

Windows: a böngésző csak WinUSB-meghajtóval látja az ST-Linket. Az ST saját meghajtója (az
STM32CubeProgrammer része) ilyen; klón ST-Linknél ha kell, Zadiggal állítható át.

#### MCU-változatok
A tokon mindig **STM32L431CCT6** felirat van, de SWD-n kétféle chip jelentkezett: **STM32F07x** (`Device ID : 0x448`, Cortex-M0)
és **STM32L43x** (`0x435`, Cortex-M4). A firmware F072-re van fordítva. Részletek: [STATUS.md](STATUS.md) §3.

#### J2 — SWD-csatlakozó (5 lyuk az MCU mellett)
![J2 és J1 a nyákon](docs/img/j2_j1_swd_i2c.jpg)

| J2 | Jel | MCU-láb (LQFP48) | ST-Link |
|---|---|---|---|
| 1 (négyzetes pad) | VBAT (≈3,3 V, I/O-referencia) | 1 | eredetinél VTref; **klónnál ne kösd be** |
| 2 | GND | — | GND |
| 3 | NRST | 7 | RST |
| 4 | SWCLK | 37 (PA14) | SWCLK |
| 5 | SWDIO | 34 (PA13) | SWDIO |

Ellenőrzés bekötés előtt: ébren lévő akkunál a J2/1 és a J2/2 között **~3,3 V** mérhető.
Akkura szerelt panelen az ST-Link 3,3 V-os és 5 V-os kimenetét ne kösd rá a J2-re.

#### Lépések
1. Töltsd le a `bms_custom.hex`-et a [Releases](../../releases) oldalról (vagy fordítsd: `make`),
   és telepítsd az STM32CubeProgrammert (`STM32_Programmer_CLI`).
2. Élő akku mellett egyszerre csak egy USB-eszköz legyen a PC-n: húzd ki az USB–UART adaptert.
3. Ébreszd fel az akkut (érintsd meg a kijelzőt), és kösd be a GND, NRST, SWCLK, SWDIO vezetéket.
4. Dugd be az ST-Linket, és ellenőrizd a kapcsolatot (várt: `Device ID : 0x448` vagy `0x435`, lásd fent):
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR
   ```
5. **Csak az első alkalommal** — a gyári FW törlése, visszafordíthatatlan:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -ob RDP=0xAA
   ```
6. Felírás és ellenőrzés:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -w bms_custom.hex -v -rst
   ```
7. Húzd ki az ST-Linket, és vedd le a vezetékeket.

Részletesen (többi csatlakozó, UART-konzol, ellenőrzés): [FLASHELES.md](FLASHELES.md).

### Fordítás
STM32CubeCLT (arm-none-eabi-gcc + make):
```
make                       # -> build/bms_custom.hex
make CLT=/path/to/STM32CubeCLT   # ha máshol van telepítve
```

### Licenc
**PolyForm Noncommercial 1.0.0** — magánszemélyek, hobbi-, oktatási és kutatási célra szabadon
használható, módosítható és terjeszthető; **kereskedelmi felhasználás nem megengedett.**
Lásd [LICENSE.md](LICENSE.md) és [NOTICE.md](NOTICE.md).

Független hobbiprojekt, nem kapcsolódik a BMS, az akku vagy a cellák gyártóihoz.
Garancia nincs.
