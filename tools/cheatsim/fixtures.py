import argparse
import ipaddress
import json
from dataclasses import dataclass
from random import Random
from struct import Struct, error as StructError
from typing import TypedDict

HEADER = Struct(">2sBBHQ")
INPUT = Struct(">hhHiiQBQ")
VERSION = 4
PRIVATE_V4 = tuple(
    ipaddress.IPv4Network(network)
    for network in ("127.0.0.0/8", "10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")
)
PRESETS = {"subtle": 1, "moderate": 2, "obvious": 3}
SCENARIOS = (
    "speed", "teleport", "out_of_bounds", "aim_snap", "early_fire",
    "reorder", "duplicate", "clock_jump", "inflated_delta", "burst",
)


class Label(TypedDict):
    source: str
    run_id: str
    instance_id: int
    scenario: str
    tick: int
    parameters: dict[str, int]


def address(value: str) -> ipaddress.IPv4Address | ipaddress.IPv6Address:
    result = ipaddress.ip_address(value)
    if isinstance(result, ipaddress.IPv4Address):
        if any(result in network for network in PRIVATE_V4):
            return result
    elif result == ipaddress.IPv6Address("::1"):
        return result
    raise ValueError("expected a literal loopback or RFC1918 address")


def hello() -> bytes:
    return HEADER.pack(b"AG", VERSION, 0, 2, 0) + VERSION.to_bytes(2, "big")


@dataclass(frozen=True)
class Input:
    sequence: int
    x: int = 0
    y: int = 0
    yaw: int = 0
    claimed_x: int = 0
    claimed_y: int = 0
    tick: int = 0
    buttons: int = 0
    client_time_ms: int = 0

    def encode(self) -> bytes:
        if self.sequence <= 0 or max(abs(self.x), abs(self.y)) > 1000:
            raise ValueError("invalid sequence or movement")
        if self.buttons not in (0, 1):
            raise ValueError("reserved button bits")
        try:
            header = HEADER.pack(b"AG", VERSION, 3, INPUT.size, self.sequence)
            payload = INPUT.pack(
                self.x, self.y, self.yaw, self.claimed_x, self.claimed_y,
                self.tick, self.buttons, self.client_time_ms,
            )
        except StructError as error:
            raise ValueError("invalid input fields") from error
        return header + payload


def decode(frame: bytes) -> Input | None:
    if len(frame) < HEADER.size:
        raise ValueError("incomplete frame header")
    magic, version, kind, size, sequence = HEADER.unpack_from(frame)
    if magic != b"AG" or version != VERSION or len(frame) != size + HEADER.size:
        raise ValueError("invalid frame header")
    if kind == 0 and frame == hello():
        return None
    if kind != 3 or size != INPUT.size:
        raise ValueError("expected HELLO or INPUT")
    message = Input(sequence, *INPUT.unpack_from(frame, HEADER.size))
    message.encode()
    return message


def generate(seed: int, preset: str) -> list[Label]:
    rng = Random(seed)
    severity = PRESETS[preset]
    return [
        {
            "source": "offline_fixture",
            "run_id": f"{seed}-{preset}",
            "instance_id": 0,
            "scenario": scenario,
            "tick": tick * 60,
            "parameters": {"severity": severity, "variant": rng.randrange(256)},
        }
        for tick, scenario in enumerate(SCENARIOS, 1)
    ]


def main() -> None:
    parser = argparse.ArgumentParser(description="Emit deterministic detector fixture labels")
    parser.add_argument("--seed", type=int, required=True)
    parser.add_argument("--preset", choices=PRESETS, required=True)
    options = parser.parse_args()
    for label in generate(options.seed, options.preset):
        print(json.dumps(label, sort_keys=True))


if __name__ == "__main__":
    main()
