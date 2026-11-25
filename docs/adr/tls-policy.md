# Keep the game listener on TLS 1.3

The default listener requires TLS 1.3. The Godot spike pinned engine
version 4.7.2 and connected with the development CA. The TLS 1.2-only
control was refused. Continue to use the pinned version and validate the
server certificate for the configured host.

The [game protocol](../protocol.md) describes the transport. The spike
branch at e8e2e7e records the Godot decision and live controls. Its
connection-behavior test observed accepted HELLO frames. An application
acknowledgement frame remains a separate design decision.
