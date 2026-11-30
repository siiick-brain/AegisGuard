"""Generate an offline trace of legitimate bot input."""

import argparse
import json
from collections.abc import Iterator
from dataclasses import dataclass
from random import Random
from typing import TypedDict

from tools.cheatsim.fixtures import Input


class Sample(TypedDict):
    source: str
    run_id: str
    instance_id: int
    tick: int
    sent_ms: int
    delivered_ms: int | None
    input: dict[str, int]


# A closed square keeps positions in the fixture arena.
LEGS = ((1, 0, 0), (0, 1, 16384), (-1, 0, 32768), (0, -1, 49152))
TICKS_PER_LEG = 30
STEP_MILLIUNITS = 80
REACTION_TICKS = 9


@dataclass(frozen=True)
class Workload:
    seed: int
    ticks: int = 120
    count: int = 1
    latency_ms: int = 0
    jitter_ms: int = 0
    loss_percent: int = 0

    def __post_init__(self) -> None:
        if not 1 <= self.ticks <= 600 or not 1 <= self.count <= 16:
            raise ValueError("expected 1 to 600 ticks and 1 to 16 bots")
        if not 0 <= self.latency_ms <= 500 or not 0 <= self.jitter_ms <= 100:
            raise ValueError("expected latency of 0 to 500 ms and jitter of 0 to 100 ms")
        if not 0 <= self.loss_percent <= 100:
            raise ValueError("loss percentage must be 0 to 100")


def generate(workload: Workload) -> Iterator[Sample]:
    for bot in range(workload.count):
        aim = Random(f"{workload.seed}:aim:{bot}")
        link = Random(f"{workload.seed}:link:{bot}")
        x = 3000 + bot * 100
        y = 3000
        for tick in range(workload.ticks):
            dx, dy, _ = LEGS[(tick // TICKS_PER_LEG) % len(LEGS)]
            aim_tick = max(0, tick - REACTION_TICKS)
            heading = LEGS[(aim_tick // TICKS_PER_LEG) % len(LEGS)][2]
            yaw = (heading + aim.randint(-320, 320)) % 65536
            sent = tick * 1000 // 60
            delay = max(0, workload.latency_ms + link.randint(-workload.jitter_ms, workload.jitter_ms))
            received = None if link.randrange(100) < workload.loss_percent else sent + delay
            packet = Input(tick + 1, dx * 1000, dy * 1000, yaw, x, y, tick, 0, sent)
            yield {
                "source": "offline_legitimate",
                "run_id": (
                    f"legitimate-{workload.seed}-{workload.ticks}-{workload.count}-"
                    f"{workload.latency_ms}-{workload.jitter_ms}-{workload.loss_percent}"
                ),
                "instance_id": bot,
                "tick": tick,
                "sent_ms": sent,
                "delivered_ms": received,
                "input": vars(packet),
            }
            x += dx * STEP_MILLIUNITS
            y += dy * STEP_MILLIUNITS


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seed", type=int, required=True)
    parser.add_argument("--ticks", type=int, default=120)
    parser.add_argument("--count", type=int, default=1)
    parser.add_argument("--latency-ms", type=int, default=0)
    parser.add_argument("--jitter-ms", type=int, default=0)
    parser.add_argument("--loss-percent", type=int, default=0)
    args = parser.parse_args()
    try:
        workload = Workload(**vars(args))
    except ValueError as error:
        parser.error(str(error))
    for sample in generate(workload):
        print(json.dumps(sample, sort_keys=True))


if __name__ == "__main__":
    main()
