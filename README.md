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

From `scripts/run-scenarios.ps1` on 2026-12-01, saved in
[docs/demo-output.txt](docs/demo-output.txt). The run exited 0.

```text
PASS normal play: highest=none rules=none
PASS speed obvious: after 222 ms highest=disconnect rules=claimed_position_desync,speed_exceeded,teleport_distance_exceeded
PASS teleport obvious: after 88 ms highest=throttle rules=claimed_position_desync
PASS aim_snap obvious: after 122 ms highest=throttle rules=aim_snap_exceeded
PASS flood obvious: after 168 ms highest=disconnect rules=ip_rate_exceeded,movement_rate_exceeded
PASS wall_clip obvious: after 103 ms highest=throttle rules=teleport_distance_exceeded
MISS aimbot obvious: not flagged highest=none rules=none
MISS triggerbot obvious: not flagged highest=none rules=none
PASS clock_jump obvious: after 18 ms highest=throttle rules=client_timestamp_anomaly
PASS replay obvious: after 158 ms highest=throttle rules=replayed_sequence
T1 cheats not flagged at review within 5 s: 0
```

`wall_clip` is the recorded name of a position claimed outside the world
bounds. The arena has no internal walls. The simulator now calls it
`out_of_bounds`. Aimbot and triggerbot need about 10 s or more of fighting,
so a 6 s demo session reports them as misses.

## Evaluation

Lab results from a protocol-level simulator on one machine, not real-player
accuracy. Details, method and every miss are in
[docs/evaluation.md](docs/evaluation.md). Predictions were committed first in
[docs/expected-results.md](docs/expected-results.md).

| Threshold | Result |
|---|---|
| T1 obvious speed, teleport, aim snap and flood flagged within 5 s | Met, 10 of 10 each |
| T2 legitimate runs restricted or kicked | Met, 0 of 208. On mains power none raised any detection. The first run restricted 13 |
| T3 subtle cheats | Every aimbot run detected. Triggerbot detected in 9, 10 and 8 of 10 obvious, moderate and subtle runs. Subtle aim snap missed in every run |
| T4 single weak signal reaching disconnect | Met, 0 runs |
| T5 tick p99 | Met, 2.85 ms at 16 clients against a 16.6 ms tick |
| T6 headless round with three bots | Met with matching scores. 2 of 3 attempts passed in run 10. The failure is not explained |
| T7 correction p95 at 100 ms each way | Met, 0.083 units at 0 and 0.166 at 2 percent loss. 2 of 7 attempts at 0 percent failed |

Ten evaluation runs are recorded. Fixes between them were found on
calibration seeds or in a controlled load replay. No detector threshold was
changed to match a result. The replay showed that host load had been slowing
the server's tick clock, not delivery or detection.

![Detection rate per cheat and preset](docs/images/detection-rates.svg)

Aim precision is judged at the tick the client reports, as hit validation is.
It caught 10 of 10 obvious aimbot runs. Noisier aimbots were caught by their
instant snaps to each new target. Trigger timing, judged on the server clock,
caught most triggerbots within a 60 s fight but only 3 of 10 subtle ones.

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
have not been calibrated on real gameplay. Do not expose the service to public traffic. A ZAP baseline
of the admin endpoint reported 0 FAIL after two fixes, recorded in
[docs/security/zap-baseline.md](docs/security/zap-baseline.md).

## Testing

On 2026-12-01 CTest passed 205 of 205 entries, including the Python suite of
33 tests. The simulator and evaluator suite passed 18 tests. The Godot client
passed 5 GUT tests with 74 asserts plus the keyword, structure and export
checks in `scripts/test-client.ps1`. Coverage of the core sources was 91.7
percent of lines and 80.3 percent of branches against a 90 and 80 percent
gate. A GCC build with the undefined behaviour sanitizer in trap mode also
passed all 205 entries. AddressSanitizer and libFuzzer need Clang and were
not run locally.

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

- Detect subtle triggerbots faster. Each reaction sample needs a new target
  alignment, so detection takes 15 to 59 s and caught 3 of 10 subtle runs.
- Integrate with a specific game's player lifecycle and production network.
- Define production credential issuance plus certificate provisioning and rotation.
- Evaluate thresholds on representative, consented gameplay data.
- Define telemetry retention and deletion before collecting persistent player data.

The detailed list is in the [roadmap](docs/roadmap.md).

## License

MIT. See [LICENSE](LICENSE).
