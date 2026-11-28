# Simplified local watering candidate (#79)

Source design and native admission policy only. No installed firmware, MQTT
subscription, HA configuration, device or physical behavior changes. The old
HA bounded reference stays inhibited; #75 and #2 remain open.

## One owner for each decision

HA handles the schedule (11:00 Europe/Berlin), current weather/frost checks
and Telegram. It sends one non-retained request, never repeats ON and does
not evaluate retained moisture as permission. ESP32 performs a fresh complete
ten-sensor scan, owns the daily attempt marker, decides whether to start,
enforces STOP and the existing 45-second scan-start cutoff. No extra service.

Proposed wire: one exact `water45:<10 decimal Unix seconds>` on the existing
HA command route, after a successful weather check. No duration argument,
offer/ticket roundtrip or separate start. Existing OFF/STOP remains
independent. Timestamp is freshness evidence, not authentication. Only the
reviewed sole publisher may send this request; no retained messages, no
automatic retransmission by HA and no legacy or alternate start bypass.
Existing telemetry may report software state; no missing response authorizes
another request. The current firmware does not implement this wire.

## Native policy increment

`include/local_watering_policy.h` parses the exact request and runs a
single admission sequence: verify clock/readiness/queue age/STOP epoch,
reserve the day durably and read it back, collect the fresh ordered scan,
apply the existing moisture thresholds and request the guarded start once.
A wet, canceled, failed or refused attempt consumes its day if reservation
was completed. M blocks, up to two U count as wet, at least two D and
W+U<8 (at least three D for ten samples). No policy relaxation.

The pure code is exercised by `test/test_local_watering/test_main.cpp` in
the existing native test suite. Test doubles are not a real clock, NVS or
hardware cutoff. The policy is deliberately not called by main.cpp yet.

## Integration and release

Use the existing scan and GPTimer guard, not another timer or protocol.
The adapter must prove synchronized Europe/Berlin clock, detect rollback,
supply ordered local-day and DST boundaries, enforce a durable monotonic
day reservation/readback (including restart and STOP inhibition), and
never initialize absent/corrupt state from a request. An explicit bootstrap
must block the current day. A STOP while pending must cancel it and prevent
delayed first delivery; a storage/clock error must inhibit starts, not
silently allow a retry. The final guard rechecks request freshness, day,
epoch, readiness and remaining scan-start budget immediately before ON.
GPIO OFF, cutoff and STOP behavior must remain intact. Only after real
adapter review and candidate build evidence can this replace the old
build-only protocol. Legacy environments remain unchanged.

Do not weaken #75/#2, the independent cutoff or HA #1561 hard inhibits.
Physical evidence, isolated tests, sensor calibration, exclusive publisher
and scheduler migration, and separate owner release authority are still
necessary. This is not a deploy-ready candidate or approval to flash.
