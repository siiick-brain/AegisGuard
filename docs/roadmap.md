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

## Planned

- Detect subtle triggerbots faster. Each reaction sample needs a new target
  alignment, so detection takes 15 to 59 s and caught 3 of 10 subtle runs.
- Re-run the evaluation on mains power with sleep disabled. Run 8 overlapped
  Modern Standby and ran on battery.
- Check the aim precision threshold against real human aim, not only the
  simulated honest bot.
- Integrate with a specific game's player lifecycle and production network.
- Define production credential issuance plus certificate provisioning and rotation.
- Evaluate thresholds on representative, consented gameplay data.
- Define telemetry retention and deletion before collecting persistent player data.
