# Balkona laistīšana — ESP32

Balkona laistīšanas sistēmas source-of-truth repozitorijs. Sistēma izmanto ESP32, 15 fiziskus augsnes mitruma kanālus caur CD74HC4067 multipleksoru (10 aktīvus; puķes 2, 11, 13, 14 un 15 deaktivizētas), releja vadītu R385 sūkni, MQTT, Home Assistant auto-discovery, OTA un RPi5 integrācijas.

> **Drošība:** repozitorijā nav un nedrīkst būt Wi-Fi, MQTT, Home Assistant, Telegram vai OTA paroles/tokeni. `include/secrets.h` ir lokāls fails un ir iekļauts `.gitignore`.

## Vēsturiskais production baseline (2026-08-16; aktuālais runtime jāpārbauda)

- exact production `main`: `e34a3e02a290d5022db6d41452f4d81a6575aac6`;
- exact-main `firmware-ci` #19 / run `31972773249`: SUCCESS;
- 2026-08-16 authenticated ArduinoOTA deploy #6: SUCCESS / `OTA_RC=0`;
- post-OTA `/statuss`: exact `Firmware: e34a3e02a290d5022db6d41452f4d81a6575aac6`, Wi-Fi ONLINE, MQTT ONLINE, Europe/Berlin laiks korekts, sūknis OFF, svaigs uptime;
- OTA hostname: `balkons-esp32.local`.

Iepriekšējais `599abfac74b0b30fdc03e3076fda7630353812c0` bija pirmais veiksmīgi verificētais bootstrap OTA baseline un paliek projekta vēsturē, bet vairs nav pašreizējais production SHA.

## Pašreizējais firmware

- ESP32 Dev Module / Arduino framework / PlatformIO.
- 15 mitruma kanāli caur CD74HC4067 MUX; aktīvas tikai puķes 1, 3–10 un 12 (10 sensori).
- Sensori tiek klasificēti kā `sauss`, `videjs`, `mitrs`.
- MQTT brokeris un syslog atrodas RPi5 lokālajā tīklā.
- Home Assistant sensoru un sūkņa switch auto-discovery.
- Telegram ziņas tiek izvadītas caur MQTT uz RPi5 pusi.
- ArduinoOTA ar paroles aizsardzību.
- PlatformIO build iebūvē pilno Git revīziju; `/statuss` un startup logs rāda exact runtime firmware identitāti.
- Watchdog un Wi-Fi/MQTT reconnect loģika.
- Legacy firmware paredz lokālu **180 sekunžu limitu**, ko izpilda lietojumprogrammas cikls; tas nav garantēts fizisks atslēgšanas termiņš pilnīgas kontroliera atteices gadījumā.
- Boot un OTA sākumā relejs tiek piespiests OFF.

## Ātra struktūra

```text
.
├── src/main.cpp                         # ESP32 firmware
├── include/secrets.example.h            # tikai piemērs; īstais secrets.h netiek commitots
├── platformio.ini                       # build-only CI + atsevišķa OTA vide
├── scripts/git_rev_macro.py             # build-time exact Git revision
├── scripts/ota_upload_existing.py       # exact-artifact ArduinoOTA uploader
├── .github/workflows/firmware-ci.yml    # build-only GitHub Actions CI
├── docs/ARCHITECTURE.md
├── docs/HARDWARE.md
├── docs/MQTT_HOME_ASSISTANT.md
├── docs/SAFETY.md
├── docs/FIRMWARE_IDENTITY.md
├── docs/PHYSICAL_WIRING_VERIFICATION.md # pump-OFF fiziskās montāžas evidence checklist
├── docs/PROJECT_HISTORY.md
├── docs/HISTORICAL_KNOWLEDGE_BASE.md    # sanitizētā Claude-era projekta atmiņa
├── docs/SOURCE_BASELINE.md
└── docs/AUDIT_2026-08-16.md
```

## Lokāla sagatavošana

1. Nokopē `include/secrets.example.h` uz `include/secrets.h`.
2. Ievadi lokāli Wi-Fi, MQTT un OTA datus.
3. Parasts build izmanto drošo `esp32_ci` vidi un neprasa OTA paroli:

```bash
pio run
```

4. OTA build ir atsevišķs un pats par sevi neko neaugšupielādē:

```bash
pio run -e esp32_ota
```

5. Pirms deploy nofiksē exact source SHA un `.pio/build/esp32_ota/firmware.bin` SHA-256. Kontrolētam deploy izmanto jau uzbūvēto artefaktu; `scripts/ota_upload_existing.py` pirms tīkla darbības pārbauda abus identifikatorus un tracked worktree tīrību.

```bash
python scripts/ota_upload_existing.py \
  --expected-source-sha <AUTHORIZED_GIT_SHA> \
  --expected-firmware-sha256 <AUTHORIZED_FIRMWARE_SHA256>
```

Helperis nolasa tikai lokālo `OTA_PASSWORD` no ignored `include/secrets.h`, neizdrukā tā vērtību un izsauc pinned Arduino `espota.py` tajā pašā Python procesā, lai parole nebūtu jāliek shell komandā. Tas **neveido firmware no jauna**, neveic firewall izmaiņas un vienmēr izmanto reverse-TCP host portu `3233`.

PlatformIO tiešam interaktīvam upload arī ir piesprausts tas pats ports. Ja apzināti izmanto `pio run -e esp32_ota -t upload`, auth dod ar atsevišķu mainīgo, nevis ar `PLATFORMIO_UPLOAD_FLAGS`:

```bash
export BALCONY_OTA_AUTH='YOUR_OTA_PASSWORD'
pio run -e esp32_ota -t upload
unset BALCONY_OTA_AUTH
```

`BALCONY_OTA_AUTH` pieeja saglabā repo definēto `--host_port=3233`; `PLATFORMIO_UPLOAD_FLAGS` šim projektam neizmanto auth nodošanai, jo tas var aizstāt projekta upload flags.

### OTA tīkla/firewall priekšnosacījums

Arduino `espota.py` vispirms veic UDP invitation/auth uz ESP32 portu `3232`, pēc tam ESP32 atver **TCP savienojumu atpakaļ uz uploader hostu**. Tāpēc uploader hostam jāpieņem `3233/tcp` no konkrētās ESP32 adreses. Firewall noteikumam jābūt šauram (ESP32 source IP → uploader host `3233/tcp`), nevis globāli atvērtam portam.

Host firewall konfigurācija ir production/LIVE darbība un nav firmware build/merge blakusefekts. To konfigurē atsevišķi ar explicit owner autorizāciju. Helperis firewall nemaina.

OTA mērķis ir `balkons-esp32.local`, kas atbilst firmware hostname; nav jāuztur cieti iešūta DHCP IP adrese OTA konfigurācijā.

Pēc jebkura explicit owner autorizēta OTA `/statuss` laukam `Firmware:` precīzi jāsakrīt ar autorizēto `git rev-parse HEAD`; pilnais verifikācijas kontrakts ir [`docs/FIRMWARE_IDENTITY.md`](docs/FIRMWARE_IDENTITY.md).

### Esošās plates OTA sagatavošana (#75)

Atsevišķa ESP32 plate nav vajadzīga parastajai esošās ierīces legacy firmware OTA sagatavošanai. GPIO26 un MUX vadojums netiek mainīti. Firmware setup sākumā iestata aktīvā-low releja OFF latch pirms output mode, pirms Serial un aiztures; tas nav reset/ROM boot vai fiziskas OFF garantijas pierādījums.

`/statuss` papildus rāda `OTA slot bytes:` (boot laikā nolasīta atšķirīga nākamā lietojumprogrammas nodalījuma ietilpība; 0 = nav apstiprināta) un `Control:` (legacy vai HA candidate inhibited). Vecā firmware šos laukus var nerādīt. Pirms OTA vajadzīga svaiga esošās ierīces identitāte, software OFF stāvoklis un derīgs OTA ceļš. Ja zināma faktiskā nākamā OTA nodalījuma ietilpība, artefaktam tajā jāietilpst; zināma neatbilstība bloķē. Neizsecināt faktisko ietilpību no default.csv vai build log.

**Wi-Fi OTA bez USB:** ja vecā firmware vēl nerāda ietilpību, pieļaujama viena atsevišķi autorizēta authenticated ArduinoOTA lietojumprogrammas OTA uz esošo ierīci, izmantojot tieši instalētās versijas pārskatīto native partition guard. Priekšnosacījumi: svaigs runtime SHA, tam atbilstoša pārskatīta Arduino versija un standarta Update implementācija, precīzs nemainīgs artefakta SHA-256 un baitu skaits, izolēta sūkņa barošana, cilvēks klāt, pārbaudīts tīkla/firewall ceļš. Nezināma runtime implementācija vai zināma nepietiekama ietilpība joprojām bloķē. Atsevišķu USB nodalījuma nolasīšanu šajā gadījumā neprasa.

Pārskatīts Arduino-ESP32 3.3.11: [espota.py](https://github.com/espressif/arduino-esp32/blob/3.3.11/tools/espota.py) nosūta faktiskā faila izmēru; [ArduinoOTA.cpp](https://github.com/espressif/arduino-esp32/blob/3.3.11/libraries/ArduinoOTA/src/ArduinoOTA.cpp) izsauc Update.begin pirms datu savienojuma; [Updater.cpp](https://github.com/espressif/arduino-esp32/blob/3.3.11/libraries/Update/src/Updater.cpp) izvēlas atšķirīgu OTA app nodalījumu un noraida failu, kas pārsniedz tā izmēru, pirms rakstīšanas. Native guard darbojas autorizētās OTA ietvaros, nevis kā read-only izmēra pieprasījums. Arī neveiksmīga invitation/auth/begin var izsaukt esošo pump OFF/error apstrādi. Jebkura kļūda vai neskaidrs rezultāts patērē autorizāciju: STOP, bez retry vai automātiskas atkopšanas.

Pēc veiksmīgas OTA atkārtoti verificēt precīzu firmware SHA, OFF, savienojumus, svaigu uptime un jauno `OTA slot bytes:` lauku. Tas ir nākamā OTA nodalījuma novērojums, nevis iepriekšējā nodalījuma mērījums. Fizisko OFF joprojām nepierāda software statuss.

Ja pēc jau verificēta build main ir mainīta tikai šī OTA procedūras dokumentācija, jauns build nav vajadzīgs: explicit LIVE autorizācija piesaista iepriekš uzbūvēto exact source SHA un artefakta SHA-256. Pirms OTA pierādīt, ka main kopš build SHA atšķiras vienīgi ar šo dokumentācijas labojumu, un lokālais checkout/helperis paliek clean uz build SHA. Jebkādas citas izmaiņas bloķē šo izņēmumu. Nemainīt partition table, bootloader vai NVS ar šo OTA plūsmu. Neuzskatīt automātisku rollback par garantētu.

Esošais `esp32_ota` ceļš paliek legacy; tas neaktivizē HA 45 s kandidātu. Kandidāts joprojām ir hard-inhibited; #75 pārskatītais 45 s termiņš ir atkarīgs no funkcionējoša ESP32/interrupt/GPIO/releja ceļa, nevis garantēta fiziska robeža aparatūras atteices gadījumā. Papildu ražošanas taimeris nav paredzēts. #75/#2 izolētās kvalifikācijas, fiziskās montāžas un NVS prasības paliek spēkā. Atteikšanās no rezerves plates neatceļ šīs prasības. NVS testa attēlu nedrīkst ierakstīt esošajā platē. Atsevišķs autorizēts OTA uz esošo ierīci iespējams tikai pēc konkrētās legacy versijas preflight un artefakta pārbaudes; sūkņa barošanas izolācija un cilvēka klātbūtne restartēšanas laikā ir nepieciešama, ja fizisks OFF nav citādi pierādīts.

**Kandidāta Wi-Fi boot/connectivity smoke (#75):** atsevišķs, ierobežots tests ar visiem izpildmehānismiem fiziski atvienotiem un īpašnieka pieņemtu manuālas atkopšanas risku. Skat. [preflight](docs/HA_CUTOFF_BENCH_PREFLIGHT.md). `scripts/ota_upload_candidate_once.py` izmanto tikai exact pārbaudītu kandidāta app artefaktu, piesprausto Arduino 3.3.11 uploaderi bez atkārtota invitation/auth vai MD5 fallback. `--help` rāda exact source/helper/artifact/slot binding. Nepieciešama atsevišķa STRICT LIVE autorizācija; nav release, NVS bootstrap, sūkņa komandu vai phase A/B. Legacy ceļš nemainās.

Ražotāja atsauces: [ESP-IDF 5.5.5 OTA](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/system/ota.html), [NVS](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/storage/nvs_flash.html). OTA lietojumprogrammas nodalījums un NVS ir atšķirīgi; lietojumprogrammas OTA nav NVS inicializācija.

## Svarīga robeža

Šis repozitorijs dokumentē un glabā kodu. **CI vai parasts Git merge nedrīkst automātiski ieslēgt sūkni vai veikt OTA uz dzīvo ierīci.** Fiziskas darbības jāpalaiž atsevišķi un apzināti.

## Aktuālie TODO

- Fiziskās montāžas reference: [`docs/PHYSICAL_WIRING_VERIFICATION.md`](docs/PHYSICAL_WIRING_VERIFICATION.md). Obligāta fotografēšana atcelta pēc īpašnieka lēmuma; NO ir vēsturiskais fail-safe dizains, faktiskā montāža nav neatkarīgi verificēta.
- [x] Claude-era vēsturē atgūts pierādījums, ka tika uzlikts `1N5408 + 100nF + 470µF` back-EMF/decoupling komplekts.
- [x] Claude-era vēsturē atgūts vismaz viens ~15 s post-fix sūkņa tests, kur ESP32 nepazuda un sūknis korekti atgriezās OFF.
- Ja aparatūra mainīta, pārbaudīt faktiskos pieslēgumus un polaritāti pirms attiecīgās aktivizācijas; sūkņa tests tikai ar owner autorizāciju.
- [ ] Pārbaudīt pašreizējo 15 sensoru veselību; vecie `Puķe 8`/`puke_5` unavailable gadījumi ir vēsturiski, nevis current status.
- [ ] Pēc gala montāžas pārvietot MUX `S1` no GPIO12 uz GPIO25 un **tikai pēc fiziskā vada pārlikšanas** mainīt firmware.
- [ ] No dzīva RPi5 paņemt aktuālo Telegram/HA bridge, `balkons-log` un `laistisana.sh`, sanitizēt un tikai tad pievienot repo.

## Vēsturiskie materiāli

Claude raw sarunu eksports netiek glabāts šajā repo: tas saturēja akreditācijas datus, draftus un novecojušus sistēmas stāvokļus.

Visa atgūtā, sanitizētā projekta zināšanu bāze tagad ir: **[`docs/HISTORICAL_KNOWLEDGE_BASE.md`](docs/HISTORICAL_KNOWLEDGE_BASE.md)**.

Tur ir arī īpaša sadaļa ar superseded/pretrunīgiem faktiem (`NC` → `NO`, vecais 600 s limits → current 180 s, vecais Telegram-on-ESP32 modelis → RPi5 bridge u.c.), lai nākamajos čatos nebūtu jāmeklē ZIP arhīvā.
