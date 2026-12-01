import json
import os
import re
import signal
import subprocess
import socket
import ssl
import struct
import time
from pathlib import Path

from test_server_smoke import available_port, https_get, make_test_certificates

HEADER = struct.Struct("!2sBBHQ")
SNAPSHOT = struct.Struct("!QQB")
PLAYER = struct.Struct("!QiiHIB")
INPUT = struct.Struct("!hhHiiQBQ")
PORTABLE_TIMEOUT = 2.0
GROUP = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0


def stop(server: subprocess.Popen[bytes]) -> None:
    # A clean stop lets the server flush its evidence log and coverage counters.
    if server.poll() is None:
        server.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGTERM)
        try:
            server.wait(timeout=10)
        except subprocess.TimeoutExpired:
            server.terminate()
            server.wait(timeout=5)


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


def read_frame(stream: ssl.SSLSocket, deadline: float) -> tuple[int, bytes]:
    magic, version, kind, size, sequence = HEADER.unpack(
        read_exact(stream, HEADER.size, deadline)
    )
    if magic != b"AG" or version != 4 or not sequence or size > 385:
        raise ValueError("invalid server frame header")
    return kind, read_exact(stream, size, deadline)


def read_snapshot(
    stream: ssl.SSLSocket, deadline: float
) -> tuple[int, dict[int, tuple[int, int]]]:
    while True:
        kind, payload = read_frame(stream, deadline)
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
            timestamp = bytes.fromhex("0000000000001234")
            mover.sendall(HEADER.pack(b"AG", 4, 6, len(timestamp), 2) + timestamp)
            kind, echoed = read_frame(mover, deadline)
            while kind != 7:
                kind, echoed = read_frame(mover, deadline)
            assert echoed == timestamp



def test_live_snapshot_stream_and_slow_peer_metric(tmp_path: Path) -> None:
    build = Path(os.environ["AEGISGUARD_BUILD_DIR"])
    binary = build / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")
    ca, cert, key, admin_cert, admin_key = make_test_certificates(tmp_path)
    port, admin_port = available_port(), available_port()
    while admin_port == port:
        admin_port = available_port()
    token = tmp_path / "player.token"
    token_b = tmp_path / "player.token.8"
    config = tmp_path / "server.json"
    evidence = tmp_path / "evidence.log"
    checkpoint = tmp_path / "evidence.checkpoint"
    config.write_text(json.dumps({
        "port": port,
        "admin_port": admin_port,
        "tls_certificate": str(cert),
        "tls_private_key": str(key),
        "admin_ca_certificate": str(ca),
        "token_file": str(token),
        "demo_player_count": 2,
        "frame_timeout_ms": 30000,
        "snapshot_rate_hz": 20,
        "maximum_outbound_frames": 2,
        "evidence_log_path": str(evidence),
        "evidence_checkpoint_path": str(checkpoint),
    }), encoding="utf-8")
    with subprocess.Popen([str(binary), "--config", str(config)],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                          creationflags=GROUP) as server:
        try:
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                if server.poll() is not None:
                    raise AssertionError(f"demo server exited with status {server.returncode}")
                try:
                    if https_get(admin_port, ca, "/healthz", timeout=0.25)[0] == 200:
                        break
                except OSError:
                    time.sleep(0.02)
            else:
                raise AssertionError("local admin endpoint did not start")

            check_replication(port, ca, token, token_b, 8)
            status, metrics = https_get(admin_port, ca, "/metrics", admin_cert, admin_key)
            assert status == 200
            assert b"aegisguard_slow_client_drops 0\n" in metrics

            context = ssl.create_default_context(cafile=str(ca))
            context.minimum_version = ssl.TLSVersion.TLSv1_3
            with socket.socket() as raw:
                raw.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 1024)
                raw.settimeout(PORTABLE_TIMEOUT)
                raw.connect(("127.0.0.1", port))
                with context.wrap_socket(raw, server_hostname="localhost") as stalled:
                    authenticate(stalled, token)
                    deadline = time.monotonic() + 25
                    while time.monotonic() < deadline:
                        status, metrics = https_get(
                            admin_port, ca, "/metrics", admin_cert, admin_key, timeout=1
                        )
                        assert status == 200
                        if b"aegisguard_slow_client_drops 1\n" in metrics:
                            break
                        time.sleep(0.2)
                    else:
                        raise AssertionError("slow peer did not increment the drop metric")

            with connect(context, port) as audited:
                authenticate(audited, token)
                deadline = time.monotonic() + PORTABLE_TIMEOUT
                read_snapshot(audited, deadline)
                stamp = bytes.fromhex("0000000000001234")
                ping = HEADER.pack(b"AG", 4, 6, len(stamp), 1) + stamp
                audited.sendall(ping)
                kind, payload = read_frame(audited, deadline)
                while kind != 7:
                    kind, payload = read_frame(audited, deadline)
                assert payload == stamp
                audited.sendall(ping)
                while not evidence.read_bytes():
                    if time.monotonic() >= deadline:
                        raise AssertionError("replayed sequence did not produce evidence")
                    time.sleep(0.02)
        finally:
            stop(server)

    entries = evidence.read_text(encoding="ascii").splitlines()
    assert len(entries) == 1
    _, tick, rule, session, measurements = entries[0].split("\t")
    assert int(tick) >= 0
    assert rule == "replayed_sequence"
    assert re.fullmatch(r"[a-f0-9]{32}", session)
    assert token.read_text(encoding="ascii").strip() not in entries[0]
    assert measurements == "observations=1"
    count, digest = checkpoint.read_text(encoding="ascii").splitlines()[-1].split()
    verify = build / ("aegisguard_evidence_verify.exe" if os.name == "nt" else "aegisguard_evidence_verify")
    verification = subprocess.run(
        [str(verify), str(evidence), count, digest],
        text=True, capture_output=True, timeout=5, check=False,
    )
    assert verification.returncode == 0, verification.stderr
    assert verification.stdout.strip() == "OK"

    first, second = token.read_bytes(), token_b.read_bytes()
    assert first != second
    rejected = subprocess.run([str(binary), "--config", str(config)],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                              timeout=5, check=False)
    assert rejected.returncode != 0
    assert (token.read_bytes(), token_b.read_bytes()) == (first, second)

    shared_token = tmp_path / "shared.token"
    try:
        os.link(evidence, shared_token)
    except OSError:
        pass
    else:
        alias_config = tmp_path / "alias.json"
        alias_settings = json.loads(config.read_text(encoding="utf-8"))
        alias_settings.update(token_file=str(shared_token), demo_player_count=1)
        alias_config.write_text(json.dumps(alias_settings), encoding="utf-8")
        before = evidence.read_bytes()
        rejected = subprocess.run(
            [str(binary), "--config", str(alias_config)],
            capture_output=True, text=True, timeout=5, check=False,
        )
        assert rejected.returncode != 0
        assert "evidence paths must not share a demo token path" in rejected.stderr
        assert evidence.read_bytes() == before

    rollback_token = tmp_path / "rollback.token"
    blocked_token = tmp_path / "rollback.token.8"
    try:
        blocked_token.symlink_to(tmp_path / "missing")
    except OSError:
        return
    settings = json.loads(config.read_text(encoding="utf-8"))
    settings["token_file"] = str(rollback_token)
    config.write_text(json.dumps(settings), encoding="utf-8")
    rejected = subprocess.run([str(binary), "--config", str(config)],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                              timeout=5, check=False)
    assert rejected.returncode != 0
    assert not rollback_token.exists()
    assert blocked_token.is_symlink()


def test_deathmatch_provisions_distinct_server_owned_spawns(tmp_path: Path) -> None:
    build = Path(os.environ["AEGISGUARD_BUILD_DIR"])
    binary = build / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")
    ca, cert, key, *_ = make_test_certificates(tmp_path)
    port, admin_port = available_port(), available_port()
    while admin_port == port:
        admin_port = available_port()
    first_token = tmp_path / "player.token"
    second_token = tmp_path / "player.token.8"
    config = tmp_path / "deathmatch.json"
    config.write_text(json.dumps({
        "port": port,
        "admin_port": admin_port,
        "tls_certificate": str(cert),
        "tls_private_key": str(key),
        "admin_ca_certificate": str(ca),
        "token_file": str(first_token),
        "demo_player_count": 2,
        "deathmatch": True,
        "frame_timeout_ms": 3000,
    }), encoding="utf-8")

    with subprocess.Popen([str(binary), "--config", str(config)],
                          stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                          creationflags=GROUP) as server:
        try:
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                assert server.poll() is None
                try:
                    if https_get(admin_port, ca, "/healthz", timeout=0.25)[0] == 200:
                        break
                except OSError:
                    time.sleep(0.02)
            else:
                raise AssertionError("local deathmatch server did not start")

            context = ssl.create_default_context(cafile=str(ca))
            context.minimum_version = ssl.TLSVersion.TLSv1_3
            with connect(context, port) as first, connect(context, port) as second:
                authenticate(first, first_token)
                authenticate(second, second_token)
                deadline = time.monotonic() + PORTABLE_TIMEOUT
                while True:
                    kind, payload = read_frame(first, deadline)
                    if kind == 5 and payload[0] == 5:
                        break
                _, players = read_snapshot(first, deadline)
                assert set(players) == {7, 8}
                assert players[7] != players[8]
                assert all(0 < value < 100_000 for position in players.values() for value in position)
        finally:
            stop(server)
