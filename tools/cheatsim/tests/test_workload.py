import json
import unittest
from dataclasses import replace

from tools.cheatsim.fixtures import Input, decode
from tools.cheatsim.workload import Workload, generate


class WorkloadTests(unittest.TestCase):
    def test_same_seed_gives_identical_trace(self) -> None:
        workload = Workload(seed=42, count=2, latency_ms=90, jitter_ms=20, loss_percent=2)
        first = json.dumps(list(generate(workload)), sort_keys=True)
        self.assertEqual(first, json.dumps(list(generate(workload)), sort_keys=True))
        self.assertNotEqual(
            first,
            json.dumps(list(generate(replace(workload, seed=43))), sort_keys=True),
        )

    def test_multi_bot_inputs_stay_ordered_and_round_trip(self) -> None:
        samples = list(generate(Workload(seed=21, count=3, ticks=32)))
        for bot in range(3):
            packets = [Input(**entry["input"]) for entry in samples if entry["instance_id"] == bot]
            self.assertEqual([packet.sequence for packet in packets], list(range(1, 33)))
            self.assertEqual(packets[0].claimed_x, 3000 + bot * 100)
            for packet in packets:
                self.assertEqual(packet.buttons, 0)
                self.assertEqual(decode(packet.encode()), packet)

    def test_waypoint_turn_and_delayed_aim(self) -> None:
        trace = list(generate(Workload(seed=12)))
        straight, turn, react = (Input(**trace[i]["input"]) for i in (29, 30, 39))
        self.assertEqual((straight.x, straight.y), (1000, 0))
        self.assertEqual((turn.x, turn.y), (0, 1000))
        self.assertEqual(turn.claimed_x - straight.claimed_x, 80)
        self.assertLessEqual(min(turn.yaw, 65536 - turn.yaw), 320)
        self.assertLessEqual(abs(react.yaw - 16384), 320)

    def test_network_effects_are_only_delivery_metadata(self) -> None:
        normal = list(generate(Workload(12, latency_ms=100, jitter_ms=20)))
        missing = list(generate(Workload(12, latency_ms=100, jitter_ms=20, loss_percent=100)))
        self.assertEqual([row["input"] for row in normal], [row["input"] for row in missing])
        for event in normal:
            delivered = event["delivered_ms"]
            assert delivered is not None
            self.assertIn(delivered - event["sent_ms"], range(80, 121))
        self.assertTrue(all(row["delivered_ms"] is None for row in missing))

    def test_out_of_range_configuration_is_rejected(self) -> None:
        for overrides in ({"ticks": 601}, {"count": 17}, {"latency_ms": -1},
                          {"jitter_ms": 101}, {"loss_percent": 101}):
            with self.subTest(overrides=overrides):
                with self.assertRaises(ValueError):
                    Workload(42, **overrides)
