import json
import os
import shutil
import socket
import ssl
import time
from pathlib import Path

import pytest

from tools.cheatsim.fixtures import hello
from tools.evaluate_sim import Lab, certificates


def server_binary() -> Path:
    build = Path(os.environ["AEGISGUARD_BUILD_DIR"])
    return build / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")


def snapshot_after_hello(port: int, ca: Path, token_file: Path) -> bool:
    """True when the server streams a frame after HELLO, False when it closes."""
    context = ssl.create_default_context(cafile=str(ca))
    context.minimum_version = ssl.TLSVersion.TLSv1_3
    with socket.create_connection(("127.0.0.1", port), timeout=3) as raw:
        with context.wrap_socket(raw, server_hostname="localhost") as stream:
            stream.sendall(bytes.fromhex(token_file.read_text(encoding="ascii").strip()) + hello())
            stream.settimeout(2)
            try:
                return bool(stream.recv(1))
            except (TimeoutError, ConnectionError, ssl.SSLError):
                return False


def test_rotated_certificates_and_tokens_replace_the_old_ones() -> None:
    lab = Lab(server_binary(), 1, "rotation")
    with lab:
        assert snapshot_after_hello(lab.port, lab.certs["ca.pem"], lab.token_file(0))
    old_ca = lab.directory / "old-ca.pem"
    old_token = lab.directory / "old.token"
    shutil.copy(lab.certs["ca.pem"], old_ca)
    shutil.copy(lab.token_file(0), old_token)

    # Rotate to a new CA and server certificate in place. The token needs a
    # fresh path because the server refuses to overwrite an existing token file.
    lab.certs = certificates(lab.directory)
    config_path = lab.directory / "server.json"
    config = json.loads(config_path.read_text(encoding="utf-8"))
    lab.token = lab.directory / "rotated.token"
    config["token_file"] = str(lab.token)
    config_path.write_text(json.dumps(config), encoding="utf-8")
    time.sleep(0.2)

    with lab:
        with pytest.raises(ssl.SSLCertVerificationError):
            snapshot_after_hello(lab.port, old_ca, lab.token_file(0))
        assert not snapshot_after_hello(lab.port, lab.certs["ca.pem"], old_token)
        assert snapshot_after_hello(lab.port, lab.certs["ca.pem"], lab.token_file(0))
    assert old_token.read_bytes() != lab.token_file(0).read_bytes()
