import argparse
import ipaddress
import json
import socket
import ssl
import time
from datetime import datetime, timezone
from pathlib import Path
from uuid import uuid4

from tools.cheatsim.fixtures import Input, address, hello


def loopback(value: str) -> ipaddress.IPv4Address | ipaddress.IPv6Address:
    target = address(value)
    if not target.is_loopback:
        raise ValueError("the live smoke requires a literal loopback address")
    return target


def run(host: str, port: int, ca: Path, token_file: Path) -> dict[str, str | int]:
    target = loopback(host)
    if not 1 <= port <= 65535:
        raise ValueError("port must be between 1 and 65535")
    repository = Path(__file__).resolve().parents[2]
    if token_file.resolve().is_relative_to(repository):
        raise ValueError("put the demo token outside the repository")
    try:
        token = bytes.fromhex(token_file.read_text(encoding="ascii").strip())
    except ValueError:
        raise ValueError("expected a hexadecimal demo token") from None
    if len(token) != 32:
        raise ValueError("expected a 32 byte demo token")
    context = ssl.create_default_context(cafile=str(ca))
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    with socket.create_connection((str(target), port), timeout=3) as connection:
        with context.wrap_socket(connection, server_hostname="localhost") as stream:
            stream.sendall(token + hello() + Input(1).encode())
            stream.settimeout(0.3)
            try:
                data = stream.recv(1)
            except TimeoutError:
                data = None
            if data == b"":
                raise ValueError("server closed the connection after INPUT")
            return {
                "source": "loopback_tls_smoke",
                "scenario": "legitimate_input",
                "run_id": str(uuid4()),
                "instance_id": 0,
                "monotonic_ns": time.monotonic_ns(),
                "wall_time": datetime.now(timezone.utc).isoformat(),
                "tls": stream.version() or "unknown",
                "observation": "connection_remained_open",
            }


def main() -> None:
    parser = argparse.ArgumentParser(description="Send one benign loopback INPUT")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", required=True, type=int)
    parser.add_argument("--ca", required=True, type=Path)
    parser.add_argument("--token-file", required=True, type=Path)
    options = parser.parse_args()
    try:
        result = run(options.host, options.port, options.ca, options.token_file)
    except (OSError, ValueError) as error:
        parser.exit(1, f"Loopback smoke failed: {error}\n")
    print(json.dumps(result, sort_keys=True))


if __name__ == "__main__":
    main()
