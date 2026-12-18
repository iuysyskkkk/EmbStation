#!/usr/bin/env python3
r"""
EmbPlot Python 3 Feeder SDK (zero third-party dependencies).
Push analog waveforms, multi-rate streams, logic bitfields, state machines, and event markers
into EmbStation Wave Scope over Local UDP (127.0.0.1:19520) or Windows Named Pipe (\\.\pipe\EmbStation.Scope).

Quick demo (start EmbStation -> Wave Scope -> Source: Local Feeder -> Start, then run):
    python sdk/embplot_py/embplot.py --demo --udp 19520
    python sdk/embplot_py/embplot.py --demo --pipe EmbStation.Scope
"""

import argparse
import json
import math
import socket
import struct
import time
from typing import Dict, Iterable, List, Optional, Sequence

MAGIC0 = 0xAA
MAGIC1 = 0x55

MSG_SYNC = 0x00
MSG_DATA_UNIFORM = 0x01
MSG_DATA_MIXED = 0x02
MSG_SCHEMA = 0x03
MSG_MARKER = 0x04

FLAG_HAS_CRC = 0x01
FLAG_HAS_TS = 0x02
FLAG_TS_64B = 0x04
FLAG_PER_SAMPLE_TS = 0x08

DTYPE_F32 = 0x06


def crc16_modbus(data: bytes) -> int:
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc


class EmbPlotFeeder:
    """Zero-dependency client to stream EmbPlot V4 frames into EmbStation Wave Scope."""

    def __init__(self, udp_host: str = "127.0.0.1", udp_port: Optional[int] = 19520,
                 pipe_name: Optional[str] = None, with_crc: bool = False):
        self._seq = 0
        self._with_crc = with_crc
        self._udp_sock = None
        self._udp_addr = None
        self._pipe = None

        if pipe_name:
            path = pipe_name if pipe_name.startswith(r"\\.\pipe\\") else rf"\\.\pipe\{pipe_name}"
            self._pipe = open(path, "wb", buffering=0)
        elif udp_port is not None:
            self._udp_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
            self._udp_addr = (udp_host, udp_port)

    def close(self) -> None:
        if self._pipe is not None:
            self._pipe.close()
            self._pipe = None
        if self._udp_sock is not None:
            self._udp_sock.close()
            self._udp_sock = None

    def _send_raw(self, frame: bytes) -> None:
        if self._pipe is not None:
            self._pipe.write(frame)
        elif self._udp_sock is not None:
            self._udp_sock.sendto(frame, self._udp_addr)

    def _wrap(self, msg_type: int, flags: int, payload: bytes) -> bytes:
        if self._with_crc:
            flags |= FLAG_HAS_CRC
        header = struct.pack("<BBBBHH", MAGIC0, MAGIC1, msg_type, flags, self._seq & 0xFFFF, len(payload))
        self._seq = (self._seq + 1) & 0xFFFF
        frame = header + payload
        if flags & FLAG_HAS_CRC:
            frame += struct.pack("<H", crc16_modbus(frame))
        return frame

    def send_schema(self, stream_id: int, schema_dict: Dict) -> None:
        raw_json = json.dumps(schema_dict, separators=(",", ":")).encode("utf-8")
        payload = struct.pack("<BBH", stream_id, 0, len(raw_json)) + raw_json
        self._send_raw(self._wrap(MSG_SCHEMA, 0, payload))

    def send_uniform_f32(self, stream_id: int, samples: Sequence[Sequence[float]],
                         t0_us: Optional[int] = None, dt_us: int = 0) -> None:
        if not samples:
            return
        sample_count = len(samples)
        ch_count = len(samples[0])
        flags = 0
        parts = [struct.pack("<BBBB", stream_id, DTYPE_F32, ch_count, sample_count)]
        if t0_us is not None:
            flags |= FLAG_HAS_TS
            parts.append(struct.pack("<I", t0_us & 0xFFFFFFFF))
            if sample_count > 1:
                parts.append(struct.pack("<I", dt_us & 0xFFFFFFFF))
        flat = [float(v) for row in samples for v in row]
        parts.append(struct.pack(f"<{len(flat)}f", *flat))
        self._send_raw(self._wrap(MSG_DATA_UNIFORM, flags, b"".join(parts)))

    def send_mixed_event(self, stream_id: int, events: Sequence[tuple]) -> None:
        """events: sequence of (ts_us: int, record_bytes: bytes)."""
        if not events:
            return
        record_size = len(events[0][1])
        parts = [struct.pack("<BBH", stream_id, len(events), record_size)]
        for ts_us, rec in events:
            parts.append(struct.pack("<I", ts_us & 0xFFFFFFFF))
            parts.append(rec[:record_size].ljust(record_size, b"\x00"))
        self._send_raw(self._wrap(MSG_DATA_MIXED, FLAG_HAS_TS | FLAG_PER_SAMPLE_TS, b"".join(parts)))

    def send_marker(self, label: str, level: int = 0, ts_us: Optional[int] = None) -> None:
        raw = label.encode("utf-8")
        flags = 0
        parts = []
        if ts_us is not None:
            flags |= FLAG_HAS_TS
            parts.append(struct.pack("<I", ts_us & 0xFFFFFFFF))
        parts.append(struct.pack("<BH", level & 0xFF, len(raw)))
        parts.append(raw)
        self._send_raw(self._wrap(MSG_MARKER, flags, b"".join(parts)))


def run_demo(udp_port: Optional[int], pipe_name: Optional[str]) -> None:
    feeder = EmbPlotFeeder(udp_port=udp_port, pipe_name=pipe_name, with_crc=False)
    print(f"Streaming EmbPlot demo to {'pipe:' + pipe_name if pipe_name else f'udp://127.0.0.1:{udp_port}'} (Ctrl+C to stop)...")

    feeder.send_schema(0, {
        "name": "PyAnalog_500Hz",
        "mode": "periodic",
        "fs": 500,
        "ch": [
            {"n": "Sin_A", "kind": "analog", "t": "f32", "u": "V", "g": "Analog Demo", "c": "#0071E3"},
            {"n": "Cos_B", "kind": "analog", "t": "f32", "u": "V", "g": "Analog Demo", "c": "#30D158"},
        ],
    })
    feeder.send_schema(1, {
        "name": "PyLogic_Event",
        "mode": "event",
        "ch": [
            {"n": "CLK",   "kind": "logic", "t": "u8", "byte": 0, "bit": 0, "g": "Logic Demo", "c": "#0071E3"},
            {"n": "DATA",  "kind": "logic", "t": "u8", "byte": 0, "bit": 1, "g": "Logic Demo", "c": "#FF9F0A"},
            {"n": "FAULT", "kind": "logic", "t": "u8", "byte": 0, "bit": 2, "g": "Logic Demo", "c": "#FF453A"},
            {"n": "MODE",  "kind": "state", "t": "u8", "byte": 1, "g": "Logic Demo",
             "map": {"0": "INIT", "1": "ACTIVE", "2": "BOOST", "3": "PROTECT"}},
        ],
    })

    t0 = time.perf_counter()
    sample_idx = 0
    dt_us = 2000  # 500 Hz
    last_dio = -1
    last_mode = -1
    last_marker_sec = -1

    try:
        while True:
            batch = []
            events = []
            batch_t0 = sample_idx * dt_us
            for _ in range(10):  # 10 samples per 20ms tick
                t_us = sample_idx * dt_us
                t_s = t_us * 1e-6
                va = 3.3 * math.sin(2.0 * math.pi * 1.5 * t_s)
                vb = 2.0 * math.cos(2.0 * math.pi * 3.0 * t_s)
                batch.append((va, vb))

                clk = 1 if (sample_idx // 25) % 2 == 0 else 0
                data = 1 if va > 0.0 else 0
                fault = 1 if (int(t_s) % 6 == 4 and (t_s - int(t_s)) < 0.3) else 0
                dio = clk | (data << 1) | (fault << 2)
                mode = 3 if fault else (2 if abs(va) > 2.5 else 1)
                if dio != last_dio or mode != last_mode:
                    last_dio, last_mode = dio, mode
                    events.append((t_us, struct.pack("<BB", dio, mode)))

                sec_int = int(t_s)
                if sec_int > last_marker_sec and sec_int % 3 == 0:
                    last_marker_sec = sec_int
                    feeder.send_marker(f"Checkpoint {sec_int}s", level=2 if fault else 0, ts_us=t_us)

                sample_idx += 1

            feeder.send_uniform_f32(0, batch, t0_us=batch_t0, dt_us=dt_us)
            if events:
                feeder.send_mixed_event(1, events)

            elapsed = time.perf_counter() - t0
            target = sample_idx * dt_us * 1e-6
            if target > elapsed:
                time.sleep(target - elapsed)
    except KeyboardInterrupt:
        pass
    finally:
        feeder.close()


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="EmbPlot V4 External Feeder SDK")
    ap.add_argument("--demo", action="store_true", help="Stream live analog + logic + marker demo")
    ap.add_argument("--udp", type=int, default=19520, help="Local UDP port (default 19520)")
    ap.add_argument("--pipe", type=str, default="", help="Windows Named Pipe name (e.g. EmbStation.Scope)")
    args = ap.parse_args()
    if args.demo:
        run_demo(None if args.pipe else args.udp, args.pipe or None)
    else:
        ap.print_help()
