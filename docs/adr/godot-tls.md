# Use TLS 1.3 for the Godot client

## Decision

Use Godot `4.7.2.stable.official.ed1daf0bf` and keep the default game listener
on TLS 1.3. Connect with `StreamPeerTLS` and pass the development CA to
`TLSOptions.client`. The spike connects only to loopback and verifies the
server certificate for `localhost`.

## Evidence

The server allows only TLS 1.3, so the successful Godot handshake negotiated
TLS 1.3. A separate TLS 1.3 control reported `TLSv1.3`. The TLS 1.2-only
control failed with `TLSV1_ALERT_PROTOCOL_VERSION`.

The version 3 server left the connection open after the authenticated HELLO
and closed it after a version 2 HELLO. The same control against the version 4
server left a version 4 HELLO open and closed a version 3 HELLO. The game
listener sends no HELLO acknowledgment frame. The difference in connection
behavior is the evidence that the parser accepted the supported version.

The run used generated credentials and a development CA. The run output is
in `artifacts/logs/godot-tls-spike.log`. TLS 1.2 fallback is unnecessary for
this engine build.

## Repeat the spike

Start the game listener on loopback with a development certificate for
`localhost` and an external demo token file. From the repository root run the
following command with the game port and protocol version of the server build.

```powershell
godot --headless --path client --script res://tls_spike.gd -- 7000 $caPem $tokenFile 3
```

Use the version from `client/.godot-version`. A session still open 500 ms
after the HELLO write exits 0. A peer disconnect during that interval
exits 2, as observed in the unsupported-version control. Configuration,
connection and TLS errors exit 1.

[Godot TLS certificate documentation](https://docs.godotengine.org/en/4.7/tutorials/networking/ssl_certificates.html)
