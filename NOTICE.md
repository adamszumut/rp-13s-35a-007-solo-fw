# Notices / Köszönetnyilvánítás

Required Notice: Copyright (c) 2026 adamszumut (https://github.com/adamszumut)

This firmware is licensed under the PolyForm Noncommercial License 1.0.0 (see `LICENSE.md`):
personal, hobby, research and other noncommercial use is permitted; **commercial use is not**.

## Felhasznált ötletek, minták

A forráskód saját, de több megoldás a következő nyílt projektek **mintájára** készült
(kód nem lett belőlük átmásolva):

- **Libre Solar BMS firmware és bq769x0 driver** — Apache License 2.0,
  © The Libre Solar Project Contributors, <https://github.com/LibreSolar/bms-firmware>.
  Minták: CC_EN / TEMP_SEL beállítás, szelektív `SYS_STAT`-törlés és újrapróbálási idők,
  0 A körüli zajszűrés, hőmérséklet-ablakok irányonként hiszterézissel, nyugalmi balanszolás
  feltételei, OCD/SCD arányok, 250 ms-os coulomb-counter olvasás.
- **bq769x0 Arduino library** (Martin Jäger, LGPL-3.0) és a **SparkFun bq769x0 példa** (N. Seidle) —
  regiszter-szintű viselkedés összevetése.
- **TI bq76940 adatlap** (SLUSBK2) — regiszterek, védelmi kódtáblák.
- **CuVoodoo / King Kévin RPH0002 projekt** (CERN-OHL-S) — az akku csatlakozójának jelei.

## Webes flashelő (`docs/`)

A `docs/lib/` fájljai (ST-Link USB-protokoll) a **webstlink** projektből származnak változtatás
nélkül — MIT License, © 2017 Devan Lai, részben a **pystlink** projektből (© 2015 Pavel Revak),
<https://github.com/devanlai/webstlink>. A licenc szövege: `docs/lib/LICENSE-webstlink.txt`.
Ezekre a fájlokra az MIT-licenc vonatkozik, nem a PolyForm. A `docs/flasher.js` F0-s írórutinja
(néhány bájtnyi gépi kód) szintén a pystlink/webstlink projektből való (MIT).

## Nem hivatalos

Ez egy független hobbiprojekt. Nem kapcsolódik a BMS, az akku, a roller vagy a cellák
gyártóihoz (pl. Jinyun Reypu, OKAI, Samsung SDI); a nevek csak a kompatibilitás jelzésére
szerepelnek.
