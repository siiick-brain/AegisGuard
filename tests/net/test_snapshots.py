import argparse
import socket
import ssl
import struct
import time
from pathlib import Path

HEADER = struct.Struct("!2sBBHQ")
SNAPSHOT = struct.Struct("!QQB")
PLAYER = struct.Struct("!QiiHIB")
INPUT = struct.Struct("!hhHiiQBQ")
PORTABLE_TIMEOUT = 2.0


def connect(context: ssl.SSLContext, port: int) -> ssl.SSLSocket:
    with socket.create_connection(("127.0.0.1", port), timeout=PORTABLE_TIMEOUT) as raw:
        return context.wrap_socket(raw, server_hostname="localhost")


def authenticate(stream: ssl.SSLSocket, token_file: Path) -> None:
    credential = bytes.fromhex(token_file.read_text(encoding="ascii").strip())
    if len(credential) != 32:
        raise ValueError("demo credential must be 32 bytes")
    stream.sendall(credential + HEADER.pack(b"AG", 4, 0, 2, 0) + b"\x00\x04")


def read_exact(stream: ssl.SSLSocket, size: int, deadline: float) -> bytes:
    result = bytearray()
    while len(result) < size:
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise TimeoutError("snapshot deadline expired")
        stream.settimeout(remaining)
        chunk = stream.recv(size - len(result))
        if not chunk:
            raise ConnectionError("server closed while sending a frame")
        result.extend(chunk)
    return bytes(result)


def read_snapshot(
    stream: ssl.SSLSocket, deadline: float
) -> tuple[int, dict[int, tuple[int, int]]]:
    while True:
        magic, version, kind, size, sequence = HEADER.unpack(
            read_exact(stream, HEADER.size, deadline)
        )
        if magic != b"AG" or version != 4 or not sequence or size > 385:
            raise ValueError("invalid server frame header")
        payload = read_exact(stream, size, deadline)
        if kind != 4:
            continue
        if len(payload) < SNAPSHOT.size:
            raise ValueError("truncated snapshot")
        _, acknowledged, count = SNAPSHOT.unpack_from(payload)
        if count > 16 or len(payload) != SNAPSHOT.size + count * PLAYER.size:
            raise ValueError("invalid snapshot player count")
        players = {
            player_id: (x, y)
            for player_id, x, y, *_ in PLAYER.iter_unpack(payload[SNAPSHOT.size :])
        }
        if len(players) != count:
            raise ValueError("duplicate snapshot player ID")
        return acknowledged, players


def check_replication(
    port: int, ca: Path, token_a: Path, token_b: Path, player_b: int
) -> None:
    context = ssl.create_default_context(cafile=str(ca))
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    with connect(context, port) as recipient:
        authenticate(recipient, token_a)
        _, before_join = read_snapshot(recipient, time.monotonic() + PORTABLE_TIMEOUT)
        if player_b in before_join:
            raise AssertionError("player B appeared before connecting")
        with connect(context, port) as mover:
            authenticate(mover, token_b)
            joined_by = time.monotonic() + 0.100
            players = before_join
            while player_b not in players:
                _, players = read_snapshot(recipient, joined_by)
            initial_x, initial_y = players[player_b]

            payload = INPUT.pack(1000, 0, 0, initial_x, initial_y, 0, 0, 0)
            mover.sendall(HEADER.pack(b"AG", 4, 3, len(payload), 1) + payload)
            deadline = time.monotonic() + PORTABLE_TIMEOUT
            acknowledged = 0
            while not acknowledged:
                acknowledged, _ = read_snapshot(mover, deadline)
            if acknowledged != 1:
                raise AssertionError("snapshot ACK did not name the applied input")
            players = {player_b: (initial_x, initial_y)}
            while players.get(player_b) == (initial_x, initial_y):
                _, players = read_snapshot(recipient, deadline)
            if player_b not in players:
                raise AssertionError("player B disappeared after moving")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Check replication on a local demo listener")
    parser.add_argument("--port", type=int, required=True)
    parser.add_argument("--ca", type=Path, required=True)
    parser.add_argument("--token-a", type=Path, required=True)
    parser.add_argument("--token-b", type=Path, required=True)
    parser.add_argument("--player-b", type=int, required=True)
    args = parser.parse_args()
    check_replication(args.port, args.ca, args.token_a, args.token_b, args.player_b)
