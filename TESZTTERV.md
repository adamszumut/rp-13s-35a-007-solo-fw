# bms_custom — padi tesztterv

Forrasztás nélkül, a szokásos eszközökkel: UART-adapter (3,3 V), elektronikus terhelés (pl. DL24P),
labortáp töltőként (áramkorláttal), multiméter. Angol változat: [TEST_PLAN.md](TEST_PLAN.md).

**Előkészület:** flashelés ST-Linkkel → **ST-Link ki** → UART-adapter be. Élő pakk mellett egyszerre
csak egy USB-eszköz legyen a PC-n.

## Állapot
| # | Teszt | Állapot |
|---|---|---|
| 1 | Indulás | ✅ kész (2026-12-22) |
| 2 | Kijelző, touch, modul | ✅ kész (2026-12-22) |
| 3 | Alvás + watchdog | ⏳ |
| 4 | Merítés | ⏳ |
| 5 | Töltés | 🔄 folyamatban (2026-12-22) — lásd a megfigyeléseket lent |
| 6 | Nyugalmi logika (egy éjszaka) | ⏳ |
| 7 | Teljes merítés (OCV-görbe, kapacitás) | ⏳ |
| 8 | Védelmek | ⏳ részben (lásd ott) |

---

## 1. Indulás (5 perc)
- `p`: `cell_ov_mv=4200 cell_uv_mv=2900 chg_max_mv=4150 dsg_min_mv=3150 ocd_ma=35000 scd_ma=70000`,
  `rbal_min_mv=3800`, `cap_mah=15000`, `log_hi_ma=15000`.
- `s`: 13 hihető cellafeszültség, TS2/TS3 szobahő körül, TS1 `--`, `E=0`.
- `l`: a napló végén `BOOT`, **nincs** `WDG `.

## 2. Kijelző, touch, modul (10 perc)
- Érintésre bekapcsol a SOC-lappal; rövid érintés lapoz: % → V → °C.
- Hosszú érintés → `E 0`, újabb hosszú érintés → vissza; 10 s után kikapcsol.
- Modul kihúzva ~3 s alatt `MOD=0`; visszadugva `MOD=1`, az első érintésre működik a kijelző.

## 3. Alvás + watchdog (~15 perc) — a legfontosabb új funkció
- 30 s tétlenség után elalszik (a státuszsor leáll).
- 5–10 perc várakozás, majd érintés.
- **Jó, ha:** a `l` végén nincs `WDG ` és nincs új `BOOT`, nincs `E13`, a `rest=` az alvás idejével
  együtt nőtt. Ez igazolja az alvás közbeni RTC-ébresztést és a watchdog-frissítést.
- Ha itt újraindulgat, a többi teszt előtt ezt kell javítani.

## 4. Merítés elektronikus terheléssel (~30 perc)
- 2 A: 2 s múlva `DISCHARGING`, `I` ≈ −2000 és egyezik a terheléssel; a LED a SOC szerinti színt mutatja.
- A `SOC` nem esik be a terheléssel, a `SOCv` igen.
- **≥ 3 A:** a merítés eleje után `SAG=` rekord a naplóban (gyenge-cella figyelés).
- Coulomb-próba: ismert mennyiség lemerítése (pl. 2 Ah a terhelés számlálója szerint); a `Q=`
  változása legfeljebb 2–3%-kal térjen el.
- A terhelés levétele után 5 s-mal `DSG-` + pillanatkép.

## 5. Töltés labortápról (~1–2 óra)
- Labortáp 54,6 V, 2–5 A: `CHARGING`, 1 A felett `Q15=1`.
- **Töltés közben a táp lehúzva:** `Q15=0` azonnal; multiméterrel a töltő-csatlakozón **nincs** pakkfeszültség.
- **Panel-melegedés:** azonos áramnál tapintással vagy IR-hőmérővel (összevetés a gyári FW-vel).
- **Töltés vége:** amint bármely cella eléri a ~4150 mV-ot → leáll, `TOPBAL` vagy `FULL`; a naplóban
  `CHG-` + pillanatkép, később `TOP=` + pillanatkép. Egyik cella se menjen 4150 mV fölé, ne legyen `E2`.
- `FULL` állapotban a rákötve hagyott töltő nem tölt tovább.

**Megfigyelések (2026-12-22, a 18:08-as buildön, 5 A töltés, SOC ~80%):**
- `I=5029`, `Q15=1`, TS2/TS3 26–29 °C, `SYS_STAT=0x80` (csak CC_READY) — rendben.
- Tényleges bq-küszöbök: `OCD~32851 SCD~58475` (a 35/70 A alatti legközelebbi bq-lépcső).
- **Cellák:** `3964 3959 3972 3973 3981 | 4090 4087 4089 4084 4090 4089 4093 4096` — az **1–5. cella
  ~125 mV-tal alacsonyabb** (pont a bq első 5 cellás szekciója). Nyugalomban ellenőrizni (6. teszt):
  ha 30+ perc után is megvan, valódi eltérés → `E10` várható, és a kiegyenlítés több ciklus.

## 6. Nyugalmi logika (egy éjszaka)
- Teljes töltés után egy éjszaka pihenés, az adapter rajta maradhat.
- **Konzol (alvás közben is):** 30 perc után egy `# IMB=cell=…,mV=…  cells mV: …` sor; ha az eltérés
  > 30 mV és a legnagyobb cella > 3800 mV: `# RBL+mV=…`, a végén `# RBL-mV=…`, mindegyik után a 13 cella.
- **Napló (`l`):** `IMB=`, `RBL+`, `RBL-`, mindegyik mellett teljes pillanatkép (`SNAP`).
- Reggel `SOC` ≈ `SOCv`, nincs `WDG `.

## 7. Teljes merítés (hosszabb nap, opcionális)
- ~3 A, közben 3–4 alkalommal 30–60 perc pihenő.
- Eredmény: a 50E saját OCV-görbéje (a pihenők végi `IMB=` pillanatképekből), `CAP=` kapacitás-tanulás,
  a lemerülés vége: 3150 mV vagy 3% → `E1`/`E8`, a kisütés leáll, csak töltésre old fel.
- **Ne engedd 3,0 V/cella alá**; ha a FW nem áll meg 3150 mV-on, vedd le a terhelést kézzel.

## 8. Védelmek
- **OCD (≈33 A), SCD (≈58 A), töltési túláram (8 A):** padi eszközökkel nem érhető el → csökkentett
  küszöbű tesztbuild kellene (külön kérésre).
- **Hőmérséklet (óvatosan, el is hagyható):** töltés közben az NTC környékét langyosítva > 45 °C →
  `E5`, a töltés leáll; hűtőspray röviden az NTC-re < 0 °C → `E14`, a töltés leáll.
- **Cellamérés-hiba (`E15`):** nem tesztelendő (cellacsapot kellene megbontani).

## Mikor kerül teljes cellatérkép (pillanatkép, 39 B) a naplóba?
| Alkalom | Napló |
|---|---|
| töltés eleje / vége | `CHG+` / `CHG-` + pillanatkép |
| merítés eleje | `DSG+` + 5 pillanatkép 1 s-onként |
| merítés vége | `DSG-` + pillanatkép |
| 15 A feletti merítés | másodpercenként pillanatkép |
| lekapcsolás (SOC 3% / UV) előtt | `CUT ` + pillanatkép |
| töltés végi balanszolás vége („tele”) | `TOP=` + pillanatkép |
| nyugalmi mérés (30 perc, utána 12 óránként) | `IMB=` + pillanatkép |
| nyugalmi balanszolás eleje / vége | `RBL+` / `RBL-` + pillanatkép |
| alvás közben, ha `sleep_log_s` > 0 | pillanatkép ennyi másodpercenként (alapból KI) |
