# AegisGuard client

Run this project with the exact Godot build listed in `.godot-version`.
Start the C++ development server with TLS and demo credentials. Follow
[the server protocol guide](../docs/protocol.md) for demo-player IDs and token
filenames.

Fill in `ca_path` and `token_file` in a copy of `client_config.cfg`.
Set the server port and the ID associated with that token. The configured
TLS hostname must match the certificate. Use an absolute token path outside
the checkout. Launch from the project root with the pinned Godot executable.

```powershell
godot --path client -- --config C:/local/aegisguard-client.cfg
```

Use WASD to move, the mouse to aim and left click to fire. Tab shows scores
and Escape releases the pointer. Click to capture it again. World coordinates,
health and score come from the server. Arena markers are visual references
and the server owns actual spawn locations and collision rules.

The client reads `client/shared/sim_constants.json` for motion prediction.
Set `--constants` to an absolute path when testing a generated copy. Without
a valid file, movement still reaches the server and the camera follows
authoritative snapshots with prediction disabled. The HUD shows the latest
correction and PONG timing. Score, respawn and enforcement indicators update
when the server sends the corresponding state or event.

A headless smoke runs with `--smoke` after `--`. Start a second authenticated
client first. The smoke waits for 200 snapshots and checks for both a second
player and a server-confirmed change in the local position. It prints the
correction magnitude for each received snapshot.

Run the unit and isolation checks through the repository test entry point.
Use the pinned Godot executable when the command is absent from PATH.

```powershell
./scripts/test-client.ps1 -GodotPath C:/local/godot.exe
```

Pass an integration configuration with the second player already connected
for the headless smoke. Use the generated constants when testing before the
fixture is copied to the client.

```powershell
./scripts/test-client.ps1 -GodotPath C:/local/godot.exe -IntegrationConfig C:/local/aegisguard-client.cfg -Constants C:/local/sim_constants.json
```
