#!/usr/bin/env python3
"""
One-Core Cross-Platform Python SDK (sdk/python/one_core_sdk.py)

Loads the compiled native C11 ABI shared library (libone_core.so on Linux,
one_core.dll on Windows) via standard-library ctypes — zero external packages.
Enables local incubation, data-driven training, desktop control, and portable
Brain Capsule transfer across ESP32-S3, Android, Windows, and Linux.
"""

import ctypes
import json
import os
import platform
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Dict, Optional, Tuple


class OneCoreSensorInput(ctypes.Structure):
    _fields_ = [
        ("distance_cm", ctypes.c_float),
        ("ir_left", ctypes.c_float),
        ("ir_right", ctypes.c_float),
        ("aux", ctypes.c_float),
        ("battery_v", ctypes.c_float),
        ("distance_valid", ctypes.c_uint8),
    ]


class OneCoreActuatorState(ctypes.Structure):
    _fields_ = [
        ("pan_deg", ctypes.c_float),
        ("tilt_deg", ctypes.c_float),
        ("servos_enabled", ctypes.c_uint8),
        ("tt_left", ctypes.c_float),
        ("tt_right", ctypes.c_float),
        ("motors_enabled", ctypes.c_uint8),
    ]


class OneCoreGrowthView(ctypes.Structure):
    _fields_ = [
        ("generation", ctypes.c_uint16),
        ("stage", ctypes.c_uint8),
        ("active_classes", ctypes.c_uint8),
        ("experience_samples", ctypes.c_uint32),
        ("feedback_total", ctypes.c_uint32),
        ("feedback_positive", ctypes.c_uint32),
        ("intent_accuracy", ctypes.c_float),
        ("tracking_locks", ctypes.c_uint32),
        ("pan_trim_deg", ctypes.c_float),
        ("tilt_trim_deg", ctypes.c_float),
        ("gain_scale", ctypes.c_float),
        ("predicted_class", ctypes.c_int8),
        ("predicted_conf", ctypes.c_float),
        ("safety_bounds_ok", ctypes.c_uint8),
    ]


STAGE_NAMES = {0: "SEED", 1: "SPROUTING", 2: "ADAPTING", 3: "INCUBATED"}


def find_native_library(explicit_path: Optional[str] = None) -> Path:
    if explicit_path:
        p = Path(explicit_path)
        if p.exists():
            return p
        raise FileNotFoundError(f"One-Core library not found at {explicit_path}")

    repo_root = Path(__file__).resolve().parents[2]
    sys_name = platform.system().lower()
    if sys_name == "windows":
        candidates = [
            repo_root / "build" / "core" / "Release" / "one_core.dll",
            repo_root / "build" / "core" / "Debug" / "one_core.dll",
            repo_root / "build" / "core" / "one_core.dll",
        ]
    elif sys_name == "darwin":
        candidates = [repo_root / "build" / "core" / "libone_core.dylib"]
    else:
        candidates = [repo_root / "build" / "core" / "libone_core.so"]

    for c in candidates:
        if c.exists():
            return c
    raise FileNotFoundError(
        f"Could not locate compiled One-Core shared library. Searched: {[str(c) for c in candidates]}"
    )


@dataclass
class GrowthReport:
    generation: int
    stage: str
    active_classes: int
    experience_samples: int
    feedback_total: int
    feedback_positive: int
    intent_accuracy: float
    tracking_locks: int
    pan_trim_deg: float
    tilt_trim_deg: float
    gain_scale: float
    predicted_class: int
    predicted_conf: float
    safety_bounds_ok: bool


class OneCoreModule:
    """In-process handle to the native compiled One-Core C11 ABI brain."""

    def __init__(self, now_ms: int = 0, lib_path: Optional[str] = None, src_id: str = "sdk-py"):
        lib_file = find_native_library(lib_path)
        if platform.system().lower() == "windows" and hasattr(os, "add_dll_directory"):
            os.add_dll_directory(str(lib_file.parent))
        self._lib = ctypes.CDLL(str(lib_file))
        self._bind_signatures()

        self._handle = self._lib.onecore_create(ctypes.c_uint32(now_ms))
        if not self._handle:
            raise RuntimeError("onecore_create returned null")
        self._src = src_id
        self._seq = 0

    def _bind_signatures(self) -> None:
        self._lib.onecore_version.restype = ctypes.c_char_p
        self._lib.onecore_platform.restype = ctypes.c_char_p
        self._lib.onecore_crc16.argtypes = [ctypes.c_char_p, ctypes.c_size_t]
        self._lib.onecore_crc16.restype = ctypes.c_uint16

        self._lib.onecore_create.argtypes = [ctypes.c_uint32]
        self._lib.onecore_create.restype = ctypes.c_void_p
        self._lib.onecore_destroy.argtypes = [ctypes.c_void_p]

        self._lib.onecore_handle_frame.argtypes = [
            ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t,
            ctypes.c_uint32, ctypes.c_char_p, ctypes.c_size_t,
        ]
        self._lib.onecore_handle_frame.restype = ctypes.c_size_t

        self._lib.onecore_tick.argtypes = [
            ctypes.c_void_p, ctypes.c_uint32,
            ctypes.POINTER(OneCoreSensorInput), ctypes.POINTER(OneCoreActuatorState),
        ]
        self._lib.onecore_get_growth.argtypes = [
            ctypes.c_void_p, ctypes.POINTER(OneCoreGrowthView),
        ]
        self._lib.onecore_get_growth.restype = ctypes.c_int

        self._lib.onecore_export_capsule.argtypes = [
            ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t,
        ]
        self._lib.onecore_export_capsule.restype = ctypes.c_size_t

        self._lib.onecore_import_capsule.argtypes = [
            ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint32,
        ]
        self._lib.onecore_import_capsule.restype = ctypes.c_int

        self._lib.onecore_merge_capsule.argtypes = [
            ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.c_uint32,
        ]
        self._lib.onecore_merge_capsule.restype = ctypes.c_int

    def close(self) -> None:
        if getattr(self, "_handle", None):
            self._lib.onecore_destroy(self._handle)
            self._handle = None

    def __enter__(self) -> "OneCoreModule":
        return self

    def __exit__(self, *args: Any) -> None:
        self.close()

    @property
    def version(self) -> str:
        return self._lib.onecore_version().decode("utf-8")

    @property
    def host_platform(self) -> str:
        return self._lib.onecore_platform().decode("utf-8")

    def crc16(self, payload: bytes) -> int:
        return int(self._lib.onecore_crc16(payload, len(payload)))

    def sign_command(self, obj: Dict[str, Any]) -> bytes:
        payload = json.dumps(obj, separators=(",", ":")).encode("utf-8")
        crc = self.crc16(payload)
        return payload + f"*{crc:04X}\n".encode("ascii")

    def command(self, cmd_type: str, now_ms: int, **kwargs: Any) -> Dict[str, Any]:
        self._seq += 1
        obj: Dict[str, Any] = {"v": 1, "seq": self._seq, "src": self._src, "type": cmd_type}
        obj.update(kwargs)
        frame = self.sign_command(obj)
        resp_buf = ctypes.create_string_buffer(2200)
        rlen = self._lib.onecore_handle_frame(
            self._handle, frame, len(frame), ctypes.c_uint32(now_ms), resp_buf, len(resp_buf)
        )
        raw = resp_buf.raw[:rlen].decode("utf-8").strip()
        if len(raw) >= 6 and raw[-5] == "*":
            return json.loads(raw[:-5])
        raise ValueError(f"Invalid response frame: {raw}")

    def tick(
        self,
        now_ms: int,
        distance_cm: float = 80.0,
        ir_left: float = 0.2,
        ir_right: float = 0.2,
        aux: float = 0.1,
        battery_v: float = 7.6,
        distance_valid: bool = True,
    ) -> Tuple[float, float, bool, float, float, bool]:
        s = OneCoreSensorInput(
            distance_cm=distance_cm,
            ir_left=ir_left,
            ir_right=ir_right,
            aux=aux,
            battery_v=battery_v,
            distance_valid=1 if distance_valid else 0,
        )
        out = OneCoreActuatorState()
        self._lib.onecore_tick(self._handle, ctypes.c_uint32(now_ms), ctypes.byref(s), ctypes.byref(out))
        return (
            float(out.pan_deg),
            float(out.tilt_deg),
            bool(out.servos_enabled),
            float(out.tt_left),
            float(out.tt_right),
            bool(out.motors_enabled),
        )

    def growth(self) -> GrowthReport:
        gv = OneCoreGrowthView()
        if self._lib.onecore_get_growth(self._handle, ctypes.byref(gv)) != 1:
            raise RuntimeError("onecore_get_growth failed")
        return GrowthReport(
            generation=int(gv.generation),
            stage=STAGE_NAMES.get(int(gv.stage), "UNKNOWN"),
            active_classes=int(gv.active_classes),
            experience_samples=int(gv.experience_samples),
            feedback_total=int(gv.feedback_total),
            feedback_positive=int(gv.feedback_positive),
            intent_accuracy=float(gv.intent_accuracy),
            tracking_locks=int(gv.tracking_locks),
            pan_trim_deg=float(gv.pan_trim_deg),
            tilt_trim_deg=float(gv.tilt_trim_deg),
            gain_scale=float(gv.gain_scale),
            predicted_class=int(gv.predicted_class),
            predicted_conf=float(gv.predicted_conf),
            safety_bounds_ok=bool(gv.safety_bounds_ok),
        )

    def export_capsule(self) -> str:
        buf = ctypes.create_string_buffer(2200)
        n = self._lib.onecore_export_capsule(self._handle, buf, len(buf))
        if n == 0:
            raise RuntimeError("onecore_export_capsule failed")
        return buf.raw[:n].decode("utf-8")

    def import_capsule(self, capsule_text: str, now_ms: int) -> bool:
        data = capsule_text.encode("utf-8")
        return self._lib.onecore_import_capsule(self._handle, data, len(data), ctypes.c_uint32(now_ms)) == 1

    def merge_capsule(self, capsule_text: str, now_ms: int) -> bool:
        data = capsule_text.encode("utf-8")
        return self._lib.onecore_merge_capsule(self._handle, data, len(data), ctypes.c_uint32(now_ms)) == 1
