# Wave 2 threat model

The [trust boundary source](../diagrams/trust-boundaries.mmd) shows how player
intent reaches simulation. Authority stays on the server. Evaluation fixtures
remain separate from the normal client.

## Attack trees

- Change world state outside simulation rules by forging position, health or
  hit data, by submitting malformed input or by replaying an accepted frame.
- Interfere with snapshot delivery by sending an invalid layout or by holding
  an outbound connection open without consuming data.
- Skew an evaluation by leaking holdout data into calibration, modifying
  detector evidence or moving a lab workload outside its intended boundary.

## Controls with existing tests

| Control | Test |
|---|---|
| Authoritative movement | `NetworkServiceTest.AuthenticatedMovementUsesServerFixedTicks` |
| Forged position rejection | `NetworkServiceTest.ForgedPositionRejected` |
| Authoritative fire and health | `NetworkServiceTest.AuthenticatedFireUsesServerValidatedHitAndHealth` |
| Forged health and hit rejection | `NetworkServiceTest.RejectsForgedHealthAndHitClaimsWithoutChangingState` |
| Replay rejection | `NetworkServiceTest.ClosesConnectionsWhenASequenceIsReplayed` |
| TLS version floor | `NetworkServiceTest.RejectsTlsTwelveClients` |
| Shared snapshot and input layouts | `ProtocolVectorsTest.SharedFramesMatchExpectedDecodeResults` |
| Future fire reference rejected with health unchanged | `NetworkServiceTest.SendsOutOfWindowFireRejectWithoutChangingHealth` |
| Fire cooldown and player isolation | `CombatTest.MissConsumesCooldownAndOtherPlayerCanFireIndependently` |
| Snapshot delivery, input acknowledgement and slow-peer handling | `tests/python/test_snapshots.py::test_live_snapshot_stream_and_slow_peer_metric` |
| PONG timestamp echo | `tests/python/test_snapshots.py::test_live_snapshot_stream_and_slow_peer_metric` |
| Per-player rate limits survive reconnect | `NetworkServicePlayerRateTest.PerPlayerRateLimitRejectsAfterReconnect` |
| Live evidence chain and credential exclusion | `tests/python/test_snapshots.py::test_live_snapshot_stream_and_slow_peer_metric` |
| Evidence tamper detection | `EvidenceTest.DetectsTampering` |
| Evidence restart refuses a truncated log | `EvidenceFileTest.RefusesToResumeWhenLogWasTruncated` |
| Seeded holdout separation in the existing movement evaluation | `MovementStatisticsEvaluationTest.EvaluatesDisjointSeededHoldout` |

## Open risks

Deathmatch enforcement, the T6 headless match and the T7 reconciliation
thresholds remain Planned. Adverse simulator fixtures run offline. The
existing seeded holdout test covers the movement evaluation. End-to-end
simulator destination restrictions and evaluation isolation still need evidence.

The live evidence test uses a separate checkpoint file. Operators must
protect the trusted checkpoint independently of the log.
