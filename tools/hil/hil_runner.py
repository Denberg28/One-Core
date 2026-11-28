#!/usr/bin/env python3
"""
One-Core Protocol, Simulator (Gate D), and Hardware-in-the-Loop (Gate E) Runner.

Speaks the exact NDJSON + CRC-16/CCITT-FALSE protocol over TCP (Wi-Fi SoftAP
or local native simulator) or USB-CDC Serial (with pyserial if installed).

Usage:
  # Run Gate D against native firmware simulator:
  python3 tools/hil/hil_runner.py --host 127.0.0.1 --port 4210 --mode sim

  # Run Gate E against physical ESP32-S3 over Wi-Fi SoftAP (restrained / unloaded first!):
  python3 tools/hil/hil_runner.py --host 192.168.4.1 --port 4210 --mode hil
"""

import argparse
import json
import socket
import sys
import time
from typing import Any, Dict, Optional, Tuple


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= (b << 8)
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def sign_frame(obj: Dict[str, Any]) -> bytes:
    payload = json.dumps(obj, separators=(",", ":")).encode("utf-8")
    crc = crc16_ccitt(payload)
    return payload + f"*{crc:04X}\n".encode("ascii")


def verify_and_parse(line: bytes) -> Tuple[bool, Optional[Dict[str, Any]], str]:
    text = line.decode("utf-8", errors="replace").strip()
    if len(text) < 7 or text[-5] != "*":
        return False, None, f"missing crc separator: {text}"
    payload = text[:-5].encode("utf-8")
    rx_crc = text[-4:].upper()
    calc_crc = f"{crc16_ccitt(payload):04X}"
    if rx_crc != calc_crc:
        return False, None, f"crc mismatch rx={rx_crc} calc={calc_crc}"
    try:
        return True, json.loads(payload.decode("utf-8")), ""
    except Exception as exc:
        return False, None, f"json decode error: {exc}"


class TcpLink:
    def __init__(self, host: str, port: int, timeout: float = 2.0):
        self.sock = socket.create_connection((host, port), timeout=timeout)
        self.sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        self.sock.settimeout(timeout)
        self.buf = b""

    def send_raw(self, raw: bytes) -> None:
        self.sock.sendall(raw)

    def read_line(self, timeout: float = 2.0) -> Optional[bytes]:
        self.sock.settimeout(timeout)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if b"\n" in self.buf:
                line, self.buf = self.buf.split(b"\n", 1)
                return line + b"\n"
            try:
                chunk = self.sock.recv(1024)
                if not chunk:
                    return None
                self.buf += chunk
            except socket.timeout:
                continue
        return None

    def request(self, obj: Dict[str, Any], expect_type: str = "ack", timeout: float = 2.0) -> Dict[str, Any]:
        self.send_raw(sign_frame(obj))
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            line = self.read_line(timeout=max(0.1, deadline - time.monotonic()))
            if line is None:
                break
            ok, msg, err = verify_and_parse(line)
            if not ok or msg is None:
                raise AssertionError(f"Invalid incoming frame: {err}")
            if msg.get("type") == expect_type:
                return msg
            if msg.get("type") == "nack" and expect_type == "ack":
                return msg
        raise TimeoutError(f"Timed out waiting for {expect_type} to {obj.get('type')}")

    def wait_telemetry(self, predicate, timeout: float = 3.0) -> Dict[str, Any]:
        deadline = time.monotonic() + timeout
        last_telem: Optional[Dict[str, Any]] = None
        while time.monotonic() < deadline:
            line = self.read_line(timeout=max(0.1, deadline - time.monotonic()))
            if line is None:
                continue
            ok, msg, _ = verify_and_parse(line)
            if ok and msg and msg.get("type") == "telem":
                last_telem = msg
                if predicate(msg):
                    return msg
        raise TimeoutError(f"Telemetry predicate not met within {timeout}s; last={last_telem}")

    def close(self) -> None:
        self.sock.close()


def run_suite(host: str, port: int, mode: str) -> int:
    assert crc16_ccitt(b"123456789") == 0x29B1, "CRC-16 vector self-check failed"
    results = []

    def record(name: str, passed: bool, detail: str) -> None:
        status = "PASS" if passed else "FAIL"
        results.append((name, status, detail))
        print(f"[{status}] {name}: {detail}")

    link = TcpLink(host, port)
    seq = 1

    def next_seq() -> int:
        nonlocal seq
        s = seq
        seq += 1
        return s

    try:
        # 1. Authority claim & boot-safe verification
        resp = link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "takeover"})
        ok = resp.get("type") == "ack" and resp.get("state") == "IDLE_SAFE"
        record("authority_takeover_idle_safe", ok, f"state={resp.get('state')} fw={resp.get('fw')}")

        # 2. Malformed CRC rejection
        link.send_raw(b'{"v":1,"seq":999,"src":"hil-a","type":"ping"}*0000\n')
        bad_resp = None
        for _ in range(15):
            line = link.read_line(0.5)
            if not line:
                continue
            valid, parsed, _ = verify_and_parse(line)
            if valid and parsed and parsed.get("type") == "nack":
                bad_resp = parsed
                break
        record("corrupt_crc_rejected", bad_resp is not None and bad_resp.get("code") == "BAD_CRC",
               f"nack={bad_resp}")

        # 3. Competing authority rejected
        comp = link.request({"v": 1, "seq": 1, "src": "rogue-b", "type": "hello"}, expect_type="nack")
        record("competing_source_rejected", comp.get("code") == "AUTHORITY_CONFLICT", f"resp={comp}")

        # 4. Arm + Direct servo & TT command + motion freshness watchdog (ping must NOT sustain motion)
        arm = link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "arm"})
        assert arm.get("type") == "ack" and arm.get("state") == "ARMED", f"arm failed: {arm}"

        cmd = link.request({
            "v": 1, "seq": next_seq(), "src": "hil-a", "type": "cmd",
            "pan": 112.0, "tilt": 84.0, "left": 0.35, "right": 0.35
        })
        assert cmd.get("type") == "ack" and cmd.get("state") == "ACTIVE_DIRECT", f"cmd failed: {cmd}"

        # Keep link alive with pings only for 700 ms (> CMD_TIMEOUT_MS=500ms)
        time.sleep(0.3)
        link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "ping"})
        time.sleep(0.35)
        link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "ping"})
        t_after_wd = link.wait_telemetry(lambda m: m.get("state") == "ARMED" and m.get("me") == 0, timeout=1.5)
        record("cmd_watchdog_ignores_ping", True,
               f"dropped to state={t_after_wd['state']} motors={t_after_wd['me']}")

        # 5. On-device intent learning + upload sequence + deterministic execution
        learn = link.request({
            "v": 1, "seq": next_seq(), "src": "hil-a", "type": "learn_sample",
            "cls": 0, "use_live": 1, "pan": 115.0, "tilt": 85.0, "tt": 0.0
        })
        assert learn.get("type") == "ack", f"learn failed: {learn}"
        up = link.request({
            "v": 1, "seq": next_seq(), "src": "hil-a", "type": "seq_upload",
            "steps": "1,105,88,2500;4,150,0,1000"
        })
        assert up.get("type") == "ack", f"seq_upload failed: {up}"
        st = link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "seq_start"})
        assert st.get("type") == "ack" and st.get("state") == "ACTIVE_SEQUENCE", f"seq_start failed: {st}"

        # Keep link alive while sequence runs to completion
        done_telem = None
        deadline = time.monotonic() + 4.0
        while time.monotonic() < deadline:
            link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "ping"})
            try:
                done_telem = link.wait_telemetry(lambda m: m.get("sd") == 1 and m.get("state") == "ARMED", timeout=0.4)
                break
            except TimeoutError:
                continue
        record("learn_and_sequence_execution", done_telem is not None,
               f"classes={done_telem.get('nc') if done_telem else '?'} seq_done={done_telem.get('sd') if done_telem else 0}")

        # 6. Universal E-STOP override from any source + explicit clear_fault -> IDLE_SAFE (NOT ARMED)
        es = link.request({"v": 1, "seq": 1, "src": "safety-observer", "type": "estop"})
        assert es.get("type") == "ack" and es.get("state") == "FAILSAFE", f"estop failed: {es}"
        t_fs = link.wait_telemetry(lambda m: m.get("state") == "FAILSAFE" and m.get("fault") == "ESTOP", timeout=1.5)
        cf = link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "clear_fault"})
        record("universal_estop_and_explicit_recovery",
               cf.get("type") == "ack" and cf.get("state") == "IDLE_SAFE" and t_fs.get("me") == 0,
               f"failsafe={t_fs['fault']} recovered_to={cf.get('state')}")

        # 7. Simulator-only battery critical cutoff fault injection (Gate D)
        if mode == "sim":
            link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "arm"})
            link.send_raw(b"SIM_BATT 5.9\n")
            deadline = time.monotonic() + 2.5
            batt_fs = None
            while time.monotonic() < deadline:
                link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "ping"})
                try:
                    batt_fs = link.wait_telemetry(
                        lambda m: m.get("state") == "FAILSAFE" and m.get("fault") == "LOW_BATTERY",
                        timeout=0.35,
                    )
                    break
                except TimeoutError:
                    continue
            link.send_raw(b"SIM_BATT 7.6\n")
            time.sleep(0.4)
            link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "clear_fault"})
            record("sim_low_battery_failsafe", batt_fs is not None,
                   f"batt_v={batt_fs.get('bv') if batt_fs else '?'} fault={batt_fs.get('fault') if batt_fs else '?'}")

        # 8. Link-loss downstream watchdog verification
        link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "arm"})
        t0 = time.monotonic()
        t_link_fs = link.wait_telemetry(
            lambda m: m.get("state") == "FAILSAFE" and m.get("fault") == "LINK_TIMEOUT",
            timeout=3.0,
        )
        latency_ms = int((time.monotonic() - t0) * 1000)
        record("downstream_link_loss_watchdog", t_link_fs.get("me") == 0 and t_link_fs.get("se") == 0,
               f"fault={t_link_fs['fault']} observed_latency_ms={latency_ms}")

        # Cleanly clear fault and leave brain in IDLE_SAFE
        link.request({"v": 1, "seq": next_seq(), "src": "hil-a", "type": "clear_fault"})

    finally:
        link.close()

    failed = [r for r in results if r[1] != "PASS"]
    print(f"\nSummary ({mode.upper()}): {len(results) - len(failed)}/{len(results)} passed")
    return 1 if failed else 0


def main() -> int:
    parser = argparse.ArgumentParser(description="One-Core Gate D (sim) / Gate E (HIL) runner")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=4210)
    parser.add_argument("--mode", choices=["sim", "hil"], default="sim")
    args = parser.parse_args()
    return run_suite(args.host, args.port, args.mode)


if __name__ == "__main__":
    sys.exit(main())
