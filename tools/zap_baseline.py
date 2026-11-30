"""Run the ZAP baseline scan against a throwaway local admin endpoint only."""

import argparse
import json
import os
import shutil
import subprocess
from pathlib import Path

from tools.evaluate_sim import ROOT, Lab, openssl

IMAGE = "ghcr.io/zaproxy/zaproxy@sha256:d0fa70b1d435b883ed66ab97f8b50a5406dc75e9fbaeef80a8884293c8f9437c"


def scan(lab: Lab, work: Path, name: str, path: str, client_certificate: bool) -> dict[str, object]:
    # The container reaches the loopback-bound server through Docker Desktop's
    # host gateway. Nothing outside this machine is scanned.
    target = f"https://host.docker.internal:{lab.admin_port}{path}"
    options = "-config connection.timeoutInSecs=10"
    if client_certificate:
        options += (" -config certificate.use=true -config certificate.pkcs12.path=/zap/wrk/admin.p12"
                    " -config certificate.pkcs12.password=lab -config certificate.pkcs12.index=0")
    command = ["docker", "run", "--rm", "-v", f"{work}:/zap/wrk:rw", IMAGE, "zap-baseline.py",
               "-t", target, "-J", f"{name}.json", "-r", f"{name}.html", "-I", "-z", options]
    done = subprocess.run(command, capture_output=True, text=True, timeout=900, check=False)
    (work / f"{name}.log").write_text(done.stdout + done.stderr, encoding="utf-8")
    report = json.loads((work / f"{name}.json").read_text(encoding="utf-8")) if (work / f"{name}.json").exists() else {}
    alerts = [
        {"name": alert["name"], "risk": alert["riskdesc"], "instances": len(alert.get("instances", [])),
         "solution": alert.get("solution", "")}
        for site in report.get("site", []) for alert in site.get("alerts", [])
    ]
    return {"target_path": path, "client_certificate": client_certificate, "exit_code": done.returncode,
            "summary": [line for line in done.stdout.splitlines() if line.startswith(("FAIL", "WARN", "PASS:"))][-6:],
            "alerts": alerts}


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=ROOT / "build")
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/zap")
    options = parser.parse_args()
    binary = options.build_dir / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")
    options.output.mkdir(parents=True, exist_ok=True)
    results = []
    with Lab(binary, 1, "zap") as lab:
        work = lab.directory / "zap"
        work.mkdir()
        openssl("pkcs12", "-export", "-in", str(lab.certs["admin.pem"]), "-inkey", str(lab.certs["admin.key"]),
                "-out", str(work / "admin.p12"), "-passout", "pass:lab")
        results.append(scan(lab, work, "health", "/healthz", False))
        results.append(scan(lab, work, "metrics", "/metrics", True))
        for name in ("health", "metrics"):
            for suffix in ("json", "html"):
                source = work / f"{name}.{suffix}"
                if source.exists():
                    shutil.copy(source, options.output / source.name)
    (options.output / "summary.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
    print(json.dumps(results, indent=2)[:3000])


if __name__ == "__main__":
    main()
