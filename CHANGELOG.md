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

### Changed

- The listener accepts version 4 INPUT and rejects earlier protocol versions.

### Planned

- Verify live snapshot delivery, per-player throttling, combat and evidence
  recording together in the running server.
- Complete the Godot client, simulator evaluation and tagged signing run.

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
