#!/usr/bin/env python3
"""Check candidate cutoff wiring and report actual build support (never run firmware)."""

import argparse
import hashlib
from pathlib import Path
import re
import subprocess


def require(condition, message):
    if not condition:
        raise SystemExit("HA cutoff contract: FAIL: " + message)


def source_contract():
    source = Path("src/main.cpp").read_text(encoding="utf-8")
    runtime = Path("include/ha_cutoff_runtime.h").read_text(encoding="utf-8")
    start = source.split("bool startPump(uint32_t seconds) {", 1)[1].split(
        "uint32_t extendPump", 1)[0]
    order = ["boundedCutoff.sampleCount", "uint32_t now = millis()",
             "boundedGate.remainingMs(now)", "boundedCutoff.arm(",
             "boundedGate.claimFresh(millis())", "localStartCurrent()", "boundedCutoff.start()",
             "pumpRunning = true"]
    pos = -1
    for item in order:
        pos = start.find(item, pos + 1)
        require(pos >= 0, "missing ordered start step: " + item)
    require(re.search(r"#else\s+digitalWrite\(\s*RELAY_PIN,\s*RELAY_ON\s*\);\s*#endif",
                      start), "legacy ON must not be candidate ON")
    require(len(re.findall(r"digitalWrite\(\s*RELAY_PIN,\s*RELAY_ON", source)) == 1,
            "unexpected additional ON path")
    for a, z in [("void stopPump(", "void servicePump()"),
                 ("void requestUrgentPumpStop(", "void serviceUrgentPumpStop()"),
                 ("void serviceUrgentPumpStop()", "void servicePumpCriticalNetworkInput()"),
                 ("void forcePumpOffForOtaSafety()", "void setupOTA()")]:
        block = source.split(a, 1)[1].split(z, 1)[0]
        require("pumpRelayOff();" in block, a + " lacks synchronized OFF")
    require("if (!boundedCutoff.ready()) return;" in source,
            "unavailable cutoff must inhibit local request")
    require("if (!boundedCutoff.running())" in source, "start result must check latch")
    require("constexpr bool kLocalReleaseApproved = false;" in source,
            "local candidate must remain hard-inhibited")
    require("!boundedCutoff.ready() || !localStartCurrent()" in start,
            "local guard must precede pre-start network work")
    require("local_watering::run(request, adapter)" in source and
            "local_watering::decode(true, metadata.retained" in source,
            "local request must use strict decoder and admission")
    require("ha_bounded_watering::decode(" not in source and
            "publishBoundedReply" not in source and "T_HA45_REPLY" not in source,
            "old distributed start path must be absent")
    require("localStopInhibited = true;" in source and
            "persistLocalStop();" in source, "local STOP inhibition missing")
    local_runtime = Path("include/local_watering_runtime.h").read_text(encoding="utf-8")
    require("NVS_READONLY" in local_runtime and "nvs_commit" in local_runtime and
            "bootDayBlocked" in local_runtime and
            "esp_sntp_set_time_sync_notification_cb" in local_runtime,
            "local clock or durable reservation contract missing")
    # Keep diagnostic reads independent of the admission store and clock.
    diagnostic = local_runtime.split("inline const char* readBlockedDayDiagnostic(", 1)[1].split(
        "// Commissioning primitive,", 1)[0]
    require(re.findall(r"\b(nvs_\w+)\s*\(", diagnostic) ==
            ["nvs_open", "nvs_get_u32", "nvs_close"],
            "diagnostic must only open/read/close one NVS handle")
    require('nvs_open("localwatering", NVS_READONLY, &h)' in diagnostic and
            'nvs_get_u32(h, "blockedday", &value)' in diagnostic,
            "diagnostic namespace, type or read-only mode changed")
    for result in ("missing", "read_error", "type_mismatch", "zero", "present"):
        require('return "' + result + '";' in diagnostic,
                "missing diagnostic outcome: " + result)
    require(not any(x in diagnostic for x in ("localDays", "localClock", "reserve(", "fault_", "lastSeen_")),
            "diagnostic must not change admission state")
    status = source.split("// /statuss", 1)[1].split("// /statistika", 1)[0]
    require(re.search(r"#if BALCONY_HA_BOUNDED_PROTOCOL[\s\S]*?"
                      r"if \(!pumpRunning && !otaTransferStarted\) \{[\s\S]*?"
                      r"local_watering::readBlockedDayDiagnostic\(day\)[\s\S]*?#else", status),
            "diagnostic must stay in candidate status, skipped during ON/OTA")
    require(source.count("local_watering::readBlockedDayDiagnostic(") == 1,
            "unexpected diagnostic call path")
    ota_diagnostic = status.split("// Read OTA metadata only", 1)[1].split(
        "    tgSend(", 1)[0]
    require(re.findall(r"\b(esp_ota_\w+)\s*\(", ota_diagnostic) ==
            ["esp_ota_get_running_partition", "esp_ota_get_state_partition",
             "esp_ota_get_boot_partition"],
            "OTA status must only read metadata")
    require("if (!pumpRunning && !otaTransferStarted) {" in ota_diagnostic and
            'otaDiagnostic += "not_read"' in ota_diagnostic and
            "err != ESP_OK" in ota_diagnostic and
            "ESP_OTA_IMG_PENDING_VERIFY" in ota_diagnostic and
            "ESP_OTA_IMG_VALID" in ota_diagnostic and
            "canStoreTrackedPayload(status.length() + otaDiagnostic.length())" in ota_diagnostic,
            "OTA diagnostic must preserve OFF/OTA, unknown/error and payload guards")
    seed = local_runtime.split("inline const char* seedMissingBlockedDay(", 1)[1].split(
        "// No initialization, erase, default or retry.", 1)[0]
    require(re.findall(r"\b(nvs_\w+)\s*\(", seed) ==
            ["nvs_open", "nvs_find_key", "nvs_close", "nvs_set_u32",
             "nvs_commit", "nvs_close"],
            "commissioning must be a single scoped write and readback")
    require('nvs_open("localwatering", NVS_READWRITE, &h)' in seed and
            'nvs_find_key(h, "blockedday", nullptr)' in seed and
            'found != ESP_ERR_NVS_NOT_FOUND' in seed and
            'nvs_set_u32(h, "blockedday", day)' in seed and
            'observed == day' in seed and
            seed.count("readBlockedDayDiagnostic(observed)") == 2,
            "commissioning must refuse overwrite and verify typed readback")
    require("#define BALCONY_NVS_BOOTSTRAP_DAY 0U" in source and
            "static_assert(kBootstrapDay == 0U || !kLocalReleaseApproved" in source,
            "commissioning must default off and exclude release")
    policy = Path("include/local_watering_policy.h").read_text(encoding="utf-8")
    require("decodeBootstrap" not in source + policy and "nvsseed:" not in source + policy,
            "MQTT commissioning command must be removed")
    require('extern "C" bool verifyRollbackLater() { return kBootstrapDay != 0U; }' in source and
            "CONFIG_BOOTLOADER_APP_ANTI_ROLLBACK" in source,
            "only commissioning may defer first-boot confirmation; no anti-rollback")
    boot = source.split("void serviceNvsBootstrap(", 1)[1].split("\n#endif", 1)[0]
    require(source.count("local_watering::seedMissingBlockedDay(") == 1 and
            source.count("serviceNvsBootstrap(") == 2 and
            "serviceNvsBootstrap(clockObservation);" in source and
            boot.index("bootstrapAttempted = true;", boot.index("// Consume the RAM latch")) <
            boot.index("esp_ota_mark_app_valid_cancel_rollback()"),
            "one loop-only attempt, latched before flash mutation")
    require("state == ESP_OTA_IMG_PENDING_VERIFY" in boot and
            "esp_ota_mark_app_valid_cancel_rollback() == ESP_OK &&" in boot and
            "state == ESP_OTA_IMG_VALID" in boot and
            "localClock.read(s);" in boot and
            "return local_watering::seedMissingBlockedDay(day);" in boot,
            "first-boot confirmation and fresh gate must precede seed")
    once = policy.split("const char* bootstrapOnce(", 1)[1].split("\n}", 1)[0]
    order = ["adapter.pending()", "adapter.consume()", "adapter.stillEligible(day)", "adapter.seed(day)"]
    require(all(x in once for x in order) and
            [once.index(x) for x in order] == sorted(once.index(x) for x in order),
            "durable OTA state must be consumed before seed")
    require(source.count("if (kBootstrapDay != 0U) return;") == 3,
            "commissioning must reject MQTT admission and normal STOP marker writes")
    require("if (!kCacheSafeSdk) return false;" in runtime, "SDK fail-closed gate absent")
    require("alarm.flags.auto_reload_on_alarm = false;" in runtime, "not a one-shot")
    require("count > armedFromCount_" in runtime, "counter progression not checked")
    require("claimBudgetMs_" in runtime, "claim expiry not checked at final gate")
    implementation = Path("src/ha_cutoff_runtime.cpp").read_text(encoding="utf-8")
    require("static bool onAlarm(" in runtime and "static bool IRAM_ATTR onAlarm(" not in runtime,
            "callback must not be an inline class definition")
    callback = implementation.split("bool IRAM_ATTR Guard::onAlarm(", 1)[1].split(
        "}  // namespace ha_cutoff", 1)[0]
    require("REG_WRITE(GPIO_OUT_W1TS_REG" in callback and
            "self->state_.alarm();" in callback and
            "portENTER_CRITICAL_ISR" in callback, "ISR does not force OFF and latch")
    require(not any(x in callback for x in ("mqtt", "Serial", "digitalWrite", "gptimer_stop",
                                            "new ", "malloc", "delay(")),
            "unexpected ISR dependency")
    print("HA_CUTOFF_SOURCE_CONTRACT=PASS")


def build_contract(log_path, elf_path, packages):
    log = log_path.read_text(encoding="utf-8", errors="replace")
    flags = set(re.findall(r"HA_CUTOFF_SDK_CACHE_SAFE=(YES|NO)", log))
    require(len(flags) == 1, "missing or contradictory actual SDK compile flag")
    require(elf_path.is_file(), "candidate ELF missing")
    support = flags.pop()
    print("HA_CUTOFF_ACTUAL_SDK_CACHE_SAFE=" + support)
    require(support == "YES", "candidate SDK still lacks cache-safe GPTimer")
    require("*** Copied compiled esp32 IDF libraries to Arduino framework ***" in log,
            "fresh HybridCompile library rebuild not observed")
    configs = sorted((packages / "framework-arduinoespressif32-libs" / "esp32").glob(
        "*/include/sdkconfig.h"))
    require(bool(configs), "rebuilt SDK configuration header missing")
    # The pinned IDF Kconfig selects OBJ_CACHE_SAFE via HANDLER_IN_IRAM.
    # The driver uses this option for internal-memory group allocation.
    keys = ("CONFIG_GPTIMER_ISR_CACHE_SAFE", "CONFIG_GPTIMER_ISR_HANDLER_IN_IRAM",
            "CONFIG_GPTIMER_OBJ_CACHE_SAFE")
    enabled = [path for path in configs if all(
        re.search(r"^#define\s+" + key + r"\s+1\s*$",
                  path.read_text(encoding="utf-8"), re.MULTILINE) for key in keys)]
    require(bool(enabled), "rebuilt SDK headers lack required options")
    print("HA_CUTOFF_REBUILT_SDK_HEADERS=PASS")
    binaries = sorted((packages / "toolchain-xtensa-esp-elf" / "bin").glob(
        "xtensa*elf-objdump"))
    require(bool(binaries), "objdump unavailable")
    symbols = subprocess.check_output([str(binaries[0]), "-t", "-C", str(elf_path)],
                                      text=True)

    def section(name, fragment):
        rows = [line for line in symbols.splitlines() if name in line]
        require(bool(rows) and all(fragment in line for line in rows),
                "missing or misplaced symbol: " + name)
        print("HA_CUTOFF_LINK_PLACEMENT=" + name + ":" + fragment)

    section("ha_cutoff::Guard::onAlarm(", ".iram")
    section("gptimer_default_isr", ".iram")
    section("boundedCutoff", ".dram")

    # Pinned ESP-IDF 5.5.5 gptimer_default_isr calls the HAL capture
    # helper and the FreeRTOS critical section pair before our callback.
    # Check exact C symbols, not substring matches (e.g. Compliance).
    raw_symbols = subprocess.check_output([str(binaries[0]), "-t", str(elf_path)],
                                          text=True)
    helpers = ("timer_hal_capture_and_get_counter_value",
               "xPortEnterCriticalTimeout", "vPortExitCritical")
    for name in helpers:
        rows = [line.split() for line in raw_symbols.splitlines()
                if line.split() and line.split()[-1] == name]
        require(len(rows) == 1 and any(
            field.startswith(".iram") for field in rows[0][1:-1]),
            "missing or misplaced ISR helper: " + name)
        print("HA_CUTOFF_LINK_HELPER=" + name + ":IRAM")

    # Record focused machine-code evidence for review of direct calls, literal
    # loads, the driver's indirect callback and critical-section internals.
    # A human still has to resolve targets/data and the interrupt entry path.
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], text=True).strip()
    print("HA_CUTOFF_ELF_SOURCE_REV=" + revision)
    print("HA_CUTOFF_ELF_SHA256=" + hashlib.sha256(elf_path.read_bytes()).hexdigest())
    callback = "_ZN9ha_cutoff5Guard7onAlarmEP9gptimer_tPK26gptimer_alarm_event_data_tPv"
    for name in (callback, "gptimer_default_isr", *helpers):
        disassembly = subprocess.check_output(
            [str(binaries[0]), "-d", "--disassemble=" + name, str(elf_path)], text=True)
        require("<" + name + ">:" in disassembly, "missing ISR disassembly: " + name)
        print("HA_CUTOFF_DISASSEMBLY_BEGIN=" + name)
        print(disassembly.rstrip())
        print("HA_CUTOFF_DISASSEMBLY_END=" + name)
    print("HA_CUTOFF_LINK_PROOF=SELECTED_HELPER_AND_ENTRY_DATA_PLACEMENT_ONLY")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-log", type=Path)
    parser.add_argument("--elf", type=Path)
    parser.add_argument("--packages-root", type=Path)
    args = parser.parse_args()
    source_contract()
    if args.build_log:
        require(args.elf is not None and args.packages_root is not None,
                "build evidence requires ELF and package root")
        build_contract(args.build_log, args.elf, args.packages_root)
