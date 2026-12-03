# Changelog

Changes to this project are recorded here.

## [0.2.0] - Unreleased

### Added

- Shared protocol vectors for version 4 input, snapshots and events.
- A release workflow for archives, SBOMs and signed checksum manifests.
  [Release verification](docs/verify.md) explains how to check each asset.
- Architecture decisions and operating procedures for combat, TLS, evidence
  and evaluation. The [threat model](docs/threat-model/wave-2.md) maps existing
  controls to registered tests.
- Live snapshots at 20 Hz, per-player rate limits, server-owned hits with a
  12 tick rewind window, the evidence log and opt-in deathmatch rounds.
- A Godot 4.7.2 client with prediction, GUT tests and no-cheat checks.
- Live simulator bots and nine cheat presets, the evaluator and the results in
  [docs/evaluation.md](docs/evaluation.md).
- Tick timing quantiles on `/metrics` and player, tick and action fields in
  `rule_detection` log lines.
- A ZAP baseline runner and its [results](docs/security/zap-baseline.md).

### Changed

- The listener accepts version 4 INPUT and rejects earlier protocol versions.
- Up to 64 demo players outside deathmatch for scale runs.

### Fixed

- A respawn outside deathmatch no longer reads as a teleport or a desync.
- Position claims are judged against the last 64 authoritative positions, so
  small repeated teleports are caught and lag is not mistaken for drift.
- A reconnecting player's first input is judged against the aim the server
  last held instead of 0.
- The tick loop runs missed ticks instead of dropping them, so a busy host no
  longer fills input queues and disconnects honest players.
- Aim precision is measured at the tick the client reports and counts near
  perfect shots, so a lag-compensated aimbot is detected.
- Trigger reactions are timed on the server clock against the reported tick,
  and statistical aim signals count double in a 60 s window.
- The admin listener accepts TLS session resumption and sends no-store,
  nosniff, HSTS and same-origin resource headers.

### Known issues

- The trigger timing rule caught 3 of 10 subtle triggerbot runs.
- The tagged signing run has not happened.

## [0.1.0] - 2026-10-26

### Added

- C++20 authoritative movement simulation with fixed-timestep updates.
- TLS 1.3 game service with bounded framing, session validation and rate limits.
- Server-side firing, health, bounded rewind and respawn behavior.
- Quadtree spatial queries, benchmark harness and recorded query results.
- Protocol and movement detection findings with observe-only recommendations.
- Bounded in-memory replay and synthetic offline movement evaluation.
- CTest, Python, property, fuzz-target and coverage checks.

### Changed

- Documentation distinguishes implemented behavior from deferred integration
  work and verification limits.

### Security

- CI actions use immutable commit references.
- CodeQL and Scorecard workflows skip runs when the repository is private.
