# Simplified local watering candidate (#79)

Build-only firmware candidate integration. No installed firmware, HA
configuration, device or physical behavior changes. Candidate starts are
hard-inhibited in source. The matching HA reference (RPi5_main PR #1566,
merged source `119c5e1f072f9a49bbee645a87e6ee20a6c51bd6`) retains all five
hard inhibits; the #75 acceptance-scope documentation merged in PR #90, but device qualification and release are outstanding. The standalone photo task #2 is retired; actual physical evidence remains required for candidate release.

## One owner for each decision

HA handles schedule (11:00 Europe/Berlin), current weather/frost checks and
Telegram. ESP32 performs the complete fresh ten-sensor scan, owns the daily
attempt marker, decides whether to start and enforces STOP and the existing
45-second scan-start cutoff using the existing GPTimer. No extra service or production timer. The revised #75 scope is controller-dependent; interrupt loss, controller/output failure or welded contacts can defeat physical motor cutoff. No unconditional physical 45-second bound is claimed.

Candidate wire: one exact `water45:<10 decimal Unix seconds>` on the existing
HA command route, non-retained, after a successful weather check. No duration
argument, offer/ticket roundtrip or separate start. The old ticket/offer/start
wire is no longer accepted in this candidate. Legacy/default/OTA environments
remain unchanged. Existing OFF/STOP is independent.

Timestamp is freshness evidence, not authentication. Require the reviewed
sole publisher; no automatic retransmission by HA and no alternate start
bypass. Existing telemetry describes software state, not physical feedback.
No missing response authorizes another attempt.

## Integrated admission

Verify clock/readiness/queue age/STOP epoch; reserve the local day and read
it back; collect fresh ordered samples; apply existing moisture thresholds;
request a guarded start once. A wet, canceled, failed or refused attempt
consumes the day if reservation completed. M blocks, up to two U count as
wet, at least two D and W+U<8 (at least three D for ten samples). No policy
relaxation. Existing GPTimer and private single-use permit are reused; the
permit never travels over MQTT.

The candidate registers the SNTP notification callback before configuring
CET/CEST. The callback records a monotonic uptime-second event (encoded as seconds + 1);
negative or unrepresentable uptime is invalid. The loop accepts only a
same/adjacent-second event (less than two seconds of actual callback-to-read
delay) and measures the two-hour age from the callback's rounded-down tick,
not from its consumption time. A delayed event latches a clock fault. The
loop compares
observed wall time with monotonic uptime and refuses observed rollback or
large jumps. A recent observed sync is required. Day boundaries use local
midnight and the next local midnight, including 23/25-hour DST days. This
does not authenticate time, bound all unsampled jumps or prove actual sync
latency before the callback; a concurrent clock change between observations
remains unproven. Every reboot blocks the first verified local day, conservatively
covering reset before a STOP marker or reservation can be committed.

NVS namespace `localwatering`, u32 key `blockedday`: read an existing
record, require a monotonic day increase, commit and reopen for readback.
Missing, invalid or failed state inhibits; no request initializes or erases
the store. The day key is tm_year * 366 + tm_yday + 1; it is ordered rather
than a Unix day number. The normal candidate has no enabled bootstrap path. A separate date-bound OTA-only commissioning source proposal is described below; no device write is authorized. The default Arduino NVS
partition may be automatically erased during framework startup on certain
initialization errors; an absent marker then blocks admission. See the
bench preflight for the pinned source audit and provisioning constraints. A
successful readback is not a power-loss experiment.

Candidate `/statuss` includes `NVS blockedday:` with `present <u32>`,
`missing`, `type_mismatch`, `zero`, `read_error` or `not_read` (pump
running or OTA in progress). It opens only the existing namespace
`localwatering` in `NVS_READONLY`, reads the single typed key and closes
the handle. It does not initialize storage, alter the admission store's
fault/high-water state, sample the admission clock or grant permission.
A positive integer is only the stored ordinal, not an eligible day or
proof of storage durability. No other keys are reported. This diagnostic
requires a separately authorized firmware transfer before it exists on
the device; it is not NVS commissioning or phase A/B qualification.
See the pinned ESP-IDF NVS API reference below.

STOP forces GPIO OFF in the existing callback, latches an inhibit until
reset and attempts the current-day marker write in the main task if the
clock and store allow it. Reset does not permit another attempt that day.
The final guard checks request/day/epoch/readiness, the reserved day and
the original scan-start budget; the 1-second wall-time and 100 ms queue
slack are conservative. The existing hardware guard remains unchanged.

## Existing-board NVS commissioning — OTA only (source proposal)

The inhibited diagnostic firmware from #91 reported `NVS blockedday: missing`
on 2026-12-10; that is not proof of partition health. #92's MQTT seed
design is superseded: a sanitized live Mosquitto projection showed password
authentication but no ACL file, auth plugin or include directory. It does
not establish exclusive HA publication rights. Do not deploy the #92
commissioning binary or introduce new MQTT credentials, topics or services.

The normal candidate remains hard-inhibited and never seeds a missing key.
A separate explicitly authorized commissioning OTA artifact uses the existing
`BALCONY_NVS_BOOTSTRAP_DAY` build flag, zero by default. Bind the nonzero
verified Europe/Berlin day, exact source/artifact, target and explicit
first-boot write authority. In this special image only, reject all ordinary
watering requests and all MQTT commissioning requests, while preserving
OFF/STOP GPIO and the latch. Ordinary STOP persistence is disabled only
in this non-actuating image, so no unrelated marker is written.

Use the existing ESP-IDF OTA first-boot state as the single-use authority
rather than a new persistent NVS attempt key. The pinned Arduino 3.3.11
source has a weak C-linkage `verifyRollbackLater()` hook; its default false
confirms PENDING_VERIFY at init. Override only for the date-bound image
to defer normal OTA confirmation until the existing loop observes verified
clock/day, cutoff ready, Wi-Fi, relay OFF and no STOP or OTA in progress,
within 180 seconds of monotonic uptime. A nonzero build requires SDK
rollback support and excludes SDK anti-rollback. No change to bootloader,
partition layout, eFuse, broker or credentials. Actual device rollback
configuration must still be verified; SDK headers alone are not proof.
No alternative seed path if PENDING_VERIFY is absent or uncertain.

On the first eligible loop observation, consume the RAM attempt latch.
Require the running partition state to be `ESP_OTA_IMG_PENDING_VERIFY`.
Confirm the running app with `esp_ota_mark_app_valid_cancel_rollback()`
and require readback `ESP_OTA_IMG_VALID` before any NVS seed. Recheck
verified clock/day, uptime, OFF and STOP/OTA conditions immediately
after confirmation. Only then invoke the existing namespace-scoped
helper to seed a missing u32 `localwatering/blockedday` once, commit and
read back. Never overwrite an existing (including zero or wrong-type)
marker or erase a partition. Any failure or uncertain result is terminal
for this attempt, with no automatic retry. On reboot the consumed VALID
state cannot authorize another seed; with the installed rollback-enabled
bootloader, a reset before confirmation follows its existing rollback
semantics rather than repeating first-boot commissioning. This behavior
requires actual target verification; do not deliberately reboot, roll
back or recover after an uncertain result. An invalid or expired clock,
STOP, no PENDING_VERIFY, failed confirmation or failed readback cannot
seed. Date and uptime are eligibility conditions, not authentication.
The authorized authenticated OTA transfer selects the special artifact;
no claim of cryptographic signed firmware or authenticated SNTP is made.

The status retains the compiled day, outcome and raw NVS key. A successful
readback is not proof of power-loss durability. Before any LIVE use, verify isolation, host/device clock and the exact
artifact. The full board partition/security/rollback and recovery evidence
remains required for qualification and release. A narrowly scoped
Wi-Fi-only commissioning acceptance is proposed below; it does not claim
that full qualification has passed. The one composite
authorization must explicitly cover OTA, the deferred ordinary OTA
confirmation and the one scoped first-boot NVS write, including the
pre-confirmation reset/rollback risk. No MQTT publish is required for the
seed itself. Keep all HA release gates inhibited and motor disconnected.
After success the inhibited commissioning image may remain idle until
the next separately authorized ordinary candidate transfer; never use
it for production watering. The separate exclusive HA publisher issue
remains a production-release gate, not a prerequisite for this OTA-only
seed. Phase A/B and physical release are not complete.

References: [ESP-IDF 5.5.5 OTA state/rollback](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/system/ota.html)
and [NVS API](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/storage/nvs_flash.html).
The pinned Arduino source hook and build SDK headers were inspected
read-only; no device bootloader or persistence behavior was tested.

## Wi-Fi-only commissioning acceptance — one isolated board

Evidence receipt, 2026-12-12 (Europe/Berlin): the owner reported all
actuator/control paths physically disconnected, human presence and HA
watering disabled. The host preflight observed the Hermes watering job
paused, legacy bot inactive, target/slot match and scoped firewall. The
one separately authorized application-only OTA transferred source
`a94ce99acf7dfefba4c019638af4e45b09e55099`, application SHA256
`a2706b2e4f1cc9348e31d96e799fd28cd56197200ba1df3899f75a96a2c36b6a`
(1052992 bytes), transport RC=0. At 07:28:14 the owner supplied fresh
/statuss with that exact revision, Wi-Fi/MQTT connected, uptime 9 min,
software OFF, HA candidate inhibited, 1310720-byte next OTA slot,
`NVS blockedday: missing`, `OTA state: VALID`, boot match yes, SDK app
rollback enabled and SDK anti-rollback disabled.

The prior ordinary image was
`1c2d56d3ba364e03734f9a0834dae1dc28869ab4`. Its source has no explicit
OTA-state confirmation path. The exact build workspaces have matching
pinned Arduino 3.3.11 Updater.cpp and esp32-hal-misc.c hashes; the
updater selects the new application with esp_ota_set_boot_partition(),
and ordinary initArduino confirms only a PENDING_VERIFY image. ESP-IDF
5.5.5 documents NEW -> PENDING_VERIFY in the rollback-enabled bootloader
and VALID after confirmation. The successful observed new-image VALID
state is consequently strong operational evidence for the normal
first-boot confirmation path, not a direct readout of installed
bootloader options, eFuse state, signature policy or the ability to
recover after a failed boot. Both inspected ordinary application
headers report secure_version=0. No forced reset or rollback test was
performed. A known-good recovery application artifact was hash-checked
on the host, not actually restored.

Proposed limited acceptance (requires explicit owner acceptance of the
residual uncertainty in addition to the later exact composite LIVE
authorization): accept this observed OTA evidence instead of demanding a
USB inspection or another diagnostic OTA solely for the **inhibited,
date-bound NVS commissioning** attempt on this same board. No waiver
for qualification, physical cutoff, production watering or recovery
verification. Owner must confirm manual recovery access/ability and
accept possible loss of Wi-Fi access, failed rollback and manual
reprogramming if needed. No claim that a recovery file alone establishes
that ability. If manual recovery cannot be undertaken, remain BLOCKED.

Before that one attempt, revalidate the exact current ordinary runtime,
software OFF, missing key, VALID/boot match, next-slot size, current
local day and time, isolation, disabled HA/scheduler and target identity.
Build and verify a single exact inhibited commissioning artifact for
that day, with the same pinned toolchain/SDK, secure_version=0, rollback
support and anti-rollback disabled; verify the strong deferred-confirmation
hook in the actual ELF, bootstrap day and all existing contract checks.
Do not install bootloader, partition table, credentials or other data.
Bind the artifact and day, OTA confirmation, one scoped NVS write and
pre-confirmation reset/recovery risk to the separate composite LIVE
authorization. Retain the actual PENDING_VERIFY check, confirmation and
VALID readback before the seed, all clock/OFF/STOP and uptime gates,
single-use semantics and no retry. If PENDING_VERIFY is not observed,
do not seed. No deliberate reset to demonstrate rollback.

After the attempt, require fresh status with exact commissioning
identity/day, successful scoped seed outcome, matching typed marker,
VALID, boot match and OFF. An ambiguous result is STOP; do not retry,
reboot or reflash automatically. The image remains inhibited and
physically isolated. Restoration of an ordinary candidate, phase A/B
and eventual release remain separate reviewed steps.

## Release boundary

`kLocalReleaseApproved = false` prevents candidate pre-start notice and
GPIO ON. An isolated, correctly provisioned build-only candidate can still
exercise admission, scanning and NVS writes; it is not an approved image
for a production device. The separate existing-board Wi-Fi boot/connectivity smoke in the bench preflight permits only a separately authorized, physically disconnected, hard-inhibited transfer and status verification; do not send admission or pump commands. It is not phase A/B or a release.
The native tests cover policy and synthetic adapter inputs, not actual
SNTP, NVS persistence, reset behavior or physical cutoff.

Before release: verify actual clock behavior with the pinned Arduino build,
review/authorize a separate NVS bootstrap artifact and procedure and power-loss/STOP behavior, exact artifact and updated
isolated test matrix for local requests, verified controller-dependent timing/cutoff and actual motor/NO relay installation, sensor calibration, publisher exclusivity and HA migration. The
updated #75 plan in `docs/HA_CUTOFF_BENCH_PREFLIGHT.md` separates inhibited
admission/persistence tests (phase A) from a future separately reviewed
hardware guard dummy-load artifact (phase B). Neither is authorized or run.
Owner accepted the revised #75 controller-dependent claim for source review on 2026-12-09. See section 3 of the bench preflight for residual faults outside the claim. Preserve all runtime guards, tests and HA #1566 hard inhibits; no production release is authorized.
Separate owner release/LIVE authorization remains necessary.

## Manufacturer references

- ESP-IDF 5.5.5 system time, SNTP notification API and timezone handling:
  https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/system/system_time.html
- ESP-IDF 5.5.5 NVS namespace/read/commit/error/power-loss semantics:
  https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/storage/nvs_flash.html

These references support the API choices, not verified device behavior.
