#!/usr/bin/env python3
"""One authenticated application-only OTA for an exact, inhibited candidate.

No build, device discovery commands, retry, fallback, or release authority.
The separately reviewed #75 smoke procedure and owner authorization apply.
"""
from __future__ import annotations

import argparse
import contextlib
import hashlib
import logging
import os
from pathlib import Path
import re
import socket
import tempfile
from types import ModuleType, SimpleNamespace
from unittest.mock import Mock, call

from ota_upload_existing import git_output, read_ota_password, validate_hex

TARGET = "balkons-esp32.local"
ESPOTA_SHA256 = "6abb47d3c55d83d9d25bc52d012ab3325b177c4ad2c1ba3e4cfc46b0e438c3f0"
BUILD_ENV = "esp32_ha_bounded_candidate"
ALLOWED_DIFF = {
    "README.md",
    "docs/HA_CUTOFF_BENCH_PREFLIGHT.md",
    "docs/LOCAL_WATERING_CONTROLLER.md",
    "scripts/ota_upload_candidate_once.py",
    "scripts/check_arduino_runtime_contract.py",
}


def require(ok, label):
    if not ok:
        raise SystemExit(label)


def load_once(path: Path):
    # Keep upstream transport and SHA256 authentication; change only the
    # precisely reviewed retry/fallback/ambiguous-success behavior in memory.
    data = path.read_bytes()
    require(hashlib.sha256(data).hexdigest() == ESPOTA_SHA256, "ESPOTA_PIN_MISMATCH")
    source = data.decode("utf-8")

    def replace(old, new):
        nonlocal source
        require(source.count(old) == 1, "ESPOTA_PATCH_MARKER_MISMATCH")
        source = source.replace(old, new)

    replace("while inv_tries < 10:", "while inv_tries < 1:")
    replace("if inv_tries == 10:", "if not data:")
    replace("    return True, data, None",
            '    if not re.fullmatch(r"AUTH [0-9a-fA-F]{64}\\s*", data):\n'
            '        return False, None, "Expected SHA256 challenge"\n'
            "    return True, data, None")
    first = source.index("                    # Scenario 3: If SHA256 fails")
    last = source.index("\n                if not auth_success:", first)
    source = source[:first] + source[last:]
    replace("        connection, client_address = sock.accept()",
            "        connection, client_address = sock.accept()\n"
            "        if client_address[0] != remote_addr:\n"
            "            connection.close()\n"
            "            return 1")
    replace('                    last_response_contained_ok = "OK" in response_text',
            '                    last_response_contained_ok = re.fullmatch(r"(?:[0-9]{1,4})?OK", response_text) is not None\n'
            '                    if last_response_contained_ok and offset != content_size:\n'
            '                        return 1\n'
            '                    if not last_response_contained_ok and not re.fullmatch(r"[0-9]{1,4}", response_text):\n'
            '                        return 1')
    replace("while count < 10:", "while count < 1:")
    replace('if "OK" in data:', 'if data == "OK":')
    replace("return 0  # Consider it successful if we got any response and upload completed",
            "return 1  # Ambiguous response is not success.")
    module = ModuleType("pinned_espota_once")
    module.__dict__["re"] = re
    exec(compile(source, str(path), "exec"), module.__dict__)
    module.PROGRESS = False
    module.TIMEOUT = 10
    return module


def transfer(module, image, target_ip, local_ip, password):
    # The upstream function logs raw peer responses. Expose only the receipt.
    previous = logging.root.manager.disable
    try:
        logging.disable(logging.CRITICAL)
        with open(os.devnull, "w") as sink, contextlib.redirect_stderr(sink), contextlib.redirect_stdout(sink):
            return module.serve(target_ip, local_ip, 3232, 3233, password, False,
                                str(image), module.FLASH)
    finally:
        logging.disable(previous)


def self_test(upstream: Path):
    """Use the exact pinned implementation with mocked sockets, never a device."""
    target = "192.0.2.1"
    host = "192.0.2.2"
    challenge = b"AUTH " + b"a" * 64
    with tempfile.TemporaryDirectory() as tmp:
        image = Path(tmp) / "synthetic.img"
        image.write_bytes(b"synthetic")
        for label, invitation, auth, peer, replies, expected, auth_count, upload_count in (
            ("ok", challenge, b"OK", target, [b"9", b"OK"], 0, 1, 1),
            ("combined", challenge, b"OK", target, [b"9OK"], 0, 1, 1),
            ("timeout", socket.timeout(), b"OK", target, [], 1, 0, 0),
            ("unauthenticated", b"OK", b"OK", target, [], 1, 0, 0),
            ("old_auth", b"AUTH " + b"a" * 32, b"OK", target, [], 1, 0, 0),
            ("auth_failure", challenge, b"FAIL", target, [], 1, 1, 0),
            ("wrong_peer", challenge, b"OK", host, [], 1, 1, 0),
            ("ambiguous", challenge, b"OK", target, [b"9", b"NOTOK"], 1, 1, 1),
            ("lost_result", challenge, b"OK", target, [b"9", socket.timeout()], 1, 1, 1),
            ("empty_ack", challenge, b"OK", target, [b""], 1, 1, 1),
        ):
            module = load_once(upstream)
            listener, invite, authenticator, connection = (Mock() for _ in range(4))
            invite.recv.side_effect = [invitation]
            authenticator.recv.side_effect = [auth]
            connection.recv.side_effect = replies
            listener.accept.return_value = (connection, (peer, 12345))
            factory = Mock(side_effect=[listener, invite, authenticator])
            module.socket = SimpleNamespace(AF_INET=socket.AF_INET,
                                            SOCK_STREAM=socket.SOCK_STREAM,
                                            SOCK_DGRAM=socket.SOCK_DGRAM,
                                            timeout=socket.timeout, socket=factory)
            result = transfer(module, image, target, host, "synthetic-password")
            require(result == expected, "TEST_RESULT_" + label)
            require(invite.sendto.call_count == 1, "TEST_INVITATION_" + label)
            require(authenticator.sendto.call_count == auth_count, "TEST_AUTH_" + label)
            require(connection.sendall.call_count == upload_count, "TEST_UPLOAD_" + label)
            require(factory.call_count == 2 + auth_count, "TEST_SOCKET_COUNT_" + label)
            if upload_count:
                require(connection.sendall.call_args == call(image.read_bytes()),
                        "TEST_EXACT_IMAGE_" + label)
    print("CANDIDATE_SINGLE_ATTEMPT_OFFLINE_TEST=PASS")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-root", type=Path, required=True)
    parser.add_argument("--expected-source-sha", required=True)
    parser.add_argument("--expected-helper-sha", required=True)
    parser.add_argument("--expected-firmware-sha256", required=True)
    parser.add_argument("--slot-bytes", type=int, required=True)
    args = parser.parse_args()
    source = validate_hex(args.expected_source_sha, 40, "source SHA")
    helper = validate_hex(args.expected_helper_sha, 40, "helper SHA")
    digest = validate_hex(args.expected_firmware_sha256, 64, "firmware SHA256")
    runner = Path(__file__).resolve().parents[1]
    build = args.build_root.resolve()
    repo = build / "source"
    artifact = repo / ".pio/build" / BUILD_ENV / "firmware.bin"
    upstream = build / "core/packages/framework-arduinoespressif32/tools/espota.py"
    require(git_output(runner, "rev-parse", "HEAD") == helper, "HELPER_HEAD_MISMATCH")
    require(not git_output(runner, "status", "--porcelain"), "HELPER_DIRTY")
    require(git_output(repo, "rev-parse", "HEAD") == source, "BUILD_HEAD_MISMATCH")
    require(not git_output(repo, "status", "--porcelain"), "BUILD_DIRTY")
    require(set(git_output(runner, "diff", "--name-only", source, helper).splitlines())
            <= ALLOWED_DIFF, "BUILD_SOURCE_DRIFT")
    require("constexpr bool kLocalReleaseApproved = false;" in
            (repo / "src/main.cpp").read_text(), "INHIBIT_MISSING")
    require(artifact.is_file() and not artifact.is_symlink(), "ARTIFACT_MISSING")
    require(0 < artifact.stat().st_size <= args.slot_bytes, "OTA_SLOT_TOO_SMALL")
    require(hashlib.sha256(artifact.read_bytes()).hexdigest() == digest, "ARTIFACT_HASH_MISMATCH")
    module = load_once(upstream)
    password = read_ota_password(repo / "include/secrets.h")
    target_ip = socket.gethostbyname(TARGET)
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as route:
        route.connect((target_ip, 3232))
        local_ip = route.getsockname()[0]
    print("OTA_SOURCE_SHA=" + source, flush=True)
    print("OTA_ARTIFACT_SHA256=" + digest, flush=True)
    print("OTA_ATTEMPT_ONCE_START", flush=True)
    result = transfer(module, artifact, target_ip, local_ip, password)
    print("OTA_TRANSPORT_RC=" + str(result), flush=True)
    # A transport ACK is not installed firmware verification.
    return result


if __name__ == "__main__":
    raise SystemExit(main())
