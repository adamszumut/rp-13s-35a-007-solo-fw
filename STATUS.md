# bms_custom — állapot (2026-12-25, 1.0.0-rc1)

Mit tud és hogyan működik: [DOKUMENTACIO.md](DOKUMENTACIO.md). Itt csak az áll, mi igazolt, mi nyitott, és mi változott.

**Build:** `make` → `build/bms_custom.hex` (29,4 KB, 0 figyelmeztetés). **Logikai próbák PC-n:** `test\run.cmd` (Visual Studio kell hozzá).

---

## 1. Mi van igazolva

A töltés-, balansz-, hiba-, SOC- és kezelőlogika közös a `bms_custom_debug` builddel. Az futott a szerző pakkján 2026-12-25-én.
**Pontosan ez a build panelen még nem futott.**

| Terület | Állapot |
|---|---|
| Cella-, pakk- és árammérés | ✅ pakkon; shunt 1522 µΩ, a DL24P számlálójával 0,1 %-on belül egyezik |
| Merítés | ✅ pakkon, 2 A, 33 órás szakaszos napló |
| Töltés (külön port), Q15 | ✅ pakkon, 0,6–5 A |
| Töltés vége 4200 mV-nál, `TOPBAL` | ✅ pakkon (2026-12-25) |
| Túlmelegedés (E5) | ✅ pakkon: 60 °C felett kisütés tiltva, 55 °C alatt vissza, 40 °C-nál a töltés-tiltás is feloldva |
| Töltő érzékelése a PB1-en | ✅ pakkon, rádugás és lehúzás |
| Kijelző, touch, modul-felismerés, napló kiolvasása | ✅ pakkon |
| Töltés közbeni és hosszú balanszolás | ⚠️ csak PC-s logikai próba |
| E18 gyors melegedés, hibanyugtázás, 250 mA-es töltésvég | ⚠️ csak PC-s logikai próba |
| **Automatikus alvás és ébredés** | ⚠️ **nincs igazolva** (lásd §2) |
| OCD, SCD, töltési túláram, túl hideg, UV | ⚠️ nincs kiváltva |

## 2. Alvás
- A korábbi buildek a pakkon egyszer sem aludtak el. A valószínű ok a lebegő PB9, amelynek a szintje ébren tartotta az MCU-t. Az
  ébresztés most a PB1-en van, a PB9 nincs használva.
- Hogy egy hibás ébresztés ne okozzon újraindulási hurkot, a FW az első alvás előtt kipróbálja az RTC-megszakítást, és
  watchdog-újraindítás után nem alszik. A bq hardveres védelme alvás közben is él.
- Az alvási áram nincs megmérve.

## 3. MCU-változatok
- A tok felirata mindig `STM32L431CCT6`. SWD-n két chip jelentkezett:

  | Mikor | Eszköz | Eredmény |
  |---|---|---|
  | 2026-12-13, teszt-panel | CubeProgrammer | STM32F07x (0x448) |
  | 2026-12-23, „pakk panel” | CubeProgrammer, közvetlen kiolvasás, webes flashelő | STM32L43x (0x435), CPUID 0x410FC241 |
  | 2026-12-25, a pakkon | CubeProgrammer és a futó FW | STM32F07x: CPUID 0x410CC200, IDCODE 0x20016448, az L4-es címek buszhibát adnak |

- A 23-i és a 25-i lelet ellentmond egymásnak. Hogy közben panelcsere történt-e, nincs feljegyezve.
- A FW F072-re van fordítva. L43x-en a működése tapasztalati tény, nincs megmagyarázva.

## 4. Q15 / PA8 — a töltő-port visszatáplálás-védelme ⚠️
- Kapcsolás (nyak1): `PA8 → R104 → Q11 → Q9 → R77 → Q15 kapu`. A Q15 KI állapotban a body-diódáján
  csak a töltés irányába vezet → **ez akadályozza, hogy a pakk kijöjjön a töltő-csatlakozóra.**
- **Bench-esemény (23:15):** folyamatos PA8=1 → a pakkfeszültség (~51 V) megjelent a töltő-csatlakozón,
  a labortáp rákötésekor **nagy szikra** (a pakk a táp kimeneti kondijába sült; kár nem lett).
  → visszavonva (PA8 mindig 0).
- **Megoldás (`q15.c`):** a Q15 **csak már folyó töltésnél** kap BE-t:
  - BE: töltés engedélyezett ÉS töltőáram ≥ **500 mA** (2026-12-23-ig 1000) 2 egymás utáni mintán (250 ms-onként);
  - KI azonnal: töltőáram < **200 mA** (2026-12-24-ig 300) (töltő lehúzva / leállt / visszaáram), töltés tiltva, nincs bq,
    alvás előtt.
  - Mivel a body-dióda ekkor már vezet, nincs áramlökés; BE után a ~0,7 V diódaesés helyett csak az
    R_DS(on) esése marad → kevesebb hő.
  - **Ismert kockázat:** a töltő lehúzása után legfeljebb ~250–500 ms-ig a csatlakozó feszültség alatt
    lehet (amíg a FW érzékeli az áram megszűnését). A PB1 töltő-érzékelő nincs feltételként használva.
  - **A PA8 polaritása (1 = Q15 BE) a kapcsolásból következtetett, nem mért.**

## 5. Cellaeltérés a szerző pakkján
- Az 1–5. cella kb. 1,6 Ah-val (kb. 11 %) le van maradva a többitől. Ez kiegyenlítetlenség, nem kisebb kapacitás: a lemaradás a
  merítés alatt szinte állandó volt. Az oka (tárolás alatti elfolyás?) nyitott.
- A 2 órás `TOPBAL` ezt nem tudja kiegyenlíteni, erre való a hosszú balanszolás.

## 6. Hátralévő feladatok
- [ ] Ennek a buildnek a felírása és a [TESZTTERV.md](TESZTTERV.md) 1. és 3. pontja (indulás, alvás).
- [ ] A hosszú balanszolás hatása: a `B` másodperceiből és a cellaeltérés változásából.
- [ ] Töltés közbeni balanszolás alacsonyabb töltöttségről induló, 1,5 A alatti töltésnél.
- [ ] E18 küszöb 5 A-es töltésnél.
- [ ] Webes flashelő F07x-en, és a gyári FW törlése a weboldalról.
- [ ] Saját OCV-görbe a Samsung 50E-re.

## 7. Biztonság
- **A PA8 soha ne legyen folyamatosan 1** (§4).
- Élő pakk mellett egyszerre csak egy USB-eszköz legyen a BMS-re kötve (ST-Link VAGY UART-adapter).
- A flash-lépéseket az élő pakkon saját felelősségre végezd; a bq hardveres védelme a végső háló.

---

## 8. Változásnapló
- **2026-12-25, 1.0.0-rc1** — a `bms_custom_debug`-ban kipróbált logika átvéve:
  - töltés közbeni (`CBAL`) és hosszú (`LBAL`) balanszolás; töltésvég 500 → **250 mA**, Q15 KI 300 → **200 mA**;
  - E18 gyors melegedés, hibanyugtázás (3 gyors érintés vagy `q`);
  - töltő-ébresztés PB9 helyett **PB1**; PB2 = 0, a nem használt lábak analóg módban;
  - alvás: RTC-önpróba, watchdog-reset után nincs alvás, UART-adapterrel ébren marad; versenyhelyzet-mentes STOP-belépés;
  - HardFaultnál azonnali újraindulás; új konzolparancsok: `B`, `W`, `w`, `q`; `sleep:` sor a `p`-ben; verziószám a súgóban;
  - PC-s logikai próbák a `test/` mappában. A dokumentáció átrendezve: a működés csak a DOKUMENTACIO-ban szerepel.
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
- **2026-12-23** — dokumentáció-átnézés a forráshoz: a `FUNKCIOK.md` eddig a bms_debug katalógusának
  másolata volt → újraírva a bms_custom saját modul- és függvénykatalógusaként; a STATUS §1–2 elavult
  részei (build-méret, flash-állapot, 250 ms-os coulomb, LED/OCD, E14/E15, `g` parancs, naplózási
  alkalmak) javítva.
- **2026-12-23 (user kérései)** — `g` konzolparancs törölve; FW töltés-határ `chg_max_mv` **4200 mV**
  (volt 4150), a bq HW OV ezért **4250 mV** (a soft határnak ≤ OV − 30-nak kell lennie), FW hiba-OV
  4225 mV, bq-blokk **v6** (első bootkor újraíródik); TOPBAL kék villanás 0,3 s BE / **5 s** KI; a tanult
  kapacitás a SPI-flash 0. szektorában (0x000800, 256 × 8 B rés, csak hozzáírás) megmarad
  újraindulás után, a `p` kiírja. PC-oldal: `tools/bms_logger.py` + `bms_log.cmd` / `bms_log_merit.cmd`
  (COM3 napló, 5 s-os cellatérkép, DL24P szakaszos merítés max 3 A / 160 W); `_work/flashlog_decode.py`
  custom-formátum (39/8/4 B). Panel-melegedés: a két külső fogyasztó (UART-átalakító + LA) okozta.
  Q15 (PA8) bekapcsolási árama 1000 → **500 mA** (user: a body-dióda esése miatt a töltőáram
  1 A alatt ragadt, így a Q15 nem kapcsolt be); a KI-küszöb 300 mA marad.
  Fordul 0 warning, 25,8 KB; panelon még nincs flashelve.

Referenciák (a fejlesztő gépén, a repónak nem része): Libre Solar bq769x0 driver, további nyílt
bq769x0-FW-k, a panel netlistája, bench-naplók. Összevetés: [REFERENCIA_OSSZEVETES.md](REFERENCIA_OSSZEVETES.md).
