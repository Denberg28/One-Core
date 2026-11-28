#!/usr/bin/env python3
"""
One-Core Initial Incubation & Cross-System Transfer Harness (tools/incubate.py)

Proves measurable initial incubation of the portable One-Core module:
  1. Seeds a fresh native C11 ABI module (libone_core.so on Linux / one_core.dll on Windows).
  2. Teaches 4 multi-sensor intent patterns with realistic sensor noise (Welford mean + variance).
  3. Evaluates classification accuracy on held-out noisy probes and applies reinforcement feedback.
  4. Runs closed-loop servo tracking against a mechanically biased plant (+4.5 deg pan, -3.0 deg tilt)
     to verify bounded NLMS adaptation achieves target lock without violating safety limits.
  5. Verifies promotion SEED -> SPROUTING -> ADAPTING -> INCUBATED.
  6. Exports an architecture-independent Brain Capsule (.ocbrain.json), transfers it over
     Protocol v1 TCP into a fresh desktop/ESP32-compatible `one_core_node`, confirms lossless
     intent recognition + trim + sequence retention + safe IDLE_SAFE boot, evolves to gen 2,
     and verifies corrupt-capsule rejection.
"""

import argparse
import json
import os
import platform
import random
import socket
import subprocess
import sys
import time
from pathlib import Path
from typing import Dict, List, Optional, Tuple

REPO_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT / "sdk" / "python"))

from one_core_sdk import OneCoreModule  # noqa: E402


# Deterministic sensor prototypes: (dist_cm, ir_left, ir_right, aux, action_pan, action_tilt, action_tt)
INTENT_SPECS = [
    (28.0, 0.88, 0.12, 0.50, 125.0, 85.0, 0.25),   # Class 0: Target Left Close
    (32.0, 0.12, 0.88, 0.50, 55.0, 85.0, 0.25),    # Class 1: Target Right Close
    (18.0, 0.85, 0.85, 0.50, 90.0, 75.0, 0.00),    # Class 2: Center Hold
    (150.0, 0.10, 0.10, 0.50, 90.0, 100.0, 0.35),  # Class 3: Open Path Scan
]


def find_node_binary() -> Path:
    sys_name = platform.system().lower()
    if sys_name == "windows":
        candidates = [
            REPO_ROOT / "build" / "core" / "Release" / "one_core_node.exe",
            REPO_ROOT / "build" / "core" / "Debug" / "one_core_node.exe",
            REPO_ROOT / "build" / "core" / "one_core_node.exe",
        ]
    else:
        candidates = [REPO_ROOT / "build" / "core" / "one_core_node"]
    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError(f"one_core_node binary not found in {[str(c) for c in candidates]}")


def tcp_request(sock: socket.socket, buf: bytearray, frame: bytes, expect_types: Tuple[str, ...]) -> Dict:
    sock.sendall(frame)
    deadline = time.monotonic() + 3.0
    while time.monotonic() < deadline:
        if b"\n" in buf:
            idx = buf.index(b"\n")
            line = bytes(buf[:idx + 1])
            del buf[:idx + 1]
            text = line.decode("utf-8").strip()
            if len(text) >= 6 and text[-5] == "*":
                obj = json.loads(text[:-5])
                if obj.get("type") in expect_types:
                    return obj
            continue
        chunk = sock.recv(2048)
        if not chunk:
            break
        buf.extend(chunk)
    raise TimeoutError(f"Timed out waiting for {expect_types}")


def run_incubation(output_dir: Path, port: int) -> int:
    rng = random.Random(20261128)
    output_dir.mkdir(parents=True, exist_ok=True)
    stages_seen: List[str] = []

    with OneCoreModule(now_ms=0, src_id="incubator") as brain:
        print(f"=== One-Core Initial Incubation (v{brain.version}, host={brain.host_platform}) ===")
        g0 = brain.growth()
        stages_seen.append(g0.stage)
        assert g0.stage == "SEED", f"Expected SEED, got {g0.stage}"

        now_ms = 10
        assert brain.command("hello", now_ms)["type"] == "ack"

        # Phase 1: Teach 4 intents with realistic sensor noise (aux channel heavily noisy to prove Welford weighting)
        for rep in range(10):
            for cls_id, (dist, il, ir, _aux, pan, tilt, tt) in enumerate(INTENT_SPECS):
                now_ms += 20
                d_norm = max(0.0, min(1.0, (dist + rng.gauss(0.0, 2.5)) / 200.0))
                f_il = max(0.0, min(1.0, il + rng.gauss(0.0, 0.03)))
                f_ir = max(0.0, min(1.0, ir + rng.gauss(0.0, 0.03)))
                f_aux = rng.uniform(0.05, 0.95)  # Uninformative noisy channel
                resp = brain.command(
                    "learn_sample",
                    now_ms,
                    cls=cls_id,
                    use_live=0,
                    f0=round(d_norm, 4),
                    f1=round(f_il, 4),
                    f2=round(f_ir, 4),
                    f3=round(f_aux, 4),
                    pan=pan,
                    tilt=tilt,
                    tt=tt,
                )
                assert resp["type"] == "ack", f"learn_sample failed: {resp}"
            st = brain.growth().stage
            if st not in stages_seen:
                stages_seen.append(st)

        # Phase 2: Held-out noisy classification accuracy & reinforcement feedback
        correct = 0
        total_eval = 24
        for i in range(total_eval):
            cls_id = i % len(INTENT_SPECS)
            dist, il, ir, _aux, _, _, _ = INTENT_SPECS[cls_id]
            # Present 12 filtered ticks (240 ms) so median-5 + EMA settles on the new sensor state
            for _ in range(12):
                now_ms += 20
                brain.tick(
                    now_ms,
                    distance_cm=dist + rng.gauss(0.0, 2.0),
                    ir_left=max(0.0, min(1.0, il + rng.gauss(0.0, 0.03))),
                    ir_right=max(0.0, min(1.0, ir + rng.gauss(0.0, 0.03))),
                    aux=rng.uniform(0.05, 0.95),
                    battery_v=7.55,
                )
            pred = brain.growth()
            hit = pred.predicted_class == cls_id
            if hit:
                correct += 1
            now_ms += 20
            brain.command("learn_feedback", now_ms, cls=cls_id, ok=1 if hit else 0)

        eval_accuracy = correct / total_eval
        print(f"[PASS] Phase 1-2 Welford Intent Learning: accuracy={eval_accuracy*100:.1f}% ({correct}/{total_eval})")
        assert eval_accuracy >= 0.90, f"Intent accuracy too low: {eval_accuracy}"

        # Phase 3: Closed-loop tracking against mechanically biased plant (+4.5 deg pan, -3.0 deg tilt)
        now_ms += 20
        assert brain.command(
            "seq_upload",
            now_ms,
            steps="6,0,0.55,3000;1,125,85,2500;4,120,0,1000",
        )["type"] == "ack"
        now_ms += 20
        assert brain.command("arm", now_ms)["type"] == "ack"
        now_ms += 20
        assert brain.command("mode", now_ms, mode="track")["type"] == "ack"

        target_pan, target_tilt = 112.0, 82.0
        mech_bias_pan, mech_bias_tilt = -4.5, 3.0  # Physical linkage offset the brain must compensate
        pan_cmd, tilt_cmd = 90.0, 90.0
        final_pan_err = 999.0

        for step in range(120):
            now_ms += 20
            actual_pan = pan_cmd + mech_bias_pan
            actual_tilt = tilt_cmd + mech_bias_tilt
            err_x = max(-1.0, min(1.0, (target_pan - actual_pan) / 60.0))
            err_y = max(-1.0, min(1.0, (target_tilt - actual_tilt) / 60.0))
            brain.command("target", now_ms, x=round(err_x, 4), y=round(err_y, 4), dist=45.0, conf=0.94, approach=0)
            pan_cmd, tilt_cmd, _, _, _, _ = brain.tick(now_ms, distance_cm=45.0, battery_v=7.55)
            final_pan_err = abs(target_pan - (pan_cmd + mech_bias_pan))

        g_final = brain.growth()
        if g_final.stage not in stages_seen:
            stages_seen.append(g_final.stage)

        print(
            f"[PASS] Phase 3 Tracking & Adaptation: locks={g_final.tracking_locks}, "
            f"final_pan_err={final_pan_err:.2f} deg, trim=({g_final.pan_trim_deg:+.2f}, {g_final.tilt_trim_deg:+.2f}) deg, "
            f"gain={g_final.gain_scale:.2f}x, stage={g_final.stage}"
        )
        assert g_final.tracking_locks >= 1, "Tracker did not achieve lock"
        assert final_pan_err <= 2.5, f"Tracking steady-state error too high: {final_pan_err}"
        assert g_final.safety_bounds_ok, "Safety bounds violated during adaptation"
        assert g_final.stage == "INCUBATED", f"Expected INCUBATED, got {g_final.stage}"

        # Export portable Gen-1 Brain Capsule
        capsule_gen1 = brain.export_capsule()
        gen1_path = output_dir / "one_core_incubated_gen1.ocbrain.json"
        gen1_path.write_text(capsule_gen1, encoding="utf-8")
        print(f"[PASS] Exported Gen-1 Brain Capsule -> {gen1_path} ({len(capsule_gen1)} bytes)")

        # Phase 4: Cross-System Transfer over TCP Protocol v1 into fresh `one_core_node`
        node_bin = find_node_binary()
        gen2_store = output_dir / "one_core_node_persisted.ocbrain.json"
        if gen2_store.exists():
            gen2_store.unlink()

        proc = subprocess.Popen(
            [str(node_bin), "--port", str(port), "--capsule-out", str(gen2_store)],
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
        )
        try:
            time.sleep(0.5)
            sock = socket.create_connection(("127.0.0.1", port), timeout=3.0)
            sock.settimeout(3.0)
            rx_buf = bytearray()
            seq = 1

            def send_tcp(payload_dict: Dict, expect: Tuple[str, ...] = ("ack",)) -> Dict:
                nonlocal seq
                payload_dict["v"] = 1
                payload_dict["seq"] = seq
                payload_dict["src"] = "transfer-host"
                seq += 1
                frame = brain.sign_command(payload_dict)
                return tcp_request(sock, rx_buf, frame, expect)

            assert send_tcp({"type": "takeover"})["state"] == "IDLE_SAFE"

            # Convert exported capsule into an atomic Protocol v1 `import_capsule` command
            cap_obj = json.loads(capsule_gen1.strip()[:-5])
            cap_obj["type"] = "import_capsule"
            imp = send_tcp(cap_obj)
            assert imp["type"] == "ack" and imp["state"] == "IDLE_SAFE", f"import_capsule failed: {imp}"
            assert "gen=2" in imp.get("detail", ""), f"Expected generation increment to gen=2, got {imp}"

            # Feed Intent 1 sensor signature over simulator plant hook & wait for filter to settle
            sock.sendall(b"SIM_SENSOR 32.0 0.12 0.88 0.85\n")
            deadline_t = time.monotonic() + 2.0
            telem = {}
            while time.monotonic() < deadline_t:
                telem = send_tcp({"type": "status"}, expect=("telem",))
                if telem.get("ir", 0.0) >= 0.85 and telem.get("d", 999.0) <= 34.0:
                    break
                time.sleep(0.05)
            assert telem["stg"] == "INCUBATED", f"Expected INCUBATED after transfer, got {telem}"
            assert telem["gen"] == 2, f"Expected gen=2, got {telem}"
            assert telem["ic"] == 1 and telem["if"] >= 0.55, f"Transferred intent classification failed: {telem}"
            assert telem["nc"] == 4, f"Expected 4 classes after transfer, got {telem['nc']}"
            assert telem["st"] == 3, f"Expected 3 sequence steps after transfer, got {telem['st']}"
            assert telem["state"] == "IDLE_SAFE" and telem["me"] == 0, "Safety invariant: transfer must stay IDLE_SAFE"

            # Pull evolved Gen-2 capsule back via wire `export_capsule`
            exported_gen2 = send_tcp({"type": "export_capsule"}, expect=("capsule",))
            assert exported_gen2["gen"] == 2 and exported_gen2["cv"] == 1
            gen2_path = output_dir / "one_core_transferred_gen2.ocbrain.json"
            gen2_path.write_bytes(brain.sign_command(exported_gen2))

            # Verify corrupt capsule is safely rejected without breaking transferred node
            bad_cap = dict(cap_obj)
            bad_cap["cv"] = 99
            bad_resp = send_tcp(bad_cap, expect=("nack",))
            assert bad_resp["type"] == "nack", f"Corrupt capsule should NACK: {bad_resp}"

            sock.close()
            print(
                f"[PASS] Phase 4 Cross-System Transfer: {brain.host_platform} -> TCP one_core_node "
                f"(gen 1->2, classes=4, seq_steps=3, stage=INCUBATED, intent_probe=#1 conf={telem['if']:.2f})"
            )
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=3)
            except subprocess.TimeoutExpired:
                proc.kill()

        report = {
            "version": brain.version,
            "host_platform": brain.host_platform,
            "stages_progression": stages_seen,
            "final_stage": g_final.stage,
            "intent_eval_accuracy": round(eval_accuracy, 4),
            "tracking_locks": g_final.tracking_locks,
            "final_pan_error_deg": round(final_pan_err, 3),
            "pan_trim_deg": round(g_final.pan_trim_deg, 3),
            "tilt_trim_deg": round(g_final.tilt_trim_deg, 3),
            "gain_scale": round(g_final.gain_scale, 3),
            "safety_bounds_ok": g_final.safety_bounds_ok,
            "transfer_verified": True,
            "capsules": [str(gen1_path.name), str(gen2_path.name)],
        }
        report_path = output_dir / "incubation_report.json"
        report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(f"=== INITIAL INCUBATION SUCCESSFUL (progression: {' -> '.join(stages_seen)}) ===")
        return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="One-Core Initial Incubation & Transfer Harness")
    parser.add_argument("--out", default=str(REPO_ROOT / "dist" / "incubated"))
    parser.add_argument("--port", type=int, default=4215)
    args = parser.parse_args()
    return run_incubation(Path(args.out), args.port)


if __name__ == "__main__":
    sys.exit(main())
