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

- Reduce lab false positives. 13 of 208 legitimate runs reached throttle
  because jittered input bursts trip `movement_intent_queue_full`,
  `movement_rate_exceeded` and `claimed_position_desync`.
- Detect client-side aimbots. The precision rule needs near-zero error against
  the server's current target position and never fired in the evaluation.
- Keep a player's last aim across reconnects so the first input after a
  reconnect is not judged against 0 radians.
- Hold 60 Hz at 64 clients. The scale run overran 89 of 445 ticks.
- Integrate with a specific game's player lifecycle and production network.
- Define production credential issuance plus certificate provisioning and rotation.
- Evaluate thresholds on representative, consented gameplay data.
- Define telemetry retention and deletion before collecting persistent player data.
