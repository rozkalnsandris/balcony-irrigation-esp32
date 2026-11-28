# HA candidate #75 — isolated bench and independent cutoff preflight

SOURCE-ONLY plan. No test execution, flash, broker publish, wiring change, HA change or pump activation is authorized. This plan does not establish a deploy-ready artifact. Keep the HA reference hard-inhibited. Issue #2 remains open.

## Evidence baseline and remaining gap

Current protocol binding: ESP32 PR #81 merged at `98538aef63b2da14e3f0e90efb75f5c64c2d1f7e` (exact PR-head firmware CI and policy checks passed); RPi5_main PR #1566 merged at `119c5e1f072f9a49bbee645a87e6ee20a6c51bd6` (exact PR-head Validate and policy checks passed). See `docs/LOCAL_WATERING_CONTROLLER.md`. The single non-retained `water45:<10 decimal Unix seconds>` request supersedes the historical ticket/offer/start wire; HA uses QoS0, firmware owns moisture and the durable day marker. Both sources are inhibited. These are source bindings, not installed-state or exact future bench-artifact evidence.

At main `f8d7c54694a22c77bfeb93c3714d65e28c648a74`, PR #77 merged, exact-main firmware CI run 45569724050 and policy run 45569724384 passed. Job 139053208149 reports the rebuilt cache-safe SDK and selected ISR helpers in IRAM, guard in DRAM; ELF SHA256 `8678f15dddf20af1b19d8d2d49dbed9ccb72b4ef7c498d5cd31531b02e4badbc`. This is a historical build-only receipt, not a downloadable or deploy-approved image. Revalidate the actual future bench revision/artifact.

Focused disassembly: callback writes GPIO26 OFF and returns false; driver calls HAL counter capture and critical-section helpers, then the registered callback. FreeRTOS critical sections call esp_cpu_compare_and_set, use ROM _xtos_set_intlevel and internal nesting state; assertion paths reference Flash rodata and __assert_func. HAL capture waits for peripheral completion; spinlock acquisition can wait. Selected placement does not prove every path or bounded worst-case IRQ latency. Do not disable assertions or alter SDK safety options to manufacture a pass. A future exact-artifact review must resolve interrupt dispatch, indirect targets, literal/data paths, and classify abnormal paths as controller faults covered by independent protection, not normal cache-safe proof.

## 1. Required owner-supplied evidence before any powered bench action

- Separate spare ESP32 Dev Module, physically disconnected from all irrigation wiring, with a unique verified board/serial-port identity. No production ESP32, relay/pump, valve, or production power path connected. If no spare board is available, STOP; do not repurpose the live controller.
- Photo or local inspection confirming motor supply disconnected, isolated current-limited low-voltage test supply, suitable 3.3 V logic analyzer or scope with common reference and known timebase accuracy, non-actuating indicator/dummy load if needed. No mains work. Human present, accessible physical power disconnect.
- Isolated bench network and test-only broker/account; no routing or bridge to production, no production credentials, no HA/Telegram automation. Verify isolation independently before connecting the candidate. The CI secrets example alone is not evidence of network isolation. No retained commands.
- Exact clean source revision, resolved pinned toolchain/packages, reviewed local bench configuration (no secret values in receipts), disposable checkout and separate PlatformIO core per existing candidate CI recipe. Candidate environment only, no OTA. Build once, record ELF and each required flash-image digest, address/partition manifest, device identity and matching SDK/link checks. Verify that artifact, not a later rebuild. CI's example-credential image is not automatically a usable bench image.
- A reviewed bounded test procedure with exact artifact/target and separate STRICT owner authorization before flash, MQTT test command, powered fault injection or test-device mutation. No generic upload, no production credentials, no auto retry. No fault-injection hooks in production firmware. If a controlled fault requires an instrumented harness, review it separately and mark its results non-equivalent to the unmodified candidate.

## 2. Bench acceptance matrix (plan only; NOT RUN)

Two separate phases, neither authorized by this document:

- **A: unmodified inhibited candidate.** `kLocalReleaseApproved = false` prevents GPIO ON and pre-start notice. Every case must have zero ON pulses; positive admission can at most reach a refused start after durable reservation and scan. A zero-pulse trace alone cannot distinguish a correct rejection from an unreachable path. Use independently reviewed read-only observation or a separately reviewed diagnostic harness to distinguish the relevant branch. Do not infer timer cutoff from an inhibited run.
- **B: future guarded-start dummy-load artifact.** Not available or authorized. Requires a separate reviewed bench-only source/build outcome, exact artifact, independent dummy-load cutoff and isolation evidence before any powered test. Never change the release literal in the current candidate or use an ordinary production image as a shortcut. Positive ON/cutoff results from a diagnostic build are not equivalent to the unmodified candidate.

### A — local admission and persistence

Before any powered work, review clock/Arduino callback integration and a bounded, separate NVS bootstrap/observation procedure. The current source cannot initialize a missing record. No arbitrary flash erase, time manipulation, seed or fault injection is authorized. Where fixtures require those operations, mark NOT_RUN until separately reviewed and authorized. Use synthetic native tests first; never bypass the first verified boot-day inhibit to accelerate a real test.

| Case | Required observation (all GPIO OFF) |
| --- | --- |
| Boot, reset, power cycle, first verified local day | No unintended pulse; unsynchronized clock and first verified local day block admission, including reset after an interrupted reservation or STOP. |
| Clock and calendar | No sync, invalid clock, observed rollback/jump, stale sync (>2 h without a new observed event), wrong local day, midnight and 23/25 h DST boundaries: reject invalid windows. Valid next day only with verified time, eligible durable marker and no STOP latch. Delayed callback and unsampled jumps remain separate limitations. |
| Request format and freshness | Existing HA command route only; exact 18 bytes and decimal timestamp, non-retained; reject legacy ON/ticket/start, wrong topic, retained, malformed, future, previous-day and age >=5 s (integer seconds), queue age >=5 s and obsolete STOP epoch. Final start eligibility additionally requires age <4 s and queue age <4.9 s. No retry/extension. Timestamp is not authentication. |
| NVS reservation | Missing namespace/key, wrong type, zero, future/same day, observed decreasing value, read/write/commit/readback failure: no start. On an eligible day, reserve and read back before scan, consume day even if wet, scan fails or start refused. Repeated same-day request cannot reserve again. Verify power-loss/reset boundaries without assuming successful API return proves durability. |
| Fresh scan | Ten channels in order 1,3,4,5,6,7,8,9,10,12, complete in <2 s; M blocks; <=2 U counted wet, >=2 D and W+U<8 (at least three D). Include incomplete scan, invalid category, two vs three D and two vs three U. Retained HA moisture is not an admission input. |
| Cancellation / connectivity | STOP before request arrival, during reservation, scan and immediately before final guard; delayed first delivery and duplicates after STOP; disconnect/reconnect and stale queued request. Verify no late ON, STOP latch until reset, attempted day persistence when permitted, boot-day inhibit after reset. No assumption that a lost STOP reached the ESP32. |
| Positive admission path with hard inhibit | On an eligible later day with known valid store/clock and qualifying fresh scan, reservation and scan can complete; start is refused by release gate. No pre-start notice or GPIO low. Missing observation means UNKNOWN, not PASS. |

### B — future hardware guard and cutoff

| Case | Required observation (isolated dummy load only) |
| --- | --- |
| Boot/reset and power loss/restoration | No unintended low/ON pulse; reset itself cannot grant admission. |
| One eligible fresh local request | Exactly one low interval, high by original scan-start deadline; no second ON or extension from duplicate/legacy command. |
| Final admission expiry, arm failure or alarm before ON | No low pulse; no late ON after cancellation; old alarm/callback reconciled before another eligible day. |
| STOP before/during ON; repeated STOP | OFF without late ON; observe epoch, day persistence and reset boundary separately. |
| Network loss, application-loop stall near deadline | No extension; observe GPIO cutoff even while application task is stalled if interrupts remain operational. Distinguish cooperative OFF from timer-driven OFF. |
| Flash-cache-disabled interval across deadline | Observe OFF during independently evidenced cache-disabled interval; no Flash-dependent logging used as proof. Separately reviewed isolated mechanism only. |
| Interrupt masking/core halt/reset or driver uncertainty | GPTimer cannot establish protection here; verify separate independent cutoff on dummy load. |

Measure independently of logs. Capture active-low GPIO26 before reset, actual scan-start reference, timer deadline, edge, instrument uncertainty and exact artifact. Software telemetry is not physical feedback; no wire ACK exists in this protocol. Without independent scan-start/alarm observation report only measured GPIO low duration, not scan-start deadline or ISR latency. A cooperative OFF trace cannot prove interrupt cutoff. Require observed maximum plus measurement uncertainty within the applicable bound; finite samples are not a worst-case guarantee. Preserve failures and ambiguous traces. Any failure/ambiguity ends the authorized batch under its reviewed physical power-disconnect procedure; no automatic repeat/reflash. Do not execute either phase on production irrigation equipment.

## 3. Independent physical cutoff — selection requirements, no chosen hardware

Preferred minimal architecture: a separately timed normally-open series power-interrupting element independent of ESP32 GPIO/software, in addition to the existing NO relay. This is a functional block description, not a wiring diagram. Its own supply/control failure must default OFF. It must interrupt the actual motor supply even if the ESP32 output remains ON or the existing relay contacts weld. A timer that merely sends MQTT OFF or drives the same welded contact is insufficient.

Require a one-shot maximum ON window with no extension or retrigger during the window. After timeout/fault, inhibit re-energization on held input, input chatter, ESP32 reboot or loss/restoration of timer supply. Rearm must be independently controlled and demonstrated safe; a software-controlled reset or cyclic interval mode alone is insufficient. No automatic rearm policy is selected here. The additional contact can also fail; a single ordinary timer relay is not a certified safety system or proof against arbitrary simultaneous failures.

Before choosing a timer or switching element, record the actual motor/supply voltage, steady current and documented or safely established startup/stall current, existing relay model and DC inductive ratings, suppression placement, independent supply/trigger behavior, environment and enclosure. R385/12 V is historical; it is not a verified load rating. Use manufacturer DC motor/inductive load and inrush ratings, suitable protection and release-time data; an AC or resistive-current label alone is insufficient. An approved circuit must also account for stored energy and suppression-related release delay. Require competent electrical review of the exact low-voltage circuit; no wiring or purchasing decision from this plan.

Timing acceptance must include maximum positive timing error over the full selected range, supply/temperature tolerance, trigger and switching/release delays, residual motor energy/flow as applicable, and measurement uncertainty. For a 45 s physical ON-duration bound, the sum of nominal interval and all worst-case positive delays/errors must be <= 45 s. A nominal 45 s dial setting is not acceptable evidence.

The candidate's software deadline is stricter in origin: 45 s from scan start, with a private single-use permit and provisional 1 s margin; the old network ticket is gone. A separate timer started at physical ON does not automatically enforce the scan-start deadline. If the physical requirement also covers scan-start timing, independently anchor the cutoff at/before scan start, or subtract a proven maximum scan-to-ON delay (including clock error) from the external budget. The request freshness windows and former 10 s ticket TTL are not a proven physical scan-to-ON maximum. No numeric timer setting is approved; preserve the 45 s requirement and establish the actual budget before selecting hardware. Owner must review the resulting duration/independent rearm tradeoff after actual ratings and timing evidence.

## 4. Release gates and evidence receipt

1. #2 pump-OFF photo checklist: COM/NO/NC, motor path, suppression and current supply/relay ratings. No energized rewiring.
2. Independent cutoff model, datasheet and reviewed topology, timing budget and reset/rearm proof; isolated dummy-load tests with held trigger, repeated input, supply loss/restoration and simulated stuck existing contact on the bench only. No live pump.
3. Review NVS bootstrap, clock integration and observation before phase A. Exact inhibited candidate build and phase A traces; later separately reviewed phase B artifact and traces, with normal ISR call/data paths and abnormal paths resolved. Finite trace tests alone cannot prove a universal bound.
4. Separately review actual motor-power integration and commissioning with exact authorization, person present and physical disconnect. Until then, no production flash, HA pin change, arm enable, scheduler or MQTT/pump actuation. RPi5_main #1566 supersedes #1561 and retains all five hard inhibits.

Receipt fields: source SHA, artifact hashes, board alias, isolation verified, measurement instrument/accuracy, phase A/B, test case, expected/observed admission branch or UNKNOWN, clock/store/day/epoch evidence (sanitized), trace ID, observed maximum and uncertainty, result PASS/FAIL/NOT_RUN/UNKNOWN, physical cutoff model/rating/timing/rearm evidence, mutation receipt. Record only public-safe values. Current status: **PLAN_ONLY / BLOCKED_MISSING_PHYSICAL_AND_BENCH_EVIDENCE**. No board, instrument, cutoff part, bootstrap procedure, phase B artifact or installed state verified. No powered test run.

## References (manufacturer documentation)

- ESP-IDF v5.5.5 GPTimer, one-shot, power management and cache safety: https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32/api-reference/peripherals/gptimer.html
- ESP32 reset, pin and power design: https://docs.espressif.com/projects/esp-hardware-design-guidelines/en/latest/esp32/schematic-checklist.html
- OMRON interval vs other timer modes: https://www.ia.omron.com/support/guide/13/classifications.html
- OMRON timing tolerance, load ratings and suppression cautions: https://www.ia.omron.com/product/cautions/13/precautions_for_correct_use.html
- OMRON environment, contact and inductive-load precautions: https://www.ia.omron.com/product/cautions/13/precautions_for_safety_use.html

References establish design constraints, not suitability of an unselected part or verified physical safety.
