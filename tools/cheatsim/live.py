"""Drive bots and labelled cheat presets against a local AegisGuard server."""

import json
import math
import socket
import select
import ssl
import struct
import threading
import time
from collections import deque
from dataclasses import dataclass, field
from pathlib import Path
from random import Random

from tools.cheatsim.fixtures import HEADER, INPUT, VERSION, address, hello

SNAPSHOT = struct.Struct(">QQB")
PLAYER = struct.Struct(">QiiHIB")
CONSTANTS = json.loads(
    (Path(__file__).resolve().parents[2] / "tests/fixtures/sim_constants.json").read_text(encoding="utf-8")
)
MAX_SPEED = float(CONSTANTS["max_speed"])
WORLD = float(CONSTANTS["world_width"])
SEND_HZ = 60
YAW_STEPS = 65536 / (2 * math.pi)
# The server's default SimulationConfig::weapon_range. Shots beyond it cannot hit.
WEAPON_RANGE = 20.0
SNAPSHOT_KIND = 4
EVENT_KIND = 5

# Strength per preset. T1 fixes the obvious values: speed factor 2, a jump of
# ten times the 5/60 unit one-tick displacement, a 90 degree or larger snap
# and five times the 60 per second movement rate.
STRENGTH: dict[str, dict[str, float]] = {
    "speed": {"subtle": 1.2, "moderate": 1.5, "obvious": 2.0},
    "teleport": {"subtle": 0.3, "moderate": 0.5, "obvious": 10 * MAX_SPEED / SEND_HZ},
    "aim_snap": {"subtle": 30.0, "moderate": 60.0, "obvious": 120.0},
    "flood": {"subtle": 1.5, "moderate": 3.0, "obvious": 5.0},
    "out_of_bounds": {"subtle": 0.5, "moderate": 2.0, "obvious": 5.0},
    "aimbot": {"subtle": 0.03, "moderate": 0.01, "obvious": 0.0},
    "triggerbot": {"subtle": 6.0, "moderate": 3.0, "obvious": 0.0},
    "clock_jump": {"subtle": 500.0, "moderate": 5000.0, "obvious": 60000.0},
    "replay": {"subtle": 60.0, "moderate": 20.0, "obvious": 5.0},
}
CHEATS = tuple(STRENGTH)
PRESETS = ("subtle", "moderate", "obvious")


@dataclass(frozen=True)
class Plan:
    run_id: str
    seed: int
    player_id: int
    token_file: Path
    cheat: str = "off"
    preset: str = "off"
    latency_ms: int = 0
    jitter_ms: int = 0
    loss_percent: float = 0.0
    duration_s: float = 6.0
    cheat_start_s: float = 1.0
    # Deathmatch bots walk toward the nearest player and only fire when aligned.
    hunt: bool = False

    def __post_init__(self) -> None:
        if self.cheat != "off" and (self.cheat not in STRENGTH or self.preset not in PRESETS):
            raise ValueError("unknown cheat or preset")
        if not 0 <= self.latency_ms <= 500 or not 0 <= self.jitter_ms <= 100:
            raise ValueError("latency must be 0 to 500 ms and jitter 0 to 100 ms")
        if not 0 <= self.loss_percent <= 100 or not 0 < self.duration_s <= 300:
            raise ValueError("invalid loss or duration")


@dataclass
class Result:
    plan: Plan
    start_ms: int = 0
    first_injection_ms: int | None = None
    inputs_sent: int = 0
    inputs_dropped: int = 0
    connections: int = 0
    closed_by_server: int = 0
    snapshots: int = 0
    events: list[int] = field(default_factory=list)
    injections: list[dict[str, object]] = field(default_factory=list)

    def label(self) -> dict[str, object]:
        plan = self.plan
        return {
            "source": "live_loopback", "run_id": plan.run_id, "seed": plan.seed,
            "instance_id": plan.player_id, "player_id": plan.player_id,
            "cheat": plan.cheat, "preset": plan.preset,
            "parameters": {"strength": STRENGTH[plan.cheat][plan.preset]} if plan.cheat != "off" else {},
            "latency_ms": plan.latency_ms, "jitter_ms": plan.jitter_ms, "loss_percent": plan.loss_percent,
            "start_ms": self.start_ms, "first_injection_ms": self.first_injection_ms,
            "inputs_sent": self.inputs_sent, "inputs_dropped": self.inputs_dropped,
            "connections": self.connections, "closed_by_server": self.closed_by_server,
            "snapshots": self.snapshots, "injection_count": len(self.injections),
        }


def wall_ms() -> int:
    return time.time_ns() // 1_000_000


class View:
    """Latest authoritative state, filled by the reader thread."""

    def __init__(self) -> None:
        self.lock = threading.Lock()
        self.tick = 0
        self.tick_at = 0.0
        self.players: dict[int, tuple[float, float]] = {}
        self.snapshots = 0
        self.events: list[int] = []

    def drain(self, stream: ssl.SSLSocket, buffer: bytearray) -> bool:
        """Read whatever is ready without blocking. False means the server closed."""
        # One thread owns each TLS stream. OpenSSL objects are not safe for a
        # concurrent reader and writer.
        while stream.pending() or select.select([stream], [], [], 0)[0]:
            try:
                chunk = stream.recv(4096)
            except ssl.SSLWantReadError:
                break
            except (OSError, ssl.SSLError):
                return False
            if not chunk:
                return False
            buffer.extend(chunk)
        while len(buffer) >= HEADER.size:
            magic, version, kind, size, _ = HEADER.unpack_from(buffer)
            if magic != b"AG" or version != VERSION or size > 512:
                return False
            if len(buffer) < HEADER.size + size:
                break
            payload = bytes(buffer[HEADER.size:HEADER.size + size])
            del buffer[:HEADER.size + size]
            self.apply(kind, payload)
        return True

    def apply(self, kind: int, payload: bytes) -> None:
        if kind == EVENT_KIND and payload:
            with self.lock:
                self.events.append(payload[0])
        if kind != SNAPSHOT_KIND or len(payload) < SNAPSHOT.size:
            return
        tick, _, count = SNAPSHOT.unpack_from(payload)
        if count > 16 or len(payload) != SNAPSHOT.size + count * PLAYER.size:
            return
        players = {
            pid: (x / 1000.0, y / 1000.0)
            for pid, x, y, *_ in PLAYER.iter_unpack(payload[SNAPSHOT.size:])
        }
        with self.lock:
            self.tick, self.tick_at = tick, time.monotonic()
            self.players.update(players)
            self.snapshots += 1

    def estimated_tick(self) -> int:
        with self.lock:
            # Bots aim at positions from the latest snapshot, so a shot names that
            # snapshot's tick. The server rewinds to it, as lag compensation intends.
            return self.tick


def frame(kind: int, sequence: int, payload: bytes) -> bytes:
    return HEADER.pack(b"AG", VERSION, kind, len(payload), sequence) + payload


def input_payload(move: tuple[int, int], yaw: float, claimed: tuple[float, float],
                  tick: int, fire: bool, client_ms: int) -> bytes:
    return INPUT.pack(
        max(-1000, min(1000, move[0])), max(-1000, min(1000, move[1])),
        int(round(yaw * YAW_STEPS)) % 65536,
        int(round(claimed[0] * 1000)), int(round(claimed[1] * 1000)),
        tick, 1 if fire else 0, client_ms & 0xFFFFFFFFFFFFFFFF,
    )


def angle_to(origin: tuple[float, float], target: tuple[float, float]) -> float:
    return math.atan2(target[1] - origin[1], target[0] - origin[0])


def wrap(angle: float) -> float:
    return math.remainder(angle, 2 * math.pi)


class Bot:
    """Humanized waypoint bot. A cheat preset alters what it sends."""

    def __init__(self, plan: Plan, view: View, result: Result) -> None:
        self.plan, self.view, self.result = plan, view, result
        # An aim cheat is only useful in a fight, so its user closes on opponents.
        self.hunt = plan.hunt or plan.cheat in ("aimbot", "triggerbot")
        self.rng = Random(f"{plan.seed}:{plan.player_id}:{plan.cheat}:{plan.preset}")
        self.link = Random(f"{plan.seed}:{plan.player_id}:link")
        self.waypoint = self.pick_waypoint()
        self.yaw = 0.0
        self.turn_rate = self.rng.uniform(5.0, 9.0)
        self.target: int | None = None
        self.reaction_s = self.rng.uniform(0.2, 0.35)
        self.last_fire = 0.0
        self.sequence = 0
        self.offset = (0.0, 0.0)
        self.clock_offset = 0
        self.aligned_ticks = 0
        self.aligned_at = 0.0

    def pick_waypoint(self) -> tuple[float, float]:
        return self.rng.uniform(0.2 * WORLD, 0.8 * WORLD), self.rng.uniform(0.2 * WORLD, 0.8 * WORLD)

    def next_sequence(self) -> int:
        self.sequence += 1
        return self.sequence

    def inject(self, kind: str, **values: object) -> None:
        now = wall_ms()
        if self.result.first_injection_ms is None:
            self.result.first_injection_ms = now
        if len(self.result.injections) < 400:
            self.result.injections.append({
                "monotonic_ns": time.monotonic_ns(), "wall_ms": now, "run_id": self.plan.run_id,
                "instance_id": self.plan.player_id, "cheat": kind, "parameters": values,
            })

    def step(self, elapsed: float, dt: float) -> list[bytes]:
        with self.view.lock:
            players = dict(self.view.players)
        me = players.get(self.plan.player_id)
        if me is None:
            return []
        others = {pid: pos for pid, pos in players.items() if pid != self.plan.player_id}
        nearest = min(others, key=lambda pid: math.dist(me, others[pid]), default=None)
        if self.hunt and nearest is not None:
            self.waypoint = others[nearest]
        elif math.dist(me, self.waypoint) < 2.0:
            self.waypoint = self.pick_waypoint()
        heading = angle_to(me, self.waypoint)
        close = self.hunt and nearest is not None and math.dist(me, others[nearest]) < 6.0
        move = (0, 0) if close else (int(1000 * math.cos(heading)), int(1000 * math.sin(heading)))

        if nearest is not None and math.dist(me, others[nearest]) < 25.0:
            if nearest != self.target:
                self.target = nearest
            desired = angle_to(me, others[nearest])
        else:
            self.target = None
            desired = heading
        cheating = self.plan.cheat != "off" and elapsed >= self.plan.cheat_start_s
        strength = STRENGTH[self.plan.cheat][self.plan.preset] if self.plan.cheat != "off" else 0.0

        if cheating and self.plan.cheat == "aimbot" and self.target is not None:
            self.yaw = desired + self.rng.gauss(0.0, strength)
            self.inject("aimbot", noise_radians=strength)
        elif self.view.tick_at and elapsed >= self.reaction_s:
            turn = wrap(desired - self.yaw)
            limit = self.turn_rate * dt
            self.yaw += max(-limit, min(limit, turn)) + self.rng.gauss(0.0, 0.004)
        if cheating and self.plan.cheat == "aim_snap" and self.rng.random() < 0.1:
            self.yaw += math.radians(strength) * self.rng.choice((-1, 1))
            self.inject("aim_snap", degrees=strength)

        fire = False
        if self.target is not None and math.dist(me, others[self.target]) <= WEAPON_RANGE:
            error = abs(wrap(angle_to(me, others[self.target]) - self.yaw))
            aligned = error < (0.03 if self.hunt else 0.08)
            if aligned and not self.aligned_ticks:
                # A person reacts to the crosshair reaching the target, not to first
                # seeing it. Each reaction takes a fresh 180 to 350 ms.
                self.aligned_at = elapsed
                self.reaction_s = self.rng.uniform(0.18, 0.35)
            self.aligned_ticks = self.aligned_ticks + 1 if aligned else 0
            if cheating and self.plan.cheat == "triggerbot":
                fire = aligned and self.aligned_ticks > strength and elapsed - self.last_fire > 0.12
                if fire:
                    self.inject("triggerbot", delay_ticks=strength)
            elif cheating and self.plan.cheat == "aimbot":
                fire = elapsed - self.last_fire > 0.12
            else:
                fire = (aligned and elapsed - self.aligned_at > self.reaction_s
                        and elapsed - self.last_fire > self.rng.uniform(0.35, 0.7))
        if fire:
            self.last_fire = elapsed

        claimed = me
        if cheating and self.plan.cheat == "speed":
            extra = (strength - 1.0) * MAX_SPEED * dt
            self.offset = (self.offset[0] + extra * math.cos(heading), self.offset[1] + extra * math.sin(heading))
            self.inject("speed", factor=strength)
        elif cheating and self.plan.cheat == "teleport" and self.rng.random() < 1 / 30:
            jump = self.rng.uniform(0, 2 * math.pi)
            self.offset = (self.offset[0] + strength * math.cos(jump), self.offset[1] + strength * math.sin(jump))
            self.inject("teleport", distance=strength)
        elif cheating and self.plan.cheat == "out_of_bounds":
            self.offset = (-me[0] - strength, 0.0)
            self.inject("out_of_bounds", outside_units=strength)
        claimed = (me[0] + self.offset[0], me[1] + self.offset[1])

        client_ms = int(elapsed * 1000) + self.clock_offset
        if cheating and self.plan.cheat == "clock_jump" and self.rng.random() < 1 / 60:
            self.clock_offset += int(strength) * self.rng.choice((-1, 1))
            client_ms = max(0, int(elapsed * 1000) + self.clock_offset)
            self.inject("clock_jump", jump_ms=strength)

        payload = input_payload(move, self.yaw, claimed, self.view.estimated_tick(), fire, max(0, client_ms))
        frames = [frame(3, self.next_sequence(), payload)]
        if cheating and self.plan.cheat == "replay" and self.sequence % int(strength) == 0:
            frames.append(frame(3, self.sequence - 1, payload))
            self.inject("replay", every_inputs=strength)
        if cheating and self.plan.cheat == "flood":
            # Extra frames per tick so the total rate is strength times 60 per second.
            extra = self.rng.random() + strength - 1.0
            frames.extend(frame(3, self.next_sequence(), payload) for _ in range(int(extra)))
            self.inject("flood", rate_multiple=strength)
        return frames


def connect(port: int, ca: Path, token: bytes) -> ssl.SSLSocket:
    context = ssl.create_default_context(cafile=str(ca))
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    raw = socket.create_connection(("127.0.0.1", port), timeout=3)
    stream = context.wrap_socket(raw, server_hostname="localhost")
    stream.sendall(token + hello())
    return stream


def run_session(plan: Plan, host: str, port: int, ca: Path) -> Result:
    if not address(host).is_loopback:
        raise ValueError("live sessions require a literal loopback address")
    token = bytes.fromhex(plan.token_file.read_text(encoding="ascii").strip())
    if len(token) != 32:
        raise ValueError("expected a 32 byte demo token")
    result = Result(plan, start_ms=wall_ms())
    view = View()
    bot = Bot(plan, view, result)
    started = time.monotonic()
    dt = 1.0 / SEND_HZ
    pending: deque[tuple[float, bytes]] = deque()
    last_due = 0.0
    while time.monotonic() - started < plan.duration_s:
        try:
            stream = connect(port, ca, token)
        except OSError:
            time.sleep(0.1)
            continue
        result.connections += 1
        # Like the Godot client, wait for a fresh snapshot instead of claiming
        # positions seen before the reconnect.
        view.players.clear()
        buffer = bytearray()
        open_ = True
        next_send = time.monotonic()
        try:
            while time.monotonic() - started < plan.duration_s:
                open_ = view.drain(stream, buffer)
                if not open_:
                    break
                now = time.monotonic()
                # Like Godot's default of 8 physics steps per frame, a stalled bot
                # drops the rest of the stall instead of bursting every missed input.
                next_send = max(next_send, now - 8 * dt)
                if now >= next_send:
                    for data in bot.step(now - started, dt):
                        if bot.link.random() * 100 < plan.loss_percent:
                            result.inputs_dropped += 1
                            continue
                        delay = max(0, plan.latency_ms + bot.link.randint(-plan.jitter_ms, plan.jitter_ms))
                        # TCP keeps order, so a later frame never overtakes an earlier one.
                        last_due = max(last_due, now + delay / 1000.0)
                        pending.append((last_due, data))
                    next_send += dt
                while pending and pending[0][0] <= now:
                    stream.sendall(pending.popleft()[1])
                    result.inputs_sent += 1
                wake = min(next_send, pending[0][0]) if pending else next_send
                select.select([stream], [], [], max(0.0, wake - time.monotonic()))
        except (OSError, ssl.SSLError):
            open_ = False
        finally:
            pending.clear()
            try:
                stream.close()
            except OSError:
                pass
        if not open_:
            result.closed_by_server += 1
        time.sleep(0.05)
    result.snapshots, result.events = view.snapshots, list(view.events)
    return result
