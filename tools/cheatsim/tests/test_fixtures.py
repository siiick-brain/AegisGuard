import json
from pathlib import Path
import unittest

from tools.cheatsim.fixtures import Input, address, decode, generate, hello
from tools.cheatsim.smoke import loopback


class FixtureTests(unittest.TestCase):
    def test_literal_private_address_policy(self) -> None:
        for value in ("127.0.0.1", "10.0.0.5", "172.16.0.1", "192.168.1.1", "::1"):
            with self.subTest(value=value):
                self.assertEqual(str(address(value)), value)
        for value in ("8.8.8.8", "172.32.0.1", "100.64.0.1", "0.0.0.0", "localhost", "169.254.2.1"):
            with self.subTest(value=value):
                with self.assertRaises(ValueError):
                    address(value)

    def test_hello_and_input_wire_vectors(self) -> None:
        path = Path(__file__).resolve().parents[3] / "docs/protocol-vectors.json"
        fixtures = json.loads(path.read_text(encoding="utf-8"))
        for vector in fixtures["vectors"]:
            if vector["message"] not in ("HELLO", "INPUT"):
                continue
            with self.subTest(name=vector["name"]):
                packet = bytes.fromhex(vector["hex"])
                if vector["valid"]:
                    decoded = decode(packet)
                    self.assertEqual(hello() if decoded is None else decoded.encode(), packet)
                else:
                    with self.assertRaises(ValueError):
                        decode(packet)

    def test_seeded_fixtures_have_repeatable_labels(self) -> None:
        samples = generate(10427, "obvious")
        self.assertEqual(samples, generate(10427, "obvious"))
        self.assertNotEqual(samples, generate(12007, "obvious"))
        self.assertEqual(
            {sample["scenario"] for sample in samples},
            {"speed", "teleport", "out_of_bounds", "aim_snap", "early_fire",
             "reorder", "duplicate", "clock_jump", "inflated_delta", "burst"},
        )
        for sample in samples:
            self.assertEqual(sample["source"], "offline_fixture")

    def test_packet_boundary_rejects_illegal_controls(self) -> None:
        for packet in (Input(0), Input(1, x=1001), Input(1, buttons=128)):
            with self.assertRaises(ValueError):
                packet.encode()

    def test_live_smoke_is_loopback_only(self) -> None:
        self.assertEqual(str(loopback("127.0.0.1")), "127.0.0.1")
        self.assertEqual(str(loopback("::1")), "::1")
        for value in ("10.0.0.5", "8.8.8.8", "localhost"):
            with self.subTest(value=value):
                with self.assertRaises(ValueError):
                    loopback(value)
