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
| Seeded holdout separation in the existing movement evaluation | `MovementStatisticsEvaluationTest.EvaluatesDisjointSeededHoldout` |

## Open risks

Live snapshot rate, slow-peer handling and cross-client state agreement need
integrated tests. The vector test covers parsing only. The existing seeded
holdout test does not establish whole-system simulator isolation. The
evaluation still needs evidence for destination restrictions and independent
detector evidence checkpoints.
