# RP-13S-35A-007 V1.1 — önálló BMS-firmware (bms_solo)

Nyílt forrású, **CAN nélküli, önálló** firmware az **RP-13S-35A-007 V1.1** jelű 13S (48 V)
roller-akku BMS-panelhez (STM32F072 + TI bq76940). A gyári firmware egy külső modul / a roller
CAN-kézfogása nélkül nem engedi a kisütést; ez a FW lecseréli, és önálló, teljes értékű BMS-ként
kezeli az akkut. Bare-metal C, HAL nélkül, ~25 KB.

> ⚠️ **Figyelem:** a felírás véglegesen törli a gyári firmware-t. Nagyfeszültségű lítium-akkuval
> dolgozol — saját felelősségre. Lásd [FLASHELES.md](FLASHELES.md).

## Mit tud
- **Kisütés és töltés engedélyezése irányonként** (a bq76940 FET-vezérlésével).
- **Kétrétegű cellavédelem headroommal:** FW 4150 / 3150 mV, bq hardver 4200 / 2900 mV;
  túláram (OCD 35 A / 320 ms, SCD 70 A), töltési túláram.
- **Hőmérséklet-ablak:** töltés 0…45 °C (**hidegtöltés-tiltás**), kisütés −20…60 °C.
- **Töltöttség (SOC):** coulomb-számlálás 250 ms-onként + nyugalmi feszültség-horgony +
  kapacitás-tanulás.
- **Balanszolás** a töltés végén és **nyugalomban (alvás közben is)**.
- **Cella-egészség figyelés:** cella-eltérés, önkisülő cella, nagy belső ellenállású cella.
- **Kijelző (TM1621) + touch + RGB-LED**, a kihúzható kijelző-modul felismerésével;
  hibakód-menü; piros villogás túláram-tiltásnál.
- **Napló** a külső SPI-flashen (események, értékek, pillanatképek).
- **UART-konzol** (csak olvasás), **STOP-alvás** 10 s-os RTC-ébresztéssel, **watchdog**.

Alapbeállítás: **13S3P Samsung INR21700-50E** (15 Ah). Más pakkhoz az alapértékeket át kell írni
(lásd [FLASHELES.md](FLASHELES.md) §7).

## Dokumentáció
| Dokumentum | Tartalom |
|---|---|
| [FLASHELES.md](FLASHELES.md) | felírás a BMS-re, **csatlakozók lábkiosztása** (SWD, I²C, komm. csatlakozó, UART), ellenőrzés |
| [DOKUMENTACIO.md](DOKUMENTACIO.md) | működés, védelem, **hibakódok**, **UART-konzol**, napló-formátum, paraméterek |
| [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md) | összevetés más nyílt bq769x0-firmware-ekkel |
| [STATUS.md](STATUS.md) | fejlesztési állapot, igazolt eredmények, változásnapló |
| [TESZTTERV.md](TESZTTERV.md) | padi tesztterv, állapottal |
| [FLASHING.md](FLASHING.md), [DOCUMENTATION.md](DOCUMENTATION.md), [TEST_PLAN.md](TEST_PLAN.md) | **angol** változat (English) |

## Gyors kezdés
1. Töltsd le a `bms_solo.hex`-et a [Releases](../../releases) oldalról (vagy fordítsd: `make`).
2. ST-Link a J2 SWD-csatlakozóra, majd az első alkalommal:
   ```
   STM32_Programmer_CLI -c port=SWD mode=UR -ob RDP=0xAA        # gyári FW törlése!
   STM32_Programmer_CLI -c port=SWD mode=UR -w bms_solo.hex -v -rst
   ```
Részletesen: [FLASHELES.md](FLASHELES.md).

## Fordítás
STM32CubeCLT (arm-none-eabi-gcc + make):
```
make                       # -> build/bms_solo.hex
make CLT=/path/to/STM32CubeCLT   # ha máshol van telepítve
```

## Licenc
**PolyForm Noncommercial 1.0.0** — magánszemélyek, hobbi-, oktatási és kutatási célra szabadon
használható, módosítható és terjeszthető; **kereskedelmi felhasználás nem megengedett.**
Lásd [LICENSE.md](LICENSE.md) és [NOTICE.md](NOTICE.md).

Független hobbiprojekt, nem kapcsolódik a BMS, az akku vagy a cellák gyártóihoz.
Garancia nincs.

---

## English

**Standalone (no CAN) replacement firmware for the RP-13S-35A-007 V1.1 13S (48 V) e-scooter battery
BMS** (STM32F072 + TI bq76940). The factory firmware only enables discharging after a handshake with
an external module / the scooter over CAN; this firmware replaces it and runs the pack as a complete,
standalone BMS. Bare-metal C, no HAL, ~25 KB.

> ⚠️ Flashing **permanently erases the factory firmware**. You are working with a high-voltage
> lithium battery — at your own risk. See [FLASHING.md](FLASHING.md).

**Features:** per-direction charge/discharge enable; two-layer cell protection with headroom
(firmware 4150 / 3150 mV, bq hardware 4200 / 2900 mV); overcurrent (OCD 35 A / 320 ms, SCD 70 A) and
charge overcurrent; temperature windows (charge 0…45 °C — **no charging below freezing**, discharge
−20…60 °C); state of charge by 250 ms coulomb counting anchored to the resting voltage, with capacity
learning; end-of-charge and **resting balancing (also while asleep)**; cell-health warnings
(imbalance, self-discharging cell, high-resistance cell); TM1621 display + touch + RGB LED with
plug-in module detection and an error-code menu; red LED pattern on overcurrent trip; event/value log
in the SPI flash; read-only UART console; STOP sleep with a 10 s RTC wake-up; watchdog.

Default configuration: **13S3P Samsung INR21700-50E** (15 Ah). For other packs adapt the defaults
([FLASHING.md](FLASHING.md) §7).

| Document | Content |
|---|---|
| [FLASHING.md](FLASHING.md) | flashing the BMS, **connector pinouts** (SWD, I²C, communication connector, UART), checks |
| [DOCUMENTATION.md](DOCUMENTATION.md) | operation, protection, **error codes**, **UART console**, log format, parameters |
| [TEST_PLAN.md](TEST_PLAN.md) | bench test plan with status |

**Quick start:** download `bms_solo.hex` from [Releases](../../releases) (or build with `make`),
connect an ST-Link to the J2 SWD header, then the first time:
```
STM32_Programmer_CLI -c port=SWD mode=UR -ob RDP=0xAA        # erases the factory firmware!
STM32_Programmer_CLI -c port=SWD mode=UR -w bms_solo.hex -v -rst
```

**License: PolyForm Noncommercial 1.0.0** — free for personal, hobby, educational and research use
(use, modify, share); **commercial use is not permitted.** See [LICENSE.md](LICENSE.md) and
[NOTICE.md](NOTICE.md). Independent hobby project, not affiliated with the manufacturers of the BMS,
the battery or the cells. No warranty.
