"""Run live simulator cohorts against a local server and score the detectors."""

import argparse
import csv
import html
import json
import os
import re
import signal
import socket
import ssl
import subprocess
import sys
import tempfile
import threading
import time
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from random import Random
from typing import Any

from tools.cheatsim.live import CHEATS, PRESETS, Plan, run_session
from tools.evaluation.render_benchmark_graph import percentile

ROOT = Path(__file__).resolve().parents[1]
LEVELS = {"observe": 0, "review": 1, "throttle": 2, "disconnect": 3}
FLAG, RESTRICT, KICK = LEVELS["review"], LEVELS["throttle"], LEVELS["disconnect"]
T1_WINDOW_MS = 5000
DETECTION = re.compile(
    r"rule=(?P<rule>\w+) player=(?P<player>\d+) tick=(?P<tick>\d+) "
    r"recommended=(?P<recommended>\w+) applied=(?P<applied>\w+)"
)
FIRST_PLAYER = 7
AIM_CHEAT_SECONDS = 60.0


def seeds() -> list[int]:
    text = (ROOT / "docs/evaluation-seeds.md").read_text(encoding="utf-8")
    row = next(line for line in text.splitlines() if line.startswith("| Evaluation"))
    return [int(value) for value in row.split("|")[2].split(",")]


def parse_detections(lines: list[str], cohort: str) -> list[dict[str, Any]]:
    found = []
    for line in lines:
        try:
            record = json.loads(line)
        except json.JSONDecodeError:
            continue
        match = DETECTION.fullmatch(record.get("message", "")) if record.get("event") == "rule_detection" else None
        if match:
            found.append({
                "cohort": cohort, "timestamp_ms": int(record["timestamp_ms"]),
                "rule": match["rule"], "player_id": int(match["player"]), "tick": int(match["tick"]),
                "level": LEVELS[match["recommended"]],
            })
    return found


def join(labels: list[dict[str, Any]], detections: list[dict[str, Any]]) -> dict[str, Any]:
    """Score labelled runs. A detection with no labelled run is a false positive."""
    by_run: dict[tuple[str, int], list[dict[str, Any]]] = defaultdict(list)
    for detection in detections:
        by_run[(detection["cohort"], detection["player_id"])].append(detection)
    runs = []
    for label in labels:
        key = (label["cohort"], label["player_id"])
        found = sorted(by_run.pop(key, []), key=lambda item: item["timestamp_ms"])
        injected = label.get("first_injection_ms")
        cheating = label["cheat"] != "off"
        relevant = [d for d in found if not cheating or (injected is not None and d["timestamp_ms"] >= injected)]
        flagged = [d for d in relevant if d["level"] >= FLAG]
        ttd = flagged[0]["timestamp_ms"] - injected if cheating and flagged and injected is not None else None
        runs.append({
            **label,
            "rules": sorted({d["rule"] for d in relevant}),
            "highest_level": max((d["level"] for d in relevant), default=-1),
            "detected": bool(flagged) if cheating else None,
            "time_to_detect_ms": ttd,
            "time_to_detect_ticks": None if ttd is None else round(ttd * 60 / 1000),
            "within_window": ttd is not None and ttd <= T1_WINDOW_MS,
            "false_positive": bool(flagged) if not cheating else None,
        })
    unlabelled = [d for items in by_run.values() for d in items]
    return {"runs": runs, "unlabelled": unlabelled}


def summarize(scored: dict[str, Any]) -> dict[str, Any]:
    cells: dict[tuple[str, str], list[dict[str, Any]]] = defaultdict(list)
    for run in scored["runs"]:
        # Target bots only give aimbot and triggerbot runs someone to shoot at.
        role = "target" if run["run_id"].startswith("target-") else run["cheat"]
        cells[(role, run["preset"])].append(run)
    rows = []
    for (cheat, preset), runs in sorted(cells.items()):
        times = [r["time_to_detect_ms"] for r in runs if r["time_to_detect_ms"] is not None]
        rows.append({
            "cheat": cheat, "preset": preset, "runs": len(runs),
            "detected": sum(bool(r["detected"]) for r in runs) if cheat not in ("off", "target") else None,
            "within_5s": sum(r["within_window"] for r in runs) if cheat not in ("off", "target") else None,
            "detection_rate": (sum(bool(r["detected"]) for r in runs) / len(runs))
            if cheat not in ("off", "target") else None,
            "ttd_p50_ms": percentile(times, 50) if times else None,
            "ttd_p95_ms": percentile(times, 95) if times else None,
            "rules": sorted({rule for r in runs for rule in r["rules"]}),
            "highest_level": max(r["highest_level"] for r in runs),
            "flagged": sum(r["highest_level"] >= FLAG for r in runs),
            "restricted": sum(r["highest_level"] >= RESTRICT for r in runs),
            "kicked": sum(r["highest_level"] >= KICK for r in runs),
        })
    single_signal_kicks = sum(
        1 for r in scored["runs"] if r["highest_level"] >= KICK and len(r["rules"]) == 1
    )
    return {"rows": rows, "unlabelled": len(scored["unlabelled"]), "single_signal_kicks": single_signal_kicks}


def openssl(*args: str) -> None:
    subprocess.run(["openssl", *args], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def certificates(directory: Path) -> dict[str, Path]:
    paths = {name: directory / name for name in ("ca.key", "ca.pem", "server.key", "server.pem",
                                                 "admin.key", "admin.pem")}
    openssl("req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", str(paths["ca.key"]),
            "-out", str(paths["ca.pem"]), "-days", "1", "-subj", "/CN=AegisGuard Lab CA",
            "-addext", "basicConstraints=critical,CA:TRUE", "-addext", "keyUsage=critical,keyCertSign,cRLSign")
    for name, usage, subject in (("server", "serverAuth", "/CN=localhost"), ("admin", "clientAuth", "/CN=lab-admin")):
        request = directory / f"{name}.csr"
        extensions = directory / f"{name}.ext"
        alt = "subjectAltName=DNS:localhost,IP:127.0.0.1\n" if name == "server" else ""
        extensions.write_text(f"{alt}extendedKeyUsage={usage}\n", encoding="ascii")
        openssl("req", "-newkey", "rsa:2048", "-nodes", "-keyout", str(paths[f"{name}.key"]),
                "-out", str(request), "-subj", subject)
        openssl("x509", "-req", "-in", str(request), "-CA", str(paths["ca.pem"]), "-CAkey", str(paths["ca.key"]),
                "-CAcreateserial", "-out", str(paths[f"{name}.pem"]), "-days", "1", "-extfile", str(extensions))
    return paths


def free_port() -> int:
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        return int(probe.getsockname()[1])


def metrics(port: int, certs: dict[str, Path]) -> dict[str, float]:
    context = ssl.create_default_context(cafile=str(certs["ca.pem"]))
    context.load_cert_chain(str(certs["admin.pem"]), str(certs["admin.key"]))
    with socket.create_connection(("127.0.0.1", port), timeout=5) as raw:
        with context.wrap_socket(raw, server_hostname="localhost") as stream:
            stream.sendall(b"GET /metrics HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n")
            body = b""
            while chunk := stream.recv(4096):
                body += chunk
    text = body.split(b"\r\n\r\n", 1)[1].decode("ascii")
    return {name: float(value) for name, value in (line.rsplit(" ", 1) for line in text.splitlines())}


class Lab:
    """One server process with N demo players in a throwaway directory."""

    def __init__(self, binary: Path, players: int, cohort: str, extra: dict[str, Any] | None = None) -> None:
        self.binary, self.players, self.cohort = binary, players, cohort
        self.directory = Path(tempfile.mkdtemp(prefix="aegisguard-eval-"))
        self.certs = certificates(self.directory)
        self.port, self.admin_port = free_port(), free_port()
        self.token = self.directory / "player.token"
        self.stderr = self.directory / "server.err"
        config = {
            "port": self.port, "admin_port": self.admin_port,
            "tls_certificate": str(self.certs["server.pem"]), "tls_private_key": str(self.certs["server.key"]),
            "admin_ca_certificate": str(self.certs["ca.pem"]), "token_file": str(self.token),
            "demo_player_count": players, "demo_player_id": FIRST_PLAYER,
            "maximum_connections": players * 2 + 8, "maximum_sessions": players * 2 + 8,
            # Every lab client shares 127.0.0.1, so the shared IP bucket scales with
            # the cohort. Per connection and per player limits stay at defaults.
            "ip_rate_capacity": 32.0 * players, "ip_rate_per_second": 90.0 * players,
            "evidence_log_path": str(self.directory / "evidence.log"),
            "evidence_checkpoint_path": str(self.directory / "evidence.checkpoint"),
            **(extra or {}),
        }
        (self.directory / "server.json").write_text(json.dumps(config), encoding="utf-8")
        self.process: subprocess.Popen[bytes] | None = None

    def token_file(self, index: int) -> Path:
        return self.token if index == 0 else Path(f"{self.token}.{FIRST_PLAYER + index}")

    def __enter__(self) -> "Lab":
        handle = self.stderr.open("wb")
        # Shells such as Git Bash can put another toolchain's runtime DLLs first.
        # The override applies to the server only so Python keeps its own OpenSSL.
        runtime = os.environ.get("AEGISGUARD_RUNTIME_DIR")
        env = {**os.environ, "PATH": runtime + os.pathsep + os.environ["PATH"]} if runtime else None
        # A separate process group lets __exit__ send CTRL_BREAK for a clean stop.
        group = subprocess.CREATE_NEW_PROCESS_GROUP if os.name == "nt" else 0
        self.process = subprocess.Popen([str(self.binary), "--config", str(self.directory / "server.json")],
                                        stdout=subprocess.DEVNULL, stderr=handle, env=env,
                                        creationflags=group)
        handle.close()
        deadline = time.monotonic() + 10
        while time.monotonic() < deadline:
            if self.process.poll() is not None:
                raise RuntimeError(f"server exited with {self.process.returncode}")
            try:
                metrics(self.admin_port, self.certs)
                return self
            except OSError:
                time.sleep(0.05)
        raise RuntimeError("server did not start")

    def __exit__(self, *_: object) -> None:
        if self.process and self.process.poll() is None:
            # A clean stop flushes the evidence log and coverage counters.
            self.process.send_signal(signal.CTRL_BREAK_EVENT if os.name == "nt" else signal.SIGTERM)
            try:
                self.process.wait(timeout=10)
            except subprocess.TimeoutExpired:
                self.process.terminate()
                self.process.wait(timeout=10)

    def detections(self) -> list[dict[str, Any]]:
        return parse_detections(self.stderr.read_text(encoding="utf-8", errors="replace").splitlines(), self.cohort)

    def evidence_records(self) -> int:
        path = self.directory / "evidence.log"
        return len(path.read_text(encoding="ascii").splitlines()) if path.exists() else 0


def run_cohort(binary: Path, cohort: str, plans: list[dict[str, Any]], scale: bool = False) -> dict[str, Any]:
    with Lab(binary, len(plans), cohort) as lab:
        sessions = [Plan(token_file=lab.token_file(i), player_id=FIRST_PLAYER + i, **plan)
                    for i, plan in enumerate(plans)]
        with ThreadPoolExecutor(len(sessions)) as pool:
            results = list(pool.map(lambda p: run_session(p, "127.0.0.1", lab.port, lab.certs["ca.pem"]), sessions))
        sample = metrics(lab.admin_port, lab.certs)
        process = None
        if scale:
            import psutil  # type: ignore[import-untyped]
            process = psutil.Process(lab.process.pid if lab.process else 0)
            cpu = process.cpu_times()
            sample["cpu_seconds"] = cpu.user + cpu.system
            sample["rss_mb"] = process.memory_info().rss / 2**20
    labels = [{**result.label(), "cohort": cohort} for result in results]
    detections = lab.detections()
    return {"labels": labels, "detections": detections, "metrics": sample,
            "evidence_records": lab.evidence_records(), "detection_lines": len(detections)}


def client_config(lab: Lab, port: int) -> Path:
    config = lab.directory / "client.cfg"
    settings = [
        "[server]", 'host="127.0.0.1"', 'tls_hostname="localhost"', f"port={port}",
        f"player_id={FIRST_PLAYER}", f'ca_path="{lab.certs["ca.pem"].as_posix()}"',
        f'token_file="{lab.token_file(0).as_posix()}"',
    ]
    config.write_text("\n".join(settings) + "\n", encoding="utf-8")
    return config


def run_godot(godot: Path, lab: Lab, port: int, mode: str, timeout: float) -> tuple[int | None, list[str]]:
    config = client_config(lab, port)
    command = [str(godot), "--headless", "--path", str(ROOT / "client"), "--", mode, "--config", str(config)]
    log = lab.directory / f"client{mode}.log"
    with log.open("wb") as handle:
        process = subprocess.Popen(command, stdout=handle, stderr=subprocess.STDOUT)
        try:
            code: int | None = process.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            # The console executable starts Godot as a child, so kill the whole tree.
            if os.name == "nt":
                subprocess.run(["taskkill", "/T", "/F", "/PID", str(process.pid)],
                               capture_output=True, check=False)
            else:
                process.kill()
            process.wait(timeout=10)
            code = None
    return code, log.read_text(encoding="utf-8", errors="replace").splitlines()


def bots_in_background(lab: Lab, plans: list[dict[str, Any]], first: int) -> threading.Thread:
    sessions = [Plan(token_file=lab.token_file(first + i), player_id=FIRST_PLAYER + first + i, **plan)
                for i, plan in enumerate(plans)]

    def run() -> None:
        with ThreadPoolExecutor(len(sessions)) as pool:
            list(pool.map(lambda p: run_session(p, "127.0.0.1", lab.port, lab.certs["ca.pem"]), sessions))

    thread = threading.Thread(target=run, daemon=True)
    thread.start()
    return thread


def reconciliation(binary: Path, godot: Path, delay_ms: int, loss_percent: float, seed: int) -> dict[str, Any]:
    with Lab(binary, 2, f"t7-{delay_ms}-{loss_percent}") as lab:
        proxy_port = free_port()
        proxy = subprocess.Popen([sys.executable, "-m", "tools.cheatsim.netem", "--listen-port", str(proxy_port),
                                  "--target-port", str(lab.port), "--delay-ms", str(delay_ms),
                                  "--loss-percent", str(loss_percent), "--seed", str(seed)], cwd=ROOT)
        try:
            time.sleep(1.0)
            bots = bots_in_background(lab, [{"run_id": f"t7-peer-{seed}", "seed": seed, "duration_s": 40.0}], 1)
            code, lines = run_godot(godot, lab, proxy_port, "--smoke", 60)
            bots.join(timeout=45)
        finally:
            proxy.terminate()
            proxy.wait(timeout=5)
    corrections = [float(m[1]) for m in (re.search(r"correction=([0-9.]+)", line) for line in lines) if m]
    return {"delay_ms_each_direction": delay_ms, "loss_percent": loss_percent, "exit_code": code,
            "snapshots": len(corrections),
            "correction_p50": percentile(corrections, 50) if corrections else None,
            "correction_p95": percentile(corrections, 95) if corrections else None,
            "correction_max": max(corrections, default=None),
            "result_line": next((line for line in lines if line.startswith("result=")), None)}


def deathmatch(binary: Path, godot: Path, seed: int) -> dict[str, Any]:
    with Lab(binary, 4, "t6", {"deathmatch": True}) as lab:
        outcome: dict[str, Any] = {}
        started = time.monotonic()
        client = threading.Thread(target=lambda: outcome.update(
            result=run_godot(godot, lab, lab.port, "--match", 125)), daemon=True)
        client.start()
        # The kill feed only counts kills the client saw, so the bots wait until
        # it has joined. A later join would make an honest client disagree.
        log = lab.directory / "client--match.log"
        while time.monotonic() - started < 30 and "state=connected" not in (
                log.read_text(errors="replace") if log.exists() else ""):
            time.sleep(0.1)
        bots = bots_in_background(lab, [
            {"run_id": f"t6-bot-{i}", "seed": seed + i, "duration_s": 125.0, "hunt": True} for i in range(3)
        ], 1)
        client.join(timeout=140)
        elapsed = time.monotonic() - started
        code, lines = outcome.get("result", (None, []))
        bots.join(timeout=130)
        if code != 0:
            # The lab directory is deleted on exit, so keep the client and server output.
            kept = ROOT / "artifacts/logs/t6-failed"
            kept.mkdir(parents=True, exist_ok=True)
            for source in (log, lab.stderr):
                if source.exists():
                    (kept / source.name).write_bytes(source.read_bytes())
    rounds = [line for line in lines if line.startswith("round_end ")]
    return {"exit_code": code, "seconds": round(elapsed, 1), "round_rows": rounds,
            "result_line": next((line for line in lines if line.startswith("result=")), None),
            "detections": [(d["player_id"], d["rule"], d["level"]) for d in lab.detections()]}


def cheat_plans(evaluation: list[int]) -> list[tuple[str, list[dict[str, Any]]]]:
    cohorts = []
    for cheat in CHEATS:
        for preset in PRESETS:
            for index, seed in enumerate(evaluation):
                # Aim cheats need many shots. Every kill also leaves a 3 s respawn gap.
                duration = AIM_CHEAT_SECONDS if cheat in ("aimbot", "triggerbot") else 6.0
                # One cheater plus one ordinary bot that serves as an aim target.
                cohorts.append((f"{cheat}-{preset}-{index}", [
                    {"run_id": f"{cheat}-{preset}-{seed}", "seed": seed, "cheat": cheat, "preset": preset,
                     "duration_s": duration},
                    {"run_id": f"target-{cheat}-{preset}-{seed}", "seed": seed + 1, "duration_s": duration},
                ]))
    return cohorts


def legitimate_plans(evaluation: list[int], runs: int, per_server: int) -> list[tuple[str, list[dict[str, Any]]]]:
    cohorts = []
    for batch in range(0, runs, per_server):
        plans = []
        for index in range(batch, min(runs, batch + per_server)):
            seed = evaluation[index % len(evaluation)]
            link = Random(f"{seed}:{index}:t2")
            plans.append({
                "run_id": f"legitimate-{seed}-{index}", "seed": seed + index, "duration_s": 10.0,
                "latency_ms": link.randint(0, 150), "jitter_ms": link.randint(0, 50),
                "loss_percent": round(link.uniform(0, 2), 2),
            })
        cohorts.append((f"legitimate-{batch // per_server}", plans))
    return cohorts


def render_chart(rows: list[dict[str, Any]]) -> str:
    cheats = [r for r in rows if r["cheat"] not in ("off", "target")]
    width, bar, gap = 760, 14, 6
    height = 40 + len(cheats) * (bar + gap)
    colors = {"subtle": "#9db4d8", "moderate": "#4f7fbf", "obvious": "#1f3f73"}
    parts = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" font-family="sans-serif" font-size="11">',
             '<text x="10" y="18">Detection rate per cheat and preset (live loopback lab runs)</text>']
    for i, row in enumerate(cheats):
        y = 30 + i * (bar + gap)
        rate = row["detection_rate"] or 0.0
        parts.append(f'<text x="10" y="{y + 11}">{html.escape(row["cheat"])} {row["preset"]}</text>')
        parts.append(f'<rect x="190" y="{y}" width="{rate * 480:.1f}" height="{bar}" fill="{colors[row["preset"]]}"/>')
        parts.append(f'<text x="{196 + rate * 480:.1f}" y="{y + 11}">{rate:.2f}</text>')
    parts.append("</svg>")
    return "\n".join(parts)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-dir", type=Path, default=Path(os.environ.get("AEGISGUARD_BUILD_DIR", ROOT / "build")))
    parser.add_argument("--output", type=Path, default=ROOT / "artifacts/eval")
    parser.add_argument("--legitimate-runs", type=int, default=208)
    parser.add_argument("--parallel", type=int, default=4)
    parser.add_argument("--only", choices=("cheats", "legitimate", "scale", "game", "reconciliation"),
                        action="append")
    parser.add_argument("--godot", type=Path, help="pinned Godot console executable for T6 and T7")
    options = parser.parse_args()
    binary = options.build_dir / "server" / ("aegisguard_server.exe" if os.name == "nt" else "aegisguard_server")
    selected = set(options.only or ("cheats", "legitimate", "scale"))
    if selected & {"game", "reconciliation"}:
        if not options.godot:
            parser.error("T6 and T7 need --godot")
        options.output.mkdir(parents=True, exist_ok=True)
        client: dict[str, Any] = {}
        target = options.output / "client.json"
        if "reconciliation" in selected:
            # T7 latency is applied to each direction, so 100 ms is about a 200 ms round trip.
            client["t7"] = [reconciliation(binary, options.godot, 100, loss, seeds()[0]) for loss in (0.0, 2.0)]
            target.write_text(json.dumps(client, indent=2), encoding="utf-8")
        if "game" in selected:
            client["t6"] = deathmatch(binary, options.godot, seeds()[0])
            target.write_text(json.dumps(client, indent=2), encoding="utf-8")
        print(json.dumps(client)[:2000])
        selected -= {"game", "reconciliation"}
        if not selected:
            return
    evaluation = seeds()
    options.output.mkdir(parents=True, exist_ok=True)
    lock = threading.Lock()
    collected: dict[str, Any] = {"labels": [], "detections": [], "evidence_records": 0, "detection_lines": 0}

    def gather(item: tuple[str, list[dict[str, Any]]]) -> None:
        outcome = run_cohort(binary, *item)
        with lock:
            for key in ("labels", "detections"):
                collected[key] += outcome[key]
            collected["evidence_records"] += outcome["evidence_records"]
            collected["detection_lines"] += outcome["detection_lines"]
        print(f"{item[0]}: {len(outcome['detections'])} detections", flush=True)

    cohorts = []
    if "cheats" in selected:
        cohorts += cheat_plans(evaluation)
    if "legitimate" in selected:
        cohorts += legitimate_plans(evaluation, options.legitimate_runs, 16)
    with ThreadPoolExecutor(options.parallel) as pool:
        list(pool.map(gather, cohorts))

    scale = []
    if "scale" in selected:
        for count in (16, 32, 64):
            plans = [{"run_id": f"scale-{count}-{i}", "seed": evaluation[0] + i, "duration_s": 20.0}
                     for i in range(count)]
            outcome = run_cohort(binary, f"scale-{count}", plans, scale=True)
            sample = outcome["metrics"]
            scale.append({"clients": count, "ticks": sample["aegisguard_ticks"],
                          "overruns": sample["aegisguard_tick_overruns"],
                          "p50_ms": sample['aegisguard_tick_work_ms{quantile="0.5"}'],
                          "p95_ms": sample['aegisguard_tick_work_ms{quantile="0.95"}'],
                          "p99_ms": sample['aegisguard_tick_work_ms{quantile="0.99"}'],
                          "cpu_seconds": sample["cpu_seconds"], "rss_mb": sample["rss_mb"],
                          "flagged_runs": len({d["player_id"] for d in outcome["detections"] if d["level"] >= FLAG})})
            print(f"scale {count}: p99 {scale[-1]['p99_ms']} ms", flush=True)

    scored = join(collected["labels"], collected["detections"])
    summary = summarize(scored)
    report = {**summary, "scale": scale, "evidence_records": collected["evidence_records"],
              "detection_lines": collected["detection_lines"], "seeds": evaluation}
    (options.output / "results.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    (options.output / "runs.jsonl").write_text(
        "".join(json.dumps(run, sort_keys=True) + "\n" for run in scored["runs"]), encoding="utf-8")
    if summary["rows"]:
        with (options.output / "results.csv").open("w", newline="", encoding="utf-8") as handle:
            writer = csv.DictWriter(handle, fieldnames=list(summary["rows"][0]))
            writer.writeheader()
            for row in summary["rows"]:
                writer.writerow({**row, "rules": " ".join(row["rules"])})
        (options.output / "detection-rates.svg").write_text(render_chart(summary["rows"]), encoding="utf-8")
    print(f"rows={len(summary['rows'])} unlabelled={summary['unlabelled']} "
          f"single_signal_kicks={summary['single_signal_kicks']}")


if __name__ == "__main__":
    main()
