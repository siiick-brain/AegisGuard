import os
import socket
import ssl
import subprocess
from pathlib import Path

from tools.evaluate_sim import Lab


def server_binary() -> Path:
    build = Path(os.environ["AEGISGUARD_BUILD_DIR"])
    return build / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")


def test_admin_responses_forbid_caching_sniffing_and_cross_origin_reads() -> None:
    with Lab(server_binary(), 1, "headers") as lab:
        context = ssl.create_default_context(cafile=str(lab.certs["ca.pem"]))
        with socket.create_connection(("127.0.0.1", lab.admin_port), timeout=5) as raw:
            with context.wrap_socket(raw, server_hostname="localhost") as stream:
                stream.sendall(b"GET /healthz HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n")
                response = b""
                while chunk := stream.recv(4096):
                    response += chunk
    headers = response.split(b"\r\n\r\n", 1)[0].decode("ascii").lower().splitlines()
    for expected in ("cache-control: no-store", "x-content-type-options: nosniff",
                     "strict-transport-security: max-age=31536000",
                     "cross-origin-resource-policy: same-origin"):
        assert expected in headers


def test_admin_listener_accepts_tls13_session_resumption(tmp_path: Path) -> None:
    session = tmp_path / "session.pem"
    with Lab(server_binary(), 1, "resume") as lab:
        base = ["openssl", "s_client", "-connect", f"127.0.0.1:{lab.admin_port}", "-servername", "localhost",
                "-CAfile", str(lab.certs["ca.pem"]), "-tls1_3", "-ign_eof"]
        request = b"GET /healthz HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n"
        first = subprocess.run([*base, "-sess_out", str(session)], input=request,
                               capture_output=True, timeout=20, check=False)
        second = subprocess.run([*base, "-sess_in", str(session)], input=request,
                                capture_output=True, timeout=20, check=False)
    assert b"200 OK" in first.stdout
    output = second.stdout + second.stderr
    assert b"internal error" not in output.lower()
    assert b"200 OK" in second.stdout
