#!/usr/bin/env python3
"""
One-Core Brain Capsule CLI (tools/capsule_tool.py)

Cross-platform (Linux & Windows) zero-dependency utility to inspect, diff,
merge, pull, and push portable Brain Capsules (.ocbrain.json) across
ESP32-S3, Android, Windows, and Linux hosts.

Examples:
  python3 tools/capsule_tool.py inspect dist/incubated/one_core_incubated_gen1.ocbrain.json
  python3 tools/capsule_tool.py diff gen1.ocbrain.json gen2.ocbrain.json
  python3 tools/capsule_tool.py merge field_esp32.ocbrain.json pc_trained.ocbrain.json -o merged.ocbrain.json
  python3 tools/capsule_tool.py push merged.ocbrain.json --host 192.168.4.1 --port 4210 --merge
  python3 tools/capsule_tool.py pull --host 192.168.4.1 --port 4210 -o pulled.ocbrain.json
"""

import argparse
import json
import socket
import sys
import time
from pathlib import Path
from typing import Any, Dict, List, Tuple

REPO_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT / "sdk" / "python"))


def crc16_ccitt(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= (b << 8)
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if (crc & 0x8000) else ((crc << 1) & 0xFFFF)
    return crc


def sign_json(obj: Dict[str, Any]) -> bytes:
    payload = json.dumps(obj, separators=(",", ":")).encode("utf-8")
    return payload + f"*{crc16_ccitt(payload):04X}\n".encode("ascii")


def load_capsule(path: Path) -> Tuple[str, Dict[str, Any]]:
    raw = path.read_text(encoding="utf-8").strip()
    if len(raw) < 12 or raw[-5] != "*":
        raise ValueError(f"{path}: missing CRC-16 separator")
    payload = raw[:-5]
    rx_crc = raw[-4:].upper()
    calc_crc = f"{crc16_ccitt(payload.encode('utf-8')):04X}"
    if rx_crc != calc_crc:
        raise ValueError(f"{path}: CRC mismatch (rx={rx_crc}, calc={calc_crc})")
    obj = json.loads(payload)
    if obj.get("cv") != 1:
        raise ValueError(f"{path}: unsupported capsule version {obj.get('cv')}")
    return raw + "\n", obj


def parse_classes(cls_str: str) -> Dict[int, Dict[str, Any]]:
    out: Dict[int, Dict[str, Any]] = {}
    if not cls_str:
        return out
    for entry in cls_str.split(";"):
        parts = entry.split(",")
        if len(parts) != 15:
            continue
        cid = int(parts[0])
        out[cid] = {
            "samples": int(parts[1]),
            "rewards": int(parts[2]),
            "corrections": int(parts[3]),
            "centroid": [float(x) for x in parts[4:8]],
            "variance": [float(x) for x in parts[8:12]],
            "action": {"pan": float(parts[12]), "tilt": float(parts[13]), "tt": float(parts[14])},
        }
    return out


def cmd_inspect(args: argparse.Namespace) -> int:
    raw, obj = load_capsule(Path(args.file))
    classes = parse_classes(obj.get("cls", ""))
    steps = [s for s in obj.get("steps", "").split(";") if s]
    acc = (obj.get("fbp", 0) / obj["fbt"] * 100.0) if obj.get("fbt", 0) > 0 else 0.0
    print(f"Capsule: {args.file} ({len(raw)} bytes, CRC-16 VALID)")
    print(f"  Generation : #{obj.get('gen')} (origin={obj.get('orig')}, cv={obj.get('cv')})")
    print(f"  Experience : {obj.get('exp')} | Feedback: {obj.get('fbp')}/{obj.get('fbt')} ({acc:.1f}%) | Locks: {obj.get('lk')}")
    print(f"  NLMS Trim  : pan={obj.get('pt'):+.2f} deg, tilt={obj.get('tt'):+.2f} deg, gain={obj.get('gs'):.2f}x (updates={obj.get('au')})")
    print(f"  Classes    : {len(classes)}/8")
    for cid, c in sorted(classes.items()):
        print(f"    - Class #{cid}: samples={c['samples']} (+{c['rewards']}/-{c['corrections']}) "
              f"mu={[round(v, 2) for v in c['centroid']]} action={c['action']}")
    print(f"  Sequence   : {len(steps)} steps")
    return 0


def cmd_diff(args: argparse.Namespace) -> int:
    _, a = load_capsule(Path(args.capsule_a))
    _, b = load_capsule(Path(args.capsule_b))
    cls_a = parse_classes(a.get("cls", ""))
    cls_b = parse_classes(b.get("cls", ""))
    print(f"Diff: {args.capsule_a} -> {args.capsule_b}")
    print(f"  Generation : #{a.get('gen')} ({a.get('orig')}) -> #{b.get('gen')} ({b.get('orig')})")
    print(f"  Experience : {a.get('exp')} -> {b.get('exp')} ({b.get('exp', 0) - a.get('exp', 0):+d})")
    print(f"  Classes    : {sorted(cls_a.keys())} -> {sorted(cls_b.keys())}")
    print(f"  NLMS Trim  : pan {a.get('pt'):+.2f}->{b.get('pt'):+.2f}, tilt {a.get('tt'):+.2f}->{b.get('tt'):+.2f}, gain {a.get('gs'):.2f}->{b.get('gs'):.2f}")
    return 0


def cmd_merge(args: argparse.Namespace) -> int:
    from one_core_sdk import OneCoreModule

    raw_a, _ = load_capsule(Path(args.capsule_a))
    raw_b, _ = load_capsule(Path(args.capsule_b))
    with OneCoreModule(now_ms=0, src_id="capsule-merge") as brain:
        if not brain.import_capsule(raw_a, 10):
            raise RuntimeError(f"Failed to import {args.capsule_a}")
        if not brain.merge_capsule(raw_b, 20):
            raise RuntimeError(f"Failed to merge {args.capsule_b}")
        merged = brain.export_capsule()
        g = brain.growth()
    out_path = Path(args.output)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(merged, encoding="utf-8")
    print(f"[PASS] Merged -> {out_path} (gen=#{g.generation}, classes={g.active_classes}, stage={g.stage}, {len(merged)} bytes)")
    return 0


def tcp_exchange(host: str, port: int, frames: List[bytes], expect_types: Tuple[str, ...]) -> Dict[str, Any]:
    sock = socket.create_connection((host, port), timeout=3.0)
    sock.settimeout(3.0)
    buf = bytearray()
    last_msg: Dict[str, Any] = {}
    try:
        for f in frames:
            sock.sendall(f)
            deadline = time.monotonic() + 3.0
            found = False
            while time.monotonic() < deadline:
                if b"\n" in buf:
                    idx = buf.index(b"\n")
                    line = bytes(buf[:idx + 1])
                    del buf[:idx + 1]
                    text = line.decode("utf-8", errors="replace").strip()
                    if len(text) >= 6 and text[-5] == "*":
                        msg = json.loads(text[:-5])
                        if msg.get("type") in expect_types or msg.get("type") == "nack":
                            last_msg = msg
                            found = True
                            break
                    continue
                chunk = sock.recv(2048)
                if not chunk:
                    break
                buf.extend(chunk)
            if not found:
                raise TimeoutError("No protocol response received")
    finally:
        sock.close()
    return last_msg


def cmd_push(args: argparse.Namespace) -> int:
    _, obj = load_capsule(Path(args.file))
    op = "merge_capsule" if args.merge else "import_capsule"
    obj["v"] = 1
    obj["seq"] = 2
    obj["src"] = "capsule-cli"
    obj["type"] = op
    f_takeover = sign_json({"v": 1, "seq": 1, "src": "capsule-cli", "type": "takeover"})
    f_transfer = sign_json(obj)
    resp = tcp_exchange(args.host, args.port, [f_takeover, f_transfer], ("ack",))
    print(f"[{op}] {args.host}:{args.port} -> {resp}")
    return 0 if resp.get("type") == "ack" else 1


def cmd_pull(args: argparse.Namespace) -> int:
    f_takeover = sign_json({"v": 1, "seq": 1, "src": "capsule-cli", "type": "takeover"})
    f_export = sign_json({"v": 1, "seq": 2, "src": "capsule-cli", "type": "export_capsule"})
    sock = socket.create_connection((args.host, args.port), timeout=3.0)
    sock.settimeout(3.0)
    buf = bytearray()
    try:
        sock.sendall(f_takeover)
        time.sleep(0.15)
        sock.sendall(f_export)
        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            if b"\n" in buf:
                idx = buf.index(b"\n")
                line = bytes(buf[:idx + 1])
                del buf[:idx + 1]
                text = line.decode("utf-8", errors="replace").strip()
                if len(text) >= 6 and text[-5] == "*":
                    msg = json.loads(text[:-5])
                    if msg.get("type") == "capsule":
                        out_path = Path(args.output)
                        out_path.parent.mkdir(parents=True, exist_ok=True)
                        out_path.write_text(text + "\n", encoding="utf-8")
                        print(f"[PASS] Pulled Gen #{msg.get('gen')} ({msg.get('orig')}) -> {out_path}")
                        return 0
                continue
            chunk = sock.recv(2048)
            if not chunk:
                break
            buf.extend(chunk)
    finally:
        sock.close()
    print("ERROR: Timed out waiting for capsule export", file=sys.stderr)
    return 1


def main() -> int:
    p = argparse.ArgumentParser(description="One-Core Cross-Platform Brain Capsule CLI")
    sub = p.add_subparsers(dest="cmd", required=True)

    pi = sub.add_parser("inspect", help="Verify CRC-16 and print Brain Capsule contents")
    pi.add_argument("file")
    pi.set_defaults(func=cmd_inspect)

    pd = sub.add_parser("diff", help="Compare two Brain Capsules across generations")
    pd.add_argument("capsule_a")
    pd.add_argument("capsule_b")
    pd.set_defaults(func=cmd_diff)

    pm = sub.add_parser("merge", help="Merge two Brain Capsules using native C ABI")
    pm.add_argument("capsule_a")
    pm.add_argument("capsule_b")
    pm.add_argument("-o", "--output", required=True)
    pm.set_defaults(func=cmd_merge)

    ppu = sub.add_parser("push", help="Push (or merge) a Brain Capsule to a live TCP node/ESP32-S3")
    ppu.add_argument("file")
    ppu.add_argument("--host", default="192.168.4.1")
    ppu.add_argument("--port", type=int, default=4210)
    ppu.add_argument("--merge", action="store_true")
    ppu.set_defaults(func=cmd_push)

    ppl = sub.add_parser("pull", help="Pull a live Brain Capsule from a TCP node/ESP32-S3")
    ppl.add_argument("--host", default="192.168.4.1")
    ppl.add_argument("--port", type=int, default=4210)
    ppl.add_argument("-o", "--output", required=True)
    ppl.set_defaults(func=cmd_pull)

    args = p.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
