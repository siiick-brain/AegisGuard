# Roadmap

This roadmap separates implemented behavior from work that remains. It does
not promise a release date.

## Implemented

- Server-authoritative movement with fixed-timestep updates.
- Bounded TCP over TLS 1.3 protocol with authenticated sessions.
- Server-side FIRE validation, health, bounded rewind and timed respawn.
- Quadtree spatial queries and deterministic benchmark workloads.
- Thirteen protocol, movement, aim and rate signals with a review, throttle and
  disconnect ladder. Deathmatch applies throttle and disconnect with notices.
- Live 20 Hz snapshots, per-player rate limits and a hash-chained evidence log.
- Opt-in deathmatch rounds and a Godot 4.7.2 client with prediction.
- A live simulator and evaluator with results in `docs/evaluation.md`.
- Bounded in-memory replay and offline movement analysis on synthetic traces.
- Telemetry retention and deletion rules in `docs/operations/data-retention.md`.
- Credential issuance and rotation rules in `docs/operations/credentials.md`.

## Planned

- Detect triggerbots in fewer kills. Each reaction sample needs a new target
  alignment, so detection takes 24 to 56 s on calibration seeds. A spread
  measure could help, because a triggerbot reacts with a fixed delay. Setting
  it needs real human reaction data.
- Find why the T7 client at 0 percent loss sometimes sends nothing for 1 s.
  1 of 8 attempts failed this way after the server timeout fix.
- Check the aim precision threshold against real human aim, not only the
  simulated honest bot.
- Integrate with a specific game's player lifecycle and production network.
- Add a session issuance call for an external login service. See
  `docs/operations/credentials.md`.
- Evaluate thresholds on representative, consented gameplay data.
