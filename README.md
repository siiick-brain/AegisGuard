# AegisGuard

AegisGuard is a C++20 server-side game simulation and protocol validator for authoritative movement and combat.

[![CI](https://github.com/siiick-brain/AegisGuard/actions/workflows/ci.yml/badge.svg?branch=main)](https://github.com/siiick-brain/AegisGuard/actions/workflows/ci.yml)
[![CodeQL](https://github.com/siiick-brain/AegisGuard/actions/workflows/codeql.yml/badge.svg?branch=main)](https://github.com/siiick-brain/AegisGuard/actions/workflows/codeql.yml)

![Godot client HUD during a three-bot match](docs/images/gameplay.gif)

Recorded with Godot Movie Maker from `scripts/play-demo.ps1`. The local player
stands at its spawn, so the clip shows the HUD and kill feed while the bots
fight off camera.

## Quick start

Use CMake 3.25 or newer, Ninja, a C++20 compiler, standalone Asio and OpenSSL
3.0 or newer with SSL and Crypto libraries. The initial configure fetches
GoogleTest and RapidCheck. On MSYS2 UCRT64 install the system packages:

```powershell
pacman -S --needed mingw-w64-ucrt-x86_64-asio mingw-w64-ucrt-x86_64-openssl
```

From the repository root in PowerShell, install the Python test tools and build
the server:

```powershell
python -m pip install -r requirements-dev.txt
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel 2
```

Run the C++ and Python test suites plus the Python linters:

```powershell
ctest --test-dir build --output-on-failure --no-tests=error
$env:AEGISGUARD_BUILD_DIR = (Resolve-Path .\build).Path
python -m pytest -q tests/python
python -m ruff check .
python -m mypy tools
```

Provision local demo certificates outside the repository and start the server:

```powershell
.\scripts\setup-demo-secrets.ps1
.\build\server\aegisguard_server.exe --config config\demo.json
```

The demo binds to loopback. Keep the server running in that terminal. In a
second terminal run the existing anti-cheat and simulation scenarios:

```powershell
.\scripts\run-scenarios.ps1 -BuildDirectory build
```

The scenario script runs existing CTest cases in isolated loopback fixtures.
It does not connect a game client to the separately started server.

## Architecture

```mermaid
flowchart LR
    subgraph client_boundary["Untrusted client boundary"]
        Client["Game client<br/>movement and FIRE intents"]
    end
    subgraph service_boundary["AegisGuard service boundary"]
        TLS["TLS 1.3 TCP listener<br/>bounded protocol and session checks"]
        Sim["Authoritative fixed-tick simulation<br/>movement, health and hit validation"]
        Detect["Protocol and movement signals<br/>observe-only findings"]
        Store["Bounded session store"]
        TLS --> Sim
        TLS --> Store
        TLS --> Detect
    end
    subgraph operator_boundary["Local operator boundary"]
        Status["HTTPS status and metrics<br/>mTLS protected"]
    end
    Client -->|"authenticated intents"| TLS
    Sim -. "No game-state replication" .-> Client
    Operator["Trusted operator"] --> Status
```

The service is a development prototype. It does not provide client-side
replication, game login, player provisioning or a complete match lifecycle.
Integrate it through one authoritative game-server state and adapt its rules to
the target game before deployment.

## What it detects

A signal does not establish cheating or intent. Each finding goes to a
JSON log line. When an evidence path is configured it also goes to a
hash-chained evidence log. The log line has
the player, tick and recommended action. The ladder is observe, review, throttle and disconnect.
Disconnect needs six observations of one signal plus at least two of another
inside the window, so one weak signal never reaches it. In deathmatch the server applies
throttle as a restricted fire rate with a notice and disconnect as a kick
with a reason code. Outside deathmatch it only records the recommendation.
Malformed or protocol-breaking frames close the connection in every mode.

| Cheat type or violation | Signal |
|---|---|
| Speed beyond the movement bound | `speed_exceeded`, `claimed_position_desync` |
| Teleport-sized displacement | `teleport_distance_exceeded` |
| Aim snap | `aim_snap_exceeded` |
| Aim with too little error for a human | `aim_precision_anomaly` |
| Trigger reactions too fast and too consistent | `trigger_timing_anomaly` |
| Position claimed outside the world | `outside_world_bounds` |
| Client clock manipulation | `client_timestamp_anomaly` |
| Replayed or reordered input | `replayed_sequence` |
| Input flood | `movement_rate_exceeded`, `ip_rate_exceeded`, `movement_intent_queue_full` |
| Out-of-range movement | `movement_out_of_range` |

## Scenario output

From `scripts/run-scenarios.ps1` on 2026-11-30, saved in
[docs/demo-output.txt](docs/demo-output.txt). This run exited 1 because the
obvious teleport was not flagged within its 6 second session.

```text
PASS normal play: highest=observe rules=claimed_position_desync
PASS speed obvious: after 590 ms highest=disconnect rules=claimed_position_desync,speed_exceeded,teleport_distance_exceeded
FAIL teleport obvious: not flagged highest=none rules=none
PASS aim_snap obvious: after 338 ms highest=throttle rules=aim_snap_exceeded,claimed_position_desync
PASS flood obvious: after 166 ms highest=disconnect rules=aim_snap_exceeded,ip_rate_exceeded,movement_rate_exceeded
PASS wall_clip obvious: after 55 ms highest=throttle rules=teleport_distance_exceeded
MISS aimbot obvious: not flagged highest=none rules=none
MISS triggerbot obvious: not flagged highest=none rules=none
PASS clock_jump obvious: after 12 ms highest=throttle rules=client_timestamp_anomaly
PASS replay obvious: after 130 ms highest=disconnect rules=aim_snap_exceeded,replayed_sequence,speed_exceeded
T1 cheats not flagged at review within 5 s: 1
```

## Evaluation

Lab results from a protocol-level simulator on one machine, not real-player
accuracy. Details, method and every miss are in
[docs/evaluation.md](docs/evaluation.md). Predictions were committed first in
[docs/expected-results.md](docs/expected-results.md).

| Threshold | Result |
|---|---|
| T1 obvious speed, teleport, aim snap and flood flagged within 5 s | Met, 10 of 10 each |
| T2 legitimate runs restricted | Missed, 13 of 208 (6.25 percent) against 1 percent |
| T2 legitimate runs kicked | Met, 0 of 208 |
| T3 subtle cheats | Teleport, aim snap, aimbot, triggerbot and clock jump missed in some runs |
| T4 single weak signal reaching disconnect | Met, 0 runs |
| T5 tick p99 at 16 clients | Met, 3.75 ms. 9.10 ms at 32 and 33.45 ms at 64 |
| T6 headless round with three bots | Met, round ended after 69.8 s with matching scores |
| T7 correction p95 at 100 ms each way | Met, 0.167 units at 0 and 2 percent loss |

![Detection rate per cheat and preset](docs/images/detection-rates.svg)

The dedicated aim precision and trigger timing rules fired in none of the 270
cheat runs, so aimbots are effectively undetected in this build.

## Spatial benchmark

![Quadtree and brute-force query repetitions](benchmarks/results/spatial-query-percentiles.svg)

The graph shows p50, p95 and p99 from 20 raw repetitions for eight query cases
with 10,000 entities. The checked-in benchmark report describes the machine,
workloads and command sequence. The Quadtree was slower for the clustered
width-101 query: its p50 was 998.26 microseconds, compared with 52.04
microseconds for the brute-force scan. The graph is a synthetic spatial
microbenchmark, not a game-server performance claim.

## Security controls and limits

- The game listener uses TLS 1.3 and bounded protocol frames.
- Sessions use server-issued 256-bit credentials with expiry and revocation.
- Sequence checks and per-connection plus shared per-IP rate limits reject
  replayed or excessive input.
- The server owns movement, health and hit results. Client-reported position is
  used only for anomaly checks.
- Status and metrics endpoints require a trusted client certificate. The
  health endpoint is public on its configured listener.
- Demo credentials and keys are stored outside the repository with
  user-restricted permissions.

There is no production credential issuance or certificate rotation. Thresholds
have not been calibrated on real gameplay and the T2 false-positive limit was
missed in the lab. Do not expose the service to public traffic. A ZAP baseline
of the admin endpoint reported 0 FAIL after two fixes, recorded in
[docs/security/zap-baseline.md](docs/security/zap-baseline.md).

## Testing

On 2026-11-30 CTest passed 190 of 190 entries, including the Python suite of
32 tests. The simulator and evaluator suite passed 18 tests. The Godot client
passed 5 GUT tests with 74 asserts plus the keyword, structure and export
checks in `scripts/test-client.ps1`. Coverage was last measured before the
wave two merges at 91.5 percent of lines and 81.0 percent of branches for the
core sources and has not been re-measured since.

Reproduce coverage with [the coverage report](docs/testing/COVERAGE_REPORT.md).
For fuzz and sanitizer status see the
[release acceptance checklist](docs/testing/RELEASE_ACCEPTANCE.md).

## Project layout

| Path | Purpose |
|---|---|
| `server/include/aegisguard` | Public C++ interfaces |
| `server/src` | Simulation, protocol and service implementations |
| `tests/unit` | Unit and network integration tests |
| `tests/property` | Property-based tests |
| `tests/fuzz` | Fuzz targets and regression inputs |
| `tests/python` | Python utility and server smoke tests |
| `server/game`, `server/net`, `server/ratelimit` | Combat, evidence log, replication and per-player limits |
| `client` | Godot 4 client, GUT tests and vendored GUT |
| `tools/cheatsim` | Protocol-level bots, cheat presets and the delay proxy |
| `tools` | Evaluation, scenarios, demo, ZAP runner and benchmark utilities |
| `benchmarks/results` | Captured benchmark inputs and graph |
| `docs` | Architecture, protocol, security and test documentation |
| `scripts` | Local provisioning, style and scenario checks |

## Roadmap

### Planned

- Fix the T2 miss: bursts from jittered clients trip the queue and rate rules.
- Detect client-side aimbots, which the precision rule cannot see today.
- Integrate with a specific game's player lifecycle and production network.
- Define production credential issuance plus certificate provisioning and rotation.
- Evaluate thresholds on representative, consented gameplay data.
- Define telemetry retention and deletion before collecting persistent player data.

The detailed list is in the [roadmap](docs/roadmap.md).

## License

MIT. See [LICENSE](LICENSE).
