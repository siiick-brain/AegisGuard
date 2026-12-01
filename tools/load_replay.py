"""Replay one fixed input schedule while idle and under CPU load, then find where runs diverge."""

import argparse
import json
import math
import os
import select
import socket
import ssl
import subprocess
import sys
import time
from pathlib import Path
from typing import Any

from tools.cheatsim.fixtures import HEADER, INPUT, hello
from tools.cheatsim.live import PLAYER, SNAPSHOT
from tools.evaluate_sim import FIRST_PLAYER, ROOT, Lab, metrics

RATE = 60
INPUTS = 600
YAW_STEPS = 65536 / (2 * math.pi)


def schedule() -> list[tuple[int, int, int]]:
    """Move, turn and pause on fixed sequence numbers so every run sends the same intent."""
    legs = [(1000, 0), (0, 1000), (-1000, 0), (0, -1000), (0, 0)]
    steps = []
    yaw = 0.0
    for index in range(INPUTS):
        x, y = legs[(index // 90) % len(legs)]
        target = math.atan2(y, x) if (x or y) else yaw
        # Turn at most 0.1 rad per input (6 rad/s), well inside the aim snap bound.
        turn = math.remainder(target - yaw, 2 * math.pi)
        yaw += max(-0.1, min(0.1, turn))
        steps.append((x, y, int(round(yaw * YAW_STEPS)) % 65536))
    return steps


def run_once(binary: Path, label: str) -> dict[str, Any]:
    with Lab(binary, 1, label) as lab:
        token = bytes.fromhex(lab.token_file(0).read_text(encoding="ascii").strip())
        context = ssl.create_default_context(cafile=str(lab.certs["ca.pem"]))
        sent: list[float] = []
        snapshots: list[tuple[float, int, int, float, float]] = []
        claim = (0.0, 0.0)
        closed_at: int | None = None
        with socket.create_connection(("127.0.0.1", lab.port), timeout=3) as raw:
            with context.wrap_socket(raw, server_hostname="localhost") as stream:
                stream.sendall(token + hello())
                buffer = bytearray()
                # Like a real client, claim nothing until the first snapshot names our position.
                stream.settimeout(3)
                while claim == (0.0, 0.0):
                    buffer.extend(stream.recv(65536))
                    while len(buffer) >= HEADER.size:
                        _, _, kind, size, _ = HEADER.unpack_from(buffer)
                        if len(buffer) < HEADER.size + size:
                            break
                        payload = bytes(buffer[HEADER.size:HEADER.size + size])
                        del buffer[:HEADER.size + size]
                        if kind == 4:
                            for pid, px, py, *_ in PLAYER.iter_unpack(payload[SNAPSHOT.size:]):
                                if pid == FIRST_PLAYER:
                                    claim = (px / 1000, py / 1000)
                start = time.perf_counter()
                for index, (x, y, yaw) in enumerate(schedule(), start=1):
                    due = start + (index - 1) / RATE
                    while True:
                        wait = due - time.perf_counter()
                        if stream.pending() or select.select([stream], [], [], max(0.0, wait))[0]:
                            try:
                                chunk = stream.recv(65536)
                            except (OSError, ssl.SSLError):
                                chunk = b""
                            if not chunk:
                                closed_at = index
                                break
                            buffer.extend(chunk)
                            while len(buffer) >= HEADER.size:
                                _, _, kind, size, _ = HEADER.unpack_from(buffer)
                                if len(buffer) < HEADER.size + size:
                                    break
                                payload = bytes(buffer[HEADER.size:HEADER.size + size])
                                del buffer[:HEADER.size + size]
                                if kind == 4:
                                    tick, ack, count = SNAPSHOT.unpack_from(payload)
                                    for pid, px, py, *_ in PLAYER.iter_unpack(payload[SNAPSHOT.size:]):
                                        if pid == FIRST_PLAYER:
                                            claim = (px / 1000, py / 1000)
                                            snapshots.append((time.perf_counter() - start, tick, ack, *claim))
                        if time.perf_counter() >= due:
                            break
                    if closed_at:
                        break
                    frame = INPUT.pack(x, y, yaw, int(claim[0] * 1000), int(claim[1] * 1000), 0, 0, index * 16)
                    try:
                        stream.sendall(HEADER.pack(b"AG", 4, 3, len(frame), index) + frame)
                    except (OSError, ssl.SSLError):
                        closed_at = index
                        break
                    sent.append((time.perf_counter() - start) - (index - 1) / RATE)
                time.sleep(0.3)
        sample = metrics(lab.admin_port, lab.certs)
        detections = lab.detections()
    return {"label": label, "closed_at_input": closed_at,
            "server_ticks": sample["aegisguard_ticks"], "tick_overruns": sample["aegisguard_tick_overruns"],
            "lateness_ms": [s * 1000 for s in sent], "snapshots": snapshots,
            "detections": [(d["tick"], d["rule"], d["level"]) for d in detections]}


def analyse(run: dict[str, Any], reference: dict[str, Any]) -> dict[str, Any]:
    late = run["lateness_ms"]
    first_late = next((i + 1 for i, value in enumerate(late) if value > 1000 / RATE), None)

    def applied(snapshots: list) -> dict[int, tuple[int, float, float]]:
        # The first snapshot whose ack reaches a sequence shows when it was applied and where it left the player.
        result: dict[int, tuple[int, float, float]] = {}
        for _, tick, ack, x, y in snapshots:
            if ack and ack not in result:
                result[ack] = (tick, x, y)
        return result

    mine, theirs = applied(run["snapshots"]), applied(reference["snapshots"])
    base_mine = min(t for t, _, _ in mine.values()) if mine else 0
    base_theirs = min(t for t, _, _ in theirs.values()) if theirs else 0
    first_tick_shift = first_position = None
    for ack in sorted(set(mine) & set(theirs)):
        tm, xm, ym = mine[ack]
        tt, xt, yt = theirs[ack]
        if first_tick_shift is None and abs((tm - base_mine) - (tt - base_theirs)) > 1:
            first_tick_shift = ack
        if first_position is None and math.dist((xm, ym), (xt, yt)) > 0.01:
            first_position = ack
    ordered = sorted(late)
    return {
        "label": run["label"],
        "server_closed_at_input": run["closed_at_input"],
        "inputs_sent": len(late),
        "server_ticks": run["server_ticks"],
        "tick_overruns": run["tick_overruns"],
        "send_lateness_p50_ms": round(ordered[len(ordered) // 2], 2),
        "send_lateness_p99_ms": round(ordered[int(len(ordered) * 0.99)], 2),
        "send_lateness_max_ms": round(ordered[-1], 2),
        "first_input_sent_a_frame_late": first_late,
        "first_ack_applied_on_a_shifted_tick": first_tick_shift,
        "first_ack_with_a_different_position": first_position,
        "first_detection": run["detections"][0] if run["detections"] else None,
        "detections": len(run["detections"]),
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--repeats", type=int, default=3)
    parser.add_argument("--burners", type=int, default=os.cpu_count() or 4)
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/load-replay")
    options = parser.parse_args()
    binary = options.build_dir / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")
    options.output.mkdir(parents=True, exist_ok=True)
    runs = []
    for repeat in range(options.repeats):
        for loaded in (False, True):
            burners = [subprocess.Popen([sys.executable, "-c", "while True: pass"])
                       for _ in range(options.burners if loaded else 0)]
            try:
                time.sleep(1.0 if loaded else 0.0)
                runs.append(run_once(binary, f"{'load' if loaded else 'idle'}-{repeat}"))
            finally:
                for burner in burners:
                    burner.kill()
                    burner.wait()
    reference = runs[0]
    rows = [analyse(run, reference) for run in runs]
    (options.output / "runs.json").write_text(json.dumps(runs), encoding="utf-8")
    (options.output / "summary.json").write_text(json.dumps(rows, indent=2), encoding="utf-8")
    for row in rows:
        print(json.dumps(row))


if __name__ == "__main__":
    main()
