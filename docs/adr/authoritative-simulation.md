# Keep simulation authority on the server

Clients submit intent in the versioned game protocol. The fixed-timestep
simulation derives position and applies hits. The client may use rendered
or predicted positions locally.

The listener rejects malformed frames before applying input. The tests
`NetworkServiceTest.AuthenticatedMovementUsesServerFixedTicks` and
`NetworkServiceTest.RejectsMalformedFrameWithoutChangingPlayerState` exercise
those boundaries. In the live snapshot test, a second client observes
authoritative movement and the sender receives an acknowledgement for the
applied input. The [threat model](../threat-model/wave-2.md) lists the test.
